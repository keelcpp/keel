#pragma once

#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/memory.h"
#include "keel/ref.h"
#include "keel/result.h"

namespace keel {

// Lock-free, wait-free single-producer / single-consumer (SPSC) bounded ring buffer.
// - Capacity is rounded up to a power of two (>= 2) and ALL `capacity()` slots are usable.
// - Producer and consumer cursors + shadow caches live on separate cache lines (`kCacheLineSize`)
//   to eliminate false sharing and minimize cross-core acquire loads during batch transfers.
// - Zero heap allocations after construction; safe for real-time audio/DSP callbacks.
template <typename T>
    requires IsTriviallyCopyable<T> && (!IsConst<T>)
class SpscRing {
public:
    SpscRing() noexcept = default;

    explicit SpscRing(usize min_capacity, Allocator* alloc = nullptr)
        : m_alloc(alloc ? alloc : default_allocator()) {
        const usize cap = round_up_pow2(min_capacity < 2u ? usize{2} : min_capacity);
        m_data = m_alloc->template alloc_array<T>(cap);
        m_cap = cap;
        m_mask = cap - 1u;
    }

    [[nodiscard]] static Result<SpscRing<T>> create(usize min_capacity, Allocator* alloc = nullptr) {
        if (min_capacity > (Limits<usize>::kMax >> 1u)) {
            return Error{ErrorCode::OutOfRange, 0};
        }
        return SpscRing<T>(min_capacity, alloc);
    }

    ~SpscRing() noexcept { release_storage(); }

    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;

    SpscRing(SpscRing&& other) noexcept
        : m_data(other.m_data),
          m_alloc(other.m_alloc),
          m_cap(other.m_cap),
          m_mask(other.m_mask),
          m_write_pos(other.m_write_pos.load(MemoryOrder::Relaxed)),
          m_cached_read(other.m_cached_read),
          m_read_pos(other.m_read_pos.load(MemoryOrder::Relaxed)),
          m_cached_write(other.m_cached_write) {
        (void)m_pad_meta;
        (void)m_pad_prod;
        (void)m_pad_cons;
        other.m_data = nullptr;
        other.m_cap = 0;
        other.m_mask = 0;
        other.m_write_pos.store(0, MemoryOrder::Relaxed);
        other.m_cached_read = 0;
        other.m_read_pos.store(0, MemoryOrder::Relaxed);
        other.m_cached_write = 0;
    }

    SpscRing& operator=(SpscRing&& other) noexcept {
        if (this != &other) {
            release_storage();
            m_data = other.m_data;
            m_alloc = other.m_alloc;
            m_cap = other.m_cap;
            m_mask = other.m_mask;
            m_write_pos.store(other.m_write_pos.load(MemoryOrder::Relaxed), MemoryOrder::Relaxed);
            m_cached_read = other.m_cached_read;
            m_read_pos.store(other.m_read_pos.load(MemoryOrder::Relaxed), MemoryOrder::Relaxed);
            m_cached_write = other.m_cached_write;
            other.m_data = nullptr;
            other.m_cap = 0;
            other.m_mask = 0;
            other.m_write_pos.store(0, MemoryOrder::Relaxed);
            other.m_cached_read = 0;
            other.m_read_pos.store(0, MemoryOrder::Relaxed);
            other.m_cached_write = 0;
        }
        return *this;
    }

    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool is_valid() const noexcept { return m_data != nullptr && m_cap > 0; }

    [[nodiscard]] usize read_available() const noexcept {
        const usize w = m_write_pos.load(MemoryOrder::Acquire);
        const usize r = m_read_pos.load(MemoryOrder::Relaxed);
        return w - r;
    }

    [[nodiscard]] usize write_available() const noexcept {
        if (m_cap == 0) return 0;
        const usize w = m_write_pos.load(MemoryOrder::Relaxed);
        const usize r = m_read_pos.load(MemoryOrder::Acquire);
        return m_cap - (w - r);
    }

    [[nodiscard]] bool empty() const noexcept { return read_available() == 0; }
    [[nodiscard]] bool full() const noexcept { return m_cap == 0 || write_available() == 0; }

    // Single-element non-blocking push (producer thread).
    [[nodiscard]] bool try_push(const T& item) noexcept {
        if (m_cap == 0) return false;
        const usize w = m_write_pos.load(MemoryOrder::Relaxed);
        if (w - m_cached_read == m_cap) {
            m_cached_read = m_read_pos.load(MemoryOrder::Acquire);
            if (w - m_cached_read == m_cap) return false;
        }
        m_data[w & m_mask] = item;
        m_write_pos.store(w + 1u, MemoryOrder::Release);
        return true;
    }

    // Single-element non-blocking pop (consumer thread).
    [[nodiscard]] bool try_pop(T& out) noexcept {
        if (m_cap == 0) return false;
        const usize r = m_read_pos.load(MemoryOrder::Relaxed);
        if (m_cached_write == r) {
            m_cached_write = m_write_pos.load(MemoryOrder::Acquire);
            if (m_cached_write == r) return false;
        }
        out = m_data[r & m_mask];
        m_read_pos.store(r + 1u, MemoryOrder::Release);
        return true;
    }

    // Batch push up to `src.size()` items (producer thread); returns number of items pushed.
    usize push_slice(ArrayRef<T> src) noexcept {
        if (m_cap == 0 || src.empty()) return 0;
        const usize w = m_write_pos.load(MemoryOrder::Relaxed);
        usize avail = m_cap - (w - m_cached_read);
        if (avail < src.size()) {
            m_cached_read = m_read_pos.load(MemoryOrder::Acquire);
            avail = m_cap - (w - m_cached_read);
            if (avail == 0) return 0;
        }
        const usize count = (src.size() < avail) ? src.size() : avail;
        const usize first_idx = w & m_mask;
        const usize first_len = (count <= m_cap - first_idx) ? count : (m_cap - first_idx);
        mem_copy(m_data + first_idx, src.data(), first_len * sizeof(T));
        const usize second_len = count - first_len;
        if (second_len > 0) {
            mem_copy(m_data, src.data() + first_len, second_len * sizeof(T));
        }
        m_write_pos.store(w + count, MemoryOrder::Release);
        return count;
    }

    // Batch pop up to `dst.size()` items (consumer thread); returns number of items popped.
    usize pop_slice(MutArrayRef<T> dst) noexcept {
        if (m_cap == 0 || dst.empty()) return 0;
        const usize r = m_read_pos.load(MemoryOrder::Relaxed);
        usize avail = m_cached_write - r;
        if (avail < dst.size()) {
            m_cached_write = m_write_pos.load(MemoryOrder::Acquire);
            avail = m_cached_write - r;
            if (avail == 0) return 0;
        }
        const usize count = (dst.size() < avail) ? dst.size() : avail;
        const usize first_idx = r & m_mask;
        const usize first_len = (count <= m_cap - first_idx) ? count : (m_cap - first_idx);
        mem_copy(dst.data(), m_data + first_idx, first_len * sizeof(T));
        const usize second_len = count - first_len;
        if (second_len > 0) {
            mem_copy(dst.data() + first_len, m_data, second_len * sizeof(T));
        }
        m_read_pos.store(r + count, MemoryOrder::Release);
        return count;
    }

    // Copies up to `dst.size()` available items without advancing the read cursor (consumer thread).
    usize peek_slice(MutArrayRef<T> dst) const noexcept {
        if (m_cap == 0 || dst.empty()) return 0;
        const usize r = m_read_pos.load(MemoryOrder::Relaxed);
        const usize w = m_write_pos.load(MemoryOrder::Acquire);
        const usize avail = w - r;
        if (avail == 0) return 0;
        const usize count = (dst.size() < avail) ? dst.size() : avail;
        const usize first_idx = r & m_mask;
        const usize first_len = (count <= m_cap - first_idx) ? count : (m_cap - first_idx);
        mem_copy(dst.data(), m_data + first_idx, first_len * sizeof(T));
        const usize second_len = count - first_len;
        if (second_len > 0) {
            mem_copy(dst.data() + first_len, m_data, second_len * sizeof(T));
        }
        return count;
    }

    // Advances the read cursor by up to `max_count` available items without copying (consumer thread).
    usize discard(usize max_count) noexcept {
        if (m_cap == 0 || max_count == 0) return 0;
        const usize r = m_read_pos.load(MemoryOrder::Relaxed);
        usize avail = m_cached_write - r;
        if (avail < max_count) {
            m_cached_write = m_write_pos.load(MemoryOrder::Acquire);
            avail = m_cached_write - r;
            if (avail == 0) return 0;
        }
        const usize count = (max_count < avail) ? max_count : avail;
        m_read_pos.store(r + count, MemoryOrder::Release);
        return count;
    }

    // Resets both cursors to zero. Not thread-safe against concurrent push/pop; call when quiescent.
    void clear() noexcept {
        m_write_pos.store(0, MemoryOrder::Relaxed);
        m_cached_read = 0;
        m_read_pos.store(0, MemoryOrder::Relaxed);
        m_cached_write = 0;
    }

private:
    [[nodiscard]] static constexpr usize round_up_pow2(usize v) noexcept {
        usize p = 2u;
        while (p < v) {
            p <<= 1u;
        }
        return p;
    }

    void release_storage() noexcept {
        if (m_data) {
            m_alloc->free_array(m_data, m_cap);
            m_data = nullptr;
            m_cap = 0;
            m_mask = 0;
        }
    }

    T* m_data = nullptr;
    Allocator* m_alloc = default_allocator();
    usize m_cap = 0;
    usize m_mask = 0;
    [[maybe_unused]] u8 m_pad_meta[kCacheLineSize - ((4u * sizeof(usize)) % kCacheLineSize)]{};

    alignas(kCacheLineSize) Atomic<usize> m_write_pos{0};
    usize m_cached_read = 0;
    [[maybe_unused]] u8 m_pad_prod[kCacheLineSize - 2u * sizeof(usize)]{};

    alignas(kCacheLineSize) Atomic<usize> m_read_pos{0};
    usize m_cached_write = 0;
    [[maybe_unused]] u8 m_pad_cons[kCacheLineSize - 2u * sizeof(usize)]{};
};

} // namespace keel
