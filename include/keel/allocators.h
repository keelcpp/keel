#pragma once

#include "keel/array.h"
#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/hash.h"
#include "keel/hash_map.h"
#include "keel/memory.h"
#include "keel/sync.h"

namespace keel {

namespace detail {
[[nodiscard]] bool should_bypass_default_caching_allocator() noexcept;
void on_caching_alloc_attempt(usize bytes, usize align) noexcept;
void on_caching_pool_put(Allocator* upstream, void* ptr, usize req_bytes, usize cap_bytes, usize align) noexcept;
void on_caching_pool_take(Allocator* upstream, void* ptr, usize req_bytes, usize cap_bytes, usize align) noexcept;
void on_caching_pool_evict(Allocator* upstream, void* ptr, usize cap_bytes) noexcept;
void on_caching_inplace_realloc(
    Allocator* upstream,
    void* ptr,
    usize old_req_bytes,
    usize new_req_bytes
) noexcept;
void on_caching_violation(
    u8 kind_code,
    const void* ptr,
    usize expected_sz,
    usize actual_sz,
    usize expected_al,
    usize actual_al
) noexcept;
[[nodiscard]] bool try_route_diag_owned_free(void* ptr, usize bytes, usize align) noexcept;
[[nodiscard]] bool try_route_diag_owned_realloc(
    void* ptr,
    usize old_bytes,
    usize new_bytes,
    usize align,
    void*& out_new_ptr
) noexcept;
[[nodiscard]] u16 enter_allocator_metadata_scope() noexcept;
void leave_allocator_metadata_scope(u16 saved_tag_id) noexcept;

struct AllocatorMetadataGuard {
    u16 saved_tag = 0u;
    AllocatorMetadataGuard() noexcept : saved_tag(enter_allocator_metadata_scope()) {}
    ~AllocatorMetadataGuard() noexcept { leave_allocator_metadata_scope(saved_tag); }
    AllocatorMetadataGuard(const AllocatorMetadataGuard&) = delete;
    AllocatorMetadataGuard& operator=(const AllocatorMetadataGuard&) = delete;
};
} // namespace detail

// Process-wide cached allocator wrapping `default_allocator()`.
[[nodiscard]] Allocator* default_caching_allocator() noexcept;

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

    // Configures whether pooling should automatically bypass directly to `upstream` / `default_allocator()`
    // when `FullVerify`, `GuardPage`, or `LeakCheckScope` diagnostics are active (enabled by default on
    // `default_caching_allocator()`).
    void set_bypass_on_diagnostics(bool enabled) noexcept {
        m_bypass_on_diag.store(enabled, MemoryOrder::Relaxed);
    }

    [[nodiscard]] bool bypass_on_diagnostics() const noexcept {
        return m_bypass_on_diag.load(MemoryOrder::Relaxed);
    }

    // Returns every pooled block to upstream (e.g. to reclaim memory at idle).
    void release_cached() noexcept {
        bool had_cached = false;
        {
            LockGuard<Mutex> lk(m_mu);
            Allocator* up = active_upstream();
            had_cached = (m_cached_bytes > 0u);
            for (auto entry : m_free) {
                for (void* p : entry.value) {
                    detail::on_caching_pool_evict(up, p, entry.key.bytes);
                    if (!m_follow_default_alloc ||
                        !detail::try_route_diag_owned_free(p, entry.key.bytes, entry.key.align)) {
                        up->free_bytes(p, entry.key.bytes, entry.key.align);
                    }
                }
            }
            m_free.clear();
            m_block_cap.clear();
            m_tracked_blocks.store(0u, MemoryOrder::Relaxed);
            m_cached_bytes = 0u;
        }
        if (had_cached) {
            memory_trim();
        }
    }

private:
    friend Allocator* default_caching_allocator() noexcept;

    struct BlockKey {
        usize bytes = 0;
        usize align = 0;

        [[nodiscard]] constexpr bool operator==(const BlockKey& other) const noexcept = default;

        template <typename H>
        friend constexpr void keel_hash(H& h, const BlockKey& k) noexcept {
            h.add(k.bytes, k.align);
        }
    };

    struct CachedBlockMeta {
        usize cap = 0;
        usize req = 0;
        usize align = 0;
        bool in_cache = false;
    };

    [[nodiscard]] bool should_bypass_now() const noexcept {
        return m_bypass_on_diag.load(MemoryOrder::Relaxed) &&
               detail::should_bypass_default_caching_allocator();
    }

    [[nodiscard]] Allocator* active_upstream() const noexcept {
        return m_follow_default_alloc ? default_allocator() : m_upstream;
    }

    void* take_cached(usize bytes, usize align, usize& out_cap) noexcept {
        LockGuard<Mutex> lk(m_mu);
        if (Array<void*>* bucket = m_free.get(BlockKey{bytes, align})) {
            if (!bucket->empty()) {
                void* p = bucket->back();
                bucket->pop_back();
                m_cached_bytes -= bytes;
                if (CachedBlockMeta* meta = m_block_cap.get(p)) {
                    meta->req = bytes;
                    meta->in_cache = false;
                }
                out_cap = bytes;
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
            if (CachedBlockMeta* meta = m_block_cap.get(p)) {
                meta->req = bytes;
                meta->in_cache = false;
            }
            out_cap = best_bytes;
            return p;
        }
        return nullptr;
    }

    static void* alloc_cb(void* ctx, usize bytes, usize align) noexcept {
        if (bytes == 0u) return nullptr;
        auto* self = static_cast<CachingAllocator*>(ctx);
        if (self->should_bypass_now()) {
            if (self->cached_bytes() > 0u) {
                self->release_cached();
            }
            return self->active_upstream()->try_alloc_bytes(bytes, align);
        }

        Allocator* up = self->active_upstream();
        if (bytes >= self->m_min_cache) {
            usize cached_cap = 0u;
            if (void* p = self->take_cached(bytes, align, cached_cap)) {
                detail::on_caching_alloc_attempt(bytes, align);
                detail::on_caching_pool_take(up, p, bytes, cached_cap, align);
                return p;
            }
        }
        void* p = up->try_alloc_bytes(bytes, align);
        if (!p) {
            self->release_cached();
            p = up->try_alloc_bytes(bytes, align);
        }
        if (p && bytes >= self->m_min_cache) {
            detail::AllocatorMetadataGuard meta_guard;
            LockGuard<Mutex> lk(self->m_mu);
            self->m_block_cap.put(p, CachedBlockMeta{bytes, bytes, align, false});
            self->m_tracked_blocks.store(self->m_block_cap.size(), MemoryOrder::Relaxed);
        }
        return p;
    }

    static void free_cb(void* ctx, void* p, usize bytes, usize align) noexcept {
        if (!p || bytes == 0u) return;
        auto* self = static_cast<CachingAllocator*>(ctx);
        if (self->m_follow_default_alloc && detail::try_route_diag_owned_free(p, bytes, align)) {
            return;
        }
        if (self->should_bypass_now()) {
            if (self->cached_bytes() > 0u) {
                self->release_cached();
            }
            self->active_upstream()->free_bytes(p, bytes, align);
            return;
        }

        Allocator* up = self->active_upstream();
        usize actual_bytes = bytes;
        if (bytes >= self->m_min_cache || self->m_tracked_blocks.load(MemoryOrder::Relaxed) != 0u) {
            UniqueLock<Mutex> lk(self->m_mu);
            bool found_meta = false;
            if (CachedBlockMeta* meta = self->m_block_cap.get(p)) {
                found_meta = true;
                if (meta->in_cache) {
                    const usize exp_req = meta->req;
                    const usize exp_al = meta->align;
                    lk.unlock();
                    // MemoryViolationKind::DoubleFree == 0
                    detail::on_caching_violation(0u, p, exp_req, bytes, exp_al, align);
                    return;
                }
                if (bytes != meta->req) {
                    const usize exp_req = meta->req;
                    const usize exp_al = meta->align;
                    lk.unlock();
                    // MemoryViolationKind::SizeMismatch == 2
                    detail::on_caching_violation(2u, p, exp_req, bytes, exp_al, align);
                }
                if (align != meta->align) {
                    const usize exp_req = meta->req;
                    const usize exp_al = meta->align;
                    lk.unlock();
                    // MemoryViolationKind::AlignMismatch == 3
                    detail::on_caching_violation(3u, p, exp_req, bytes, exp_al, align);
                }
                if (!lk.owns_lock()) {
                    lk.lock();
                    meta = self->m_block_cap.get(p);
                }
                if (meta) {
                    actual_bytes = meta->cap;
                    align = meta->align;
                }
            }
            if ((found_meta || bytes >= self->m_min_cache) &&
                actual_bytes >= self->m_min_cache &&
                actual_bytes <= self->m_max_cached &&
                self->m_cached_bytes <= self->m_max_cached - actual_bytes) {
                detail::AllocatorMetadataGuard meta_guard;
                const BlockKey key{actual_bytes, align};
                Array<void*>* bucket = self->m_free.get(key);
                if (!bucket) {
                    bucket = self->m_free.try_insert(key, Array<void*>(self->m_upstream)).value;
                }
                bucket->push_back(p);
                if (CachedBlockMeta* meta = self->m_block_cap.get(p)) {
                    meta->in_cache = true;
                } else {
                    self->m_block_cap.put(p, CachedBlockMeta{actual_bytes, bytes, align, true});
                    self->m_tracked_blocks.store(self->m_block_cap.size(), MemoryOrder::Relaxed);
                }
                self->m_cached_bytes += actual_bytes;
                lk.unlock();
                detail::on_caching_pool_put(up, p, bytes, actual_bytes, align);
                return;
            }
            if (self->m_block_cap.remove(p)) {
                self->m_tracked_blocks.store(self->m_block_cap.size(), MemoryOrder::Relaxed);
            }
        }
        up->free_bytes(p, actual_bytes, align);
    }

    static void* realloc_cb(void* ctx, void* p, usize old_bytes, usize new_bytes, usize align) noexcept {
        auto* self = static_cast<CachingAllocator*>(ctx);
        if (!p) return alloc_cb(ctx, new_bytes, align);
        if (new_bytes == 0u) {
            free_cb(ctx, p, old_bytes, align);
            return nullptr;
        }
        if (self->m_follow_default_alloc) {
            void* routed_out = nullptr;
            if (detail::try_route_diag_owned_realloc(p, old_bytes, new_bytes, align, routed_out)) {
                return routed_out;
            }
        }
        if (self->should_bypass_now()) {
            if (self->cached_bytes() > 0u) {
                self->release_cached();
            }
            return self->active_upstream()->try_realloc_bytes(p, old_bytes, new_bytes, align);
        }

        Allocator* up = self->active_upstream();
        usize safe_old_req = old_bytes;
        usize safe_old_align = align;
        bool tracked_in_cache_meta = false;
        if (old_bytes >= self->m_min_cache || self->m_tracked_blocks.load(MemoryOrder::Relaxed) != 0u) {
            UniqueLock<Mutex> lk(self->m_mu);
            if (CachedBlockMeta* meta = self->m_block_cap.get(p)) {
                tracked_in_cache_meta = true;
                if (meta->in_cache) {
                    const usize exp_req = meta->req;
                    const usize exp_al = meta->align;
                    lk.unlock();
                    detail::on_caching_violation(0u, p, exp_req, old_bytes, exp_al, align);
                    return nullptr;
                }
                safe_old_req = meta->req;
                safe_old_align = meta->align;
                if (old_bytes != meta->req) {
                    lk.unlock();
                    detail::on_caching_violation(2u, p, safe_old_req, old_bytes, safe_old_align, align);
                }
                if (align != safe_old_align) {
                    if (lk.owns_lock()) lk.unlock();
                    detail::on_caching_violation(3u, p, safe_old_req, old_bytes, safe_old_align, align);
                }
                if (!lk.owns_lock()) {
                    lk.lock();
                    meta = self->m_block_cap.get(p);
                }
                if (meta && new_bytes >= self->m_min_cache && new_bytes <= meta->cap && align == meta->align) {
                    const usize prev_req = meta->req;
                    meta->req = new_bytes;
                    lk.unlock();
                    detail::on_caching_alloc_attempt(new_bytes, align);
                    detail::on_caching_inplace_realloc(up, p, prev_req, new_bytes);
                    return p;
                }
            }
        }

        if (!tracked_in_cache_meta && old_bytes < self->m_min_cache && new_bytes < self->m_min_cache) {
            void* rp = up->try_realloc_bytes(p, old_bytes, new_bytes, align);
            if (!rp) {
                self->release_cached();
                rp = up->try_realloc_bytes(p, old_bytes, new_bytes, align);
            }
            return rp;
        }
        if (!tracked_in_cache_meta && new_bytes == old_bytes) return p;
        void* np = alloc_cb(ctx, new_bytes, align);
        if (!np) return nullptr;
        const usize copy_len = min(min(old_bytes, safe_old_req), new_bytes);
        if (copy_len > 0u) {
            mem_copy(np, p, copy_len);
        }
        free_cb(ctx, p, safe_old_req, safe_old_align);
        return np;
    }

    Allocator m_alloc{};
    Allocator* m_upstream = nullptr;
    usize m_min_cache = 0;
    usize m_max_cached = 0;
    Mutex m_mu{};
    HashMap<BlockKey, Array<void*>> m_free;
    HashMap<void*, CachedBlockMeta> m_block_cap;
    usize m_cached_bytes = 0;
    Atomic<usize> m_tracked_blocks{0u};
    Atomic<bool> m_bypass_on_diag{false};
    bool m_follow_default_alloc = false;
};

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
