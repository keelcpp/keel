#pragma once

#include "keel/array.h"
#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/hash.h"
#include "keel/hash_map.h"
#include "keel/memory.h"
#include "keel/sync.h"

namespace keel {

// An `Allocator` wrapper that recycles freed large blocks instead of returning
// them to the OS. Blocks of identical (size, alignment) are pooled on a free
// list so subsequent allocations reuse warm committed pages.
//
// Small allocations (< min_cache_bytes) and excess beyond max_cached_bytes pass
// straight through to the upstream allocator without pooling.
class CachingAllocator {
public:
    explicit CachingAllocator(
        Allocator* upstream = nullptr,
        usize min_cache_bytes = usize{256} * 1024u,
        usize max_cached_bytes = usize{1024} * 1024u * 1024u
    ) noexcept
        : m_upstream(upstream ? upstream : default_allocator()),
          m_min_cache(min_cache_bytes),
          m_max_cached(max_cached_bytes),
          m_free(m_upstream),
          m_block_cap(m_upstream) {
        m_alloc.alloc = &CachingAllocator::alloc_cb;
        m_alloc.realloc = &CachingAllocator::realloc_cb;
        m_alloc.free = &CachingAllocator::free_cb;
        m_alloc.ctx = this;
    }

    ~CachingAllocator() noexcept { release_cached(); }

    CachingAllocator(const CachingAllocator&) = delete;
    CachingAllocator& operator=(const CachingAllocator&) = delete;
    CachingAllocator(CachingAllocator&&) = delete;
    CachingAllocator& operator=(CachingAllocator&&) = delete;

    [[nodiscard]] Allocator* allocator() noexcept { return &m_alloc; }

    [[nodiscard]] usize cached_bytes() noexcept {
        LockGuard<Mutex> lk(m_mu);
        return m_cached_bytes;
    }

    // Returns every pooled block to upstream (e.g. to reclaim memory at idle).
    void release_cached() noexcept {
        bool had_cached = false;
        {
            LockGuard<Mutex> lk(m_mu);
            had_cached = (m_cached_bytes > 0u);
            for (auto entry : m_free) {
                for (void* p : entry.value) {
                    m_upstream->free_bytes(p, entry.key.bytes, entry.key.align);
                }
            }
            m_free.clear();
            m_block_cap.clear();
            m_cached_bytes = 0u;
        }
        if (had_cached) {
            memory_trim();
        }
    }

private:
    struct BlockKey {
        usize bytes = 0;
        usize align = 0;

        [[nodiscard]] constexpr bool operator==(const BlockKey& other) const noexcept = default;

        template <typename H>
        friend constexpr void keel_hash(H& h, const BlockKey& k) noexcept {
            h.add(k.bytes, k.align);
        }
    };

    void* take_cached(usize bytes, usize align) noexcept {
        LockGuard<Mutex> lk(m_mu);
        if (Array<void*>* bucket = m_free.get(BlockKey{bytes, align})) {
            if (!bucket->empty()) {
                void* p = bucket->back();
                bucket->pop_back();
                m_cached_bytes -= bytes;
                return p;
            }
        }
        usize best_bytes = 0u;
        Array<void*>* best_bucket = nullptr;
        const usize max_fit = (bytes <= (Limits<usize>::kMax / 4u)) ? (bytes * 4u) : Limits<usize>::kMax;
        for (auto entry : m_free) {
            if (entry.key.align == align && entry.key.bytes > bytes && entry.key.bytes <= max_fit &&
                !entry.value.empty()) {
                if (!best_bucket || entry.key.bytes < best_bytes) {
                    best_bytes = entry.key.bytes;
                    best_bucket = &entry.value;
                }
            }
        }
        if (best_bucket) {
            void* p = best_bucket->back();
            best_bucket->pop_back();
            m_cached_bytes -= best_bytes;
            return p;
        }
        return nullptr;
    }

    static void* alloc_cb(void* ctx, usize bytes, usize align) noexcept {
        if (bytes == 0u) return nullptr;
        auto* self = static_cast<CachingAllocator*>(ctx);
        if (bytes >= self->m_min_cache) {
            if (void* p = self->take_cached(bytes, align)) {
                return p;
            }
        }
        void* p = self->m_upstream->try_alloc_bytes(bytes, align);
        if (!p) {
            self->release_cached();
            p = self->m_upstream->try_alloc_bytes(bytes, align);
        }
        if (p && bytes >= self->m_min_cache) {
            LockGuard<Mutex> lk(self->m_mu);
            self->m_block_cap.put(p, bytes);
        }
        return p;
    }

    static void free_cb(void* ctx, void* p, usize bytes, usize align) noexcept {
        if (!p || bytes == 0u) return;
        auto* self = static_cast<CachingAllocator*>(ctx);
        usize actual_bytes = bytes;
        if (bytes >= self->m_min_cache) {
            LockGuard<Mutex> lk(self->m_mu);
            if (usize* cap = self->m_block_cap.get(p)) {
                actual_bytes = *cap;
            }
            if (actual_bytes <= self->m_max_cached && self->m_cached_bytes <= self->m_max_cached - actual_bytes) {
                const BlockKey key{actual_bytes, align};
                Array<void*>* bucket = self->m_free.get(key);
                if (!bucket) {
                    bucket = self->m_free.try_insert(key, Array<void*>(self->m_upstream)).value;
                }
                bucket->push_back(p);
                self->m_cached_bytes += actual_bytes;
                return;
            }
            self->m_block_cap.remove(p);
        }
        self->m_upstream->free_bytes(p, actual_bytes, align);
    }

    static void* realloc_cb(void* ctx, void* p, usize old_bytes, usize new_bytes, usize align) noexcept {
        auto* self = static_cast<CachingAllocator*>(ctx);
        if (!p) return alloc_cb(ctx, new_bytes, align);
        if (new_bytes == 0u) {
            free_cb(ctx, p, old_bytes, align);
            return nullptr;
        }
        if (old_bytes < self->m_min_cache && new_bytes < self->m_min_cache) {
            void* rp = self->m_upstream->try_realloc_bytes(p, old_bytes, new_bytes, align);
            if (!rp) {
                self->release_cached();
                rp = self->m_upstream->try_realloc_bytes(p, old_bytes, new_bytes, align);
            }
            return rp;
        }
        if (old_bytes >= self->m_min_cache && new_bytes >= self->m_min_cache) {
            LockGuard<Mutex> lk(self->m_mu);
            if (usize* cap = self->m_block_cap.get(p)) {
                if (new_bytes <= *cap) {
                    return p;
                }
            }
        }
        if (new_bytes == old_bytes) return p;
        void* np = alloc_cb(ctx, new_bytes, align);
        if (!np) return nullptr;
        if (old_bytes > 0u) {
            mem_copy(np, p, min(old_bytes, new_bytes));
        }
        free_cb(ctx, p, old_bytes, align);
        return np;
    }

    Allocator m_alloc{};
    Allocator* m_upstream = nullptr;
    usize m_min_cache = 0;
    usize m_max_cached = 0;
    Mutex m_mu{};
    HashMap<BlockKey, Array<void*>> m_free;
    HashMap<void*, usize> m_block_cap;
    usize m_cached_bytes = 0;
};

// Process-wide cached allocator wrapping `default_allocator()`.
[[nodiscard]] Allocator* default_caching_allocator() noexcept;

// Lock-free byte-accounting and hard-limit `Allocator` wrapper.
// Reference-counted across the owning scope (+1) and every live block (+1 each)
// so allocated buffers may safely outlive the owner without dangling allocator pointers.
class QuotaAllocator {
public:
    [[nodiscard]] static QuotaAllocator* create(Allocator* upstream = nullptr);

    void release_owner() noexcept {
        m_max_bytes.store(0u, MemoryOrder::Release);
        if (m_active_refs.fetch_sub(1u, MemoryOrder::AcqRel) == 1u) {
            destroySelf();
        }
    }

    [[nodiscard]] Allocator* allocator() noexcept { return &m_alloc; }

    void set_max_bytes(usize limit) noexcept {
        m_max_bytes.store(limit, MemoryOrder::Release);
    }

    [[nodiscard]] usize max_bytes() const noexcept {
        return m_max_bytes.load(MemoryOrder::Acquire);
    }

    [[nodiscard]] usize used_bytes() const noexcept {
        return m_used_bytes.load(MemoryOrder::Acquire);
    }

    [[nodiscard]] usize active_refs() const noexcept {
        return m_active_refs.load(MemoryOrder::Acquire);
    }

private:
    explicit QuotaAllocator(Allocator* upstream) noexcept : m_upstream(upstream) {
        m_alloc.alloc = &QuotaAllocator::alloc_cb;
        m_alloc.realloc = &QuotaAllocator::realloc_cb;
        m_alloc.free = &QuotaAllocator::free_cb;
        m_alloc.ctx = this;
    }

    ~QuotaAllocator() noexcept = default;

    void destroySelf() noexcept;

    bool try_reserve(usize delta) noexcept {
        const usize limit = m_max_bytes.load(MemoryOrder::Acquire);
        if (limit > 0u) {
            usize cur = m_used_bytes.load(MemoryOrder::Relaxed);
            for (;;) {
                if (delta > limit || cur > limit - delta) {
                    return false;
                }
                if (m_used_bytes.compare_exchange_weak(
                        cur, cur + delta, MemoryOrder::AcqRel, MemoryOrder::Relaxed)) {
                    return true;
                }
            }
        }
        m_used_bytes.fetch_add(delta, MemoryOrder::Relaxed);
        return true;
    }

    static void* alloc_cb(void* ctx, usize bytes, usize align) noexcept {
        if (bytes == 0u) return nullptr;
        auto* self = static_cast<QuotaAllocator*>(ctx);
        if (!self->try_reserve(bytes)) {
            return nullptr;
        }
        void* p = self->m_upstream->try_alloc_bytes(bytes, align);
        if (!p) {
            self->m_used_bytes.fetch_sub(bytes, MemoryOrder::Relaxed);
            return nullptr;
        }
        self->m_active_refs.fetch_add(1u, MemoryOrder::Relaxed);
        return p;
    }

    static void free_cb(void* ctx, void* p, usize bytes, usize align) noexcept {
        if (!p || bytes == 0u) return;
        auto* self = static_cast<QuotaAllocator*>(ctx);
        self->m_upstream->free_bytes(p, bytes, align);
        self->m_used_bytes.fetch_sub(bytes, MemoryOrder::Relaxed);
        if (self->m_active_refs.fetch_sub(1u, MemoryOrder::AcqRel) == 1u) {
            self->destroySelf();
        }
    }

    static void* realloc_cb(void* ctx, void* p, usize old_bytes, usize new_bytes, usize align) noexcept {
        auto* self = static_cast<QuotaAllocator*>(ctx);
        if (!p) return alloc_cb(ctx, new_bytes, align);
        if (new_bytes == 0u) {
            free_cb(ctx, p, old_bytes, align);
            return nullptr;
        }
        if (new_bytes == old_bytes) return p;
        if (new_bytes > old_bytes) {
            const usize delta = new_bytes - old_bytes;
            if (!self->try_reserve(delta)) {
                return nullptr;
            }
            void* np = self->m_upstream->try_realloc_bytes(p, old_bytes, new_bytes, align);
            if (!np) {
                self->m_used_bytes.fetch_sub(delta, MemoryOrder::Relaxed);
                return nullptr;
            }
            return np;
        }
        const usize delta = old_bytes - new_bytes;
        void* np = self->m_upstream->try_realloc_bytes(p, old_bytes, new_bytes, align);
        if (!np) {
            return nullptr;
        }
        self->m_used_bytes.fetch_sub(delta, MemoryOrder::Relaxed);
        return np;
    }

    Allocator m_alloc{};
    Allocator* m_upstream = nullptr;
    Atomic<usize> m_used_bytes{0};
    Atomic<usize> m_max_bytes{0};
    Atomic<usize> m_active_refs{1};
};

} // namespace keel
