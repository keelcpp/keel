#include "keel/memory.h"
#include "keel/allocators.h"
#include "keel/arena.h"
#include "keel/bits.h"
#include "keel/io.h"
#include "keel/memory_diag.h"
#include "keel/sysinfo.h"

#include <cstdlib>
#include <cstring>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#endif

#if defined(_WIN32)
#include "win32_compat.h"
#include <malloc.h>
#elif !defined(__EMSCRIPTEN__)
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace keel {

void memory_trim() noexcept {
#if defined(_WIN32)
    keel::discard(_heapmin());
#elif defined(__GLIBC__)
    keel::discard(::malloc_trim(0));
#endif
}

#if !defined(__GNUC__) && !defined(__clang__)
void mem_copy(void* dst, const void* src, usize bytes) noexcept {
    if (bytes > 0) {
        std::memcpy(dst, src, bytes);
    }
}

void mem_move(void* dst, const void* src, usize bytes) noexcept {
    if (bytes > 0) {
        std::memmove(dst, src, bytes);
    }
}

void mem_set(void* dst, u8 val, usize bytes) noexcept {
    if (bytes > 0) {
        std::memset(dst, val, bytes);
    }
}

i32 mem_cmp(const void* a, const void* b, usize bytes) noexcept {
    if (bytes == 0) return 0;
    return as<i32>(std::memcmp(a, b, bytes));
}

const void* mem_chr(const void* hay, u8 byte, usize bytes) noexcept {
    if (bytes == 0) return nullptr;
    return std::memchr(hay, as<i32>(byte), bytes);
}

namespace detail {
usize rt_cstr_len(const char* s) noexcept {
    return std::strlen(s);
}

i32 rt_char_cmp(const char* a, const char* b, usize n) noexcept {
    return as<i32>(std::memcmp(a, b, n));
}
} // namespace detail
#endif

namespace detail {
[[nodiscard]] bool should_trap_no_alloc() noexcept;
void on_no_alloc_violation(usize size, usize align) noexcept;
[[nodiscard]] bool should_track_raw_tag_alloc() noexcept;
void on_raw_tagged_alloc(void* ptr, usize size) noexcept;
[[nodiscard]] bool has_raw_tagged_blocks() noexcept;
void on_raw_tagged_free(void* ptr) noexcept;
void on_raw_tagged_realloc(void* old_ptr, void* new_ptr, usize new_size) noexcept;
void on_arena_commit(usize delta_bytes) noexcept;
void on_arena_decommit(usize released_bytes) noexcept;
[[nodiscard]] Allocator* bootstrap_default_allocator() noexcept;
} // namespace detail

namespace {

template <typename T> struct AtomicSlot {
    T m_val;

    [[nodiscard]] T load_acquire() const noexcept {
#if defined(__clang__) || defined(__GNUC__)
        return __atomic_load_n(&m_val, __ATOMIC_ACQUIRE);
#elif defined(_WIN32)
        T v = *static_cast<const volatile T*>(&m_val);
        MemoryBarrier();
        return v;
#else
        return m_val;
#endif
    }

    void store_release(T v) noexcept {
#if defined(__clang__) || defined(__GNUC__)
        __atomic_store_n(&m_val, v, __ATOMIC_RELEASE);
#elif defined(_WIN32)
        MemoryBarrier();
        *static_cast<volatile T*>(&m_val) = v;
        MemoryBarrier();
#else
        m_val = v;
#endif
    }
};

constinit AtomicSlot<OomHandler> g_oom_handler{nullptr};
constinit AtomicSlot<void*> g_oom_user_data{nullptr};

void* sys_alloc(void*, usize size, usize align) noexcept {
    if (size == 0) return nullptr;
    if (detail::should_trap_no_alloc()) [[unlikely]] {
        detail::on_no_alloc_violation(size, align);
    }
    const usize u_align = (align < kDefaultAlign) ? kDefaultAlign : align;
    void* out_ptr = nullptr;
#if defined(_WIN32)
    out_ptr = _aligned_malloc(size, u_align);
#else
    if (u_align <= alignof(std::max_align_t)) {
        out_ptr = std::malloc(size);
    } else if (posix_memalign(&out_ptr, u_align, size) != 0) {
        out_ptr = nullptr;
    }
#endif
    if (out_ptr && detail::should_track_raw_tag_alloc()) [[unlikely]] {
        detail::on_raw_tagged_alloc(out_ptr, size);
    }
    return out_ptr;
}

void* sys_realloc(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept {
    if (!ptr) return sys_alloc(ctx, new_size, align);
    if (new_size == 0) {
        if (detail::has_raw_tagged_blocks()) [[unlikely]] {
            detail::on_raw_tagged_free(ptr);
        }
#if defined(_WIN32)
        _aligned_free(ptr);
#else
        std::free(ptr);
#endif
        return nullptr;
    }
    if (detail::should_trap_no_alloc()) [[unlikely]] {
        detail::on_no_alloc_violation(new_size, align);
    }
    const bool check_tag = detail::has_raw_tagged_blocks() || detail::should_track_raw_tag_alloc();
    const usize u_align = (align < kDefaultAlign) ? kDefaultAlign : align;
    void* new_ptr = nullptr;
#if defined(_WIN32)
    keel::unused(old_size);
    new_ptr = _aligned_realloc(ptr, new_size, u_align);
#else
    if (u_align <= alignof(std::max_align_t)) {
        new_ptr = std::realloc(ptr, new_size);
    } else {
        const bool prev_tag_check = check_tag;
        keel::unused(prev_tag_check);
        const usize sys_u_align = u_align;
        if (posix_memalign(&new_ptr, sys_u_align, new_size) != 0) {
            new_ptr = nullptr;
        }
        if (new_ptr) {
            if (old_size > 0) {
                const usize copy_bytes = min(old_size, new_size);
                mem_copy(new_ptr, ptr, copy_bytes);
            }
            std::free(ptr);
        }
    }
#endif
    if (new_ptr && check_tag) [[unlikely]] {
        detail::on_raw_tagged_realloc(ptr, new_ptr, new_size);
    }
    return new_ptr;
}

void sys_free(void*, void* ptr, usize, usize) noexcept {
    if (!ptr) return;
    if (detail::has_raw_tagged_blocks()) [[unlikely]] {
        detail::on_raw_tagged_free(ptr);
    }
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

constinit Allocator g_system_allocator{
    .alloc = &sys_alloc,
    .realloc = &sys_realloc,
    .free = &sys_free,
    .ctx = nullptr,
};

constinit AtomicSlot<Allocator*> g_default_allocator{nullptr};

constexpr usize kCommitGranularity = 64 * 1024; // Commit in 64 KB chunks

bool checked_align_up(usize val, usize align, usize& out) noexcept {
    const usize mask = align - 1;
    if (val > Limits<usize>::kMax - mask) [[unlikely]] {
        return false;
    }
    out = (val + mask) & ~mask;
    return true;
}

} // namespace

void set_oom_handler(OomHandler handler, void* user_data) noexcept {
    g_oom_user_data.store_release(user_data);
    g_oom_handler.store_release(handler);
}

[[noreturn]] void handle_oom(usize size, usize align) {
    OomHandler handler = g_oom_handler.load_acquire();
    if (handler) {
        handler(size, align, g_oom_user_data.load_acquire());
    }
    stderr_write("keel: out of memory\n");
    stderr_flush();
    std::abort();
}

Allocator* system_allocator() noexcept { return &g_system_allocator; }

Allocator* default_allocator() noexcept {
    Allocator* p = g_default_allocator.load_acquire();
    if (!p) [[unlikely]] {
        Allocator* boot = detail::bootstrap_default_allocator();
        Allocator* cur = g_default_allocator.load_acquire();
        if (!cur) {
            g_default_allocator.store_release(boot);
            return boot;
        }
        return cur;
    }
    return p;
}

void set_default_allocator(Allocator* alloc) noexcept {
    g_default_allocator.store_release(alloc ? alloc : &g_system_allocator);
}

Allocator* default_caching_allocator() noexcept {
    static CachingAllocator* s_instance = []() noexcept -> CachingAllocator* {
        IgnoreLeaksScope ignore;
        alignas(CachingAllocator) static u8 s_storage[sizeof(CachingAllocator)];
        return ::new (static_cast<void*>(s_storage)) CachingAllocator(system_allocator());
    }();
    return s_instance->allocator();
}

QuotaAllocator* QuotaAllocator::create(Allocator* upstream) {
    Allocator* host = default_allocator();
    void* mem = host->alloc_bytes(sizeof(QuotaAllocator), alignof(QuotaAllocator));
    return ::new (mem) QuotaAllocator(upstream ? upstream : default_caching_allocator());
}

void QuotaAllocator::destroySelf() noexcept {
    Allocator* host = default_allocator();
    this->~QuotaAllocator();
    host->free_bytes(this, sizeof(QuotaAllocator), alignof(QuotaAllocator));
}

// ============================================================================
// Arena
// ============================================================================

Arena::Arena(usize reserve_size, Allocator* upstream) noexcept : m_upstream(upstream) {
    init_allocator();
    if (reserve_size == 0) reserve_size = kDefaultReserveSize;
    if (!checked_align_up(reserve_size, kCommitGranularity, m_reserved)) {
        m_reserved = 0;
        return;
    }
#if defined(_WIN32)
    m_base = static_cast<u8*>(VirtualAlloc(nullptr, static_cast<SIZE_T>(m_reserved), MEM_RESERVE, PAGE_NOACCESS));
    if (!m_base) {
        m_reserved = 0;
    }
#elif defined(__EMSCRIPTEN__)
    // On 32-bit WebAssembly, virtual memory reservation without commit is not available;
    // allocate a page-aligned reserved arena block upfront so pointers and SIMD alignments remain valid.
    m_committed = m_reserved;
    void* aligned_ptr = nullptr;
    if (posix_memalign(&aligned_ptr, 4096, m_committed) == 0) {
        m_base = static_cast<u8*>(aligned_ptr);
        detail::on_arena_commit(m_committed);
    } else {
        m_base = nullptr;
        m_committed = 0;
        m_reserved = 0;
    }
#else
    void* p = mmap(nullptr, m_reserved, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        m_base = nullptr;
        m_reserved = 0;
    } else {
        m_base = static_cast<u8*>(p);
    }
#endif
}

Arena::~Arena() noexcept { release_memory(); }

Arena::Arena(Arena&& other) noexcept
    : m_base(other.m_base), m_offset(other.m_offset), m_committed(other.m_committed), m_reserved(other.m_reserved),
      m_last_alloc_end(other.m_last_alloc_end), m_overflow_used(other.m_overflow_used), m_dtor_head(other.m_dtor_head),
      m_overflow_head(other.m_overflow_head), m_upstream(other.m_upstream), m_has_bump_chunk(other.m_has_bump_chunk) {
    init_allocator();
    other.m_base = nullptr;
    other.m_offset = 0;
    other.m_committed = 0;
    other.m_reserved = 0;
    other.m_last_alloc_end = 0;
    other.m_overflow_used = 0;
    other.m_dtor_head = nullptr;
    other.m_overflow_head = nullptr;
    other.m_has_bump_chunk = false;
}

Arena& Arena::operator=(Arena&& other) noexcept {
    if (this != &other) {
        release_memory();
        m_base = other.m_base;
        m_offset = other.m_offset;
        m_committed = other.m_committed;
        m_reserved = other.m_reserved;
        m_last_alloc_end = other.m_last_alloc_end;
        m_overflow_used = other.m_overflow_used;
        m_dtor_head = other.m_dtor_head;
        m_overflow_head = other.m_overflow_head;
        m_upstream = other.m_upstream;
        m_has_bump_chunk = other.m_has_bump_chunk;
        other.m_base = nullptr;
        other.m_offset = 0;
        other.m_committed = 0;
        other.m_reserved = 0;
        other.m_last_alloc_end = 0;
        other.m_overflow_used = 0;
        other.m_dtor_head = nullptr;
        other.m_overflow_head = nullptr;
        other.m_has_bump_chunk = false;
    }
    return *this;
}

void Arena::init_allocator() noexcept {
    m_allocator.ctx = this;
    m_allocator.alloc = [](void* ctx, usize size, usize align) noexcept -> void* {
        return static_cast<Arena*>(ctx)->try_alloc(size, align);
    };
    m_allocator.realloc = [](void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept -> void* {
        return static_cast<Arena*>(ctx)->try_realloc(ptr, old_size, new_size, align);
    };
    m_allocator.free = [](void* ctx, void* ptr, usize size, usize) noexcept {
        Arena* self = static_cast<Arena*>(ctx);
        if (!ptr || size == 0) return;
        if (!self->m_has_bump_chunk) {
            if (self->m_base && static_cast<u8*>(ptr) + size == self->m_base + self->m_offset) {
                self->m_offset -= size;
                self->m_last_alloc_end = self->m_offset;
            }
        } else if (self->m_overflow_head && self->m_overflow_head->is_bump_chunk) {
            u8* base = self->m_overflow_head->data;
            if (static_cast<u8*>(ptr) > base &&
                static_cast<u8*>(ptr) + size == base + self->m_overflow_head->chunk_used) {
                self->m_overflow_head->chunk_used -= size;
                self->m_overflow_used -= size;
            }
        }
    };
}

void* Arena::alloc_overflow(usize size, usize align) noexcept {
    constexpr usize kMinOverflowChunkSize = 1024 * 1024; // 1 MiB chunk when bumping in overflow mode
    Allocator* upstream = m_upstream ? m_upstream : default_allocator();
    const bool is_bump = m_has_bump_chunk || !m_base || (m_reserved - m_offset) <= kCommitGranularity;
    const usize payload_cap = is_bump ? max(size, kMinOverflowChunkSize) : size;
    const usize block_align = max(align, max(kDefaultAlign, alignof(OverflowBlock)));

    usize data_offset = 0;
    if (!checked_align_up(sizeof(OverflowBlock), align, data_offset)) [[unlikely]] {
        return nullptr;
    }
    if (payload_cap > Limits<usize>::kMax - data_offset) [[unlikely]] {
        return nullptr;
    }
    if (size > Limits<usize>::kMax - m_overflow_used) [[unlikely]] {
        return nullptr;
    }
    if (m_offset > Limits<usize>::kMax - (m_overflow_used + size)) [[unlikely]] {
        return nullptr;
    }

    const usize total_alloc = data_offset + payload_cap;
    u8* raw = static_cast<u8*>(upstream->try_alloc_bytes(total_alloc, block_align));
    if (!raw) [[unlikely]] {
        return nullptr;
    }

    auto* blk = ::new (raw) OverflowBlock{};
    blk->prev = m_overflow_head;
    blk->data = raw + data_offset;
    blk->chunk_used = size;
    blk->chunk_cap = payload_cap;
    blk->birth_slab_offset = m_offset;
    blk->birth_overflow_used = m_overflow_used;
    blk->alloc_bytes = total_alloc;
    blk->alloc_align = block_align;
    blk->is_bump_chunk = is_bump;

    m_overflow_head = blk;
    m_overflow_used += size;
    if (is_bump) {
        m_has_bump_chunk = true;
    }
    return blk->data;
}

void* Arena::try_alloc(usize size, usize align) noexcept {
    KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
    if (size == 0) return nullptr;

    if (!m_has_bump_chunk && m_base != nullptr) {
        usize aligned_addr = 0;
        const usize base_addr = reinterpret_cast<usize>(m_base);
        if (base_addr <= Limits<usize>::kMax - m_offset &&
            checked_align_up(base_addr + m_offset, align, aligned_addr)) {
            const usize aligned_offset = aligned_addr - base_addr;
            if (size <= m_reserved && aligned_offset <= m_reserved - size) {
                const usize new_offset = aligned_offset + size;
                if (new_offset <= Limits<usize>::kMax - m_overflow_used) {
                    if (new_offset > m_committed) {
                        usize aligned_commit = new_offset;
                        if (!checked_align_up(new_offset, kCommitGranularity, aligned_commit)) {
                            aligned_commit = m_reserved;
                        }
                        const usize target_commit = min(aligned_commit, m_reserved);
                        const usize commit_bytes = target_commit - m_committed;
#if defined(_WIN32)
                        // Commits pages inside the already-MEM_RESERVE'd region `m_base` (released as a whole in ~Arena).
                        if (!VirtualAlloc(m_base + m_committed, static_cast<SIZE_T>(commit_bytes), MEM_COMMIT, //-V773
                                          PAGE_READWRITE)) [[unlikely]] {
                            return nullptr;
                        }
#elif !defined(__EMSCRIPTEN__)
                        if (mprotect(m_base + m_committed, commit_bytes, PROT_READ | PROT_WRITE) != 0) [[unlikely]] {
                            return nullptr;
                        }
#endif
                        detail::on_arena_commit(commit_bytes);
                        m_committed = target_commit;
                    }
                    m_offset = new_offset;
                    m_last_alloc_end = new_offset;
                    return m_base + aligned_offset;
                }
            }
        }
    } else if (m_has_bump_chunk && m_overflow_head != nullptr && m_overflow_head->is_bump_chunk) {
        usize aligned_addr = 0;
        const usize base_addr = reinterpret_cast<usize>(m_overflow_head->data);
        if (base_addr <= Limits<usize>::kMax - m_overflow_head->chunk_used &&
            checked_align_up(base_addr + m_overflow_head->chunk_used, align, aligned_addr)) {
            const usize aligned_offset = aligned_addr - base_addr;
            if (size <= m_overflow_head->chunk_cap && aligned_offset <= m_overflow_head->chunk_cap - size) {
                const usize new_chunk_used = aligned_offset + size;
                const usize delta = new_chunk_used - m_overflow_head->chunk_used;
                if (delta <= Limits<usize>::kMax - m_overflow_used &&
                    m_offset <= Limits<usize>::kMax - (m_overflow_used + delta)) {
                    m_overflow_head->chunk_used = new_chunk_used;
                    m_overflow_used += delta;
                    return m_overflow_head->data + aligned_offset;
                }
            }
        }
    }

    return alloc_overflow(size, align);
}

void* Arena::alloc(usize size, usize align) {
    KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
    if (size == 0) return nullptr;
    void* p = try_alloc(size, align);
    if (!p) [[unlikely]] {
        handle_oom(size, align);
    }
    return p;
}

bool Arena::try_extend(void* ptr, usize old_size, usize new_size) noexcept {
    if (!ptr) return false;
    u8* byte_ptr = static_cast<u8*>(ptr);

    if (!m_has_bump_chunk) {
        if (!m_base) return false;
        if (byte_ptr < m_base || byte_ptr + old_size != m_base + m_offset) {
            return false;
        }
        if (new_size <= old_size) {
            m_offset = as<usize>(byte_ptr - m_base) + new_size;
            m_last_alloc_end = m_offset;
            return true;
        }
        const usize extra = new_size - old_size;
        if (extra > Limits<usize>::kMax - m_offset) {
            return false;
        }
        const usize new_offset = m_offset + extra;
        if (new_offset > m_reserved || new_offset > Limits<usize>::kMax - m_overflow_used) {
            return false;
        }
        if (new_offset > m_committed) {
            usize aligned_commit = new_offset;
            if (!checked_align_up(new_offset, kCommitGranularity, aligned_commit)) {
                aligned_commit = m_reserved;
            }
            const usize target_commit = min(aligned_commit, m_reserved);
            const usize commit_bytes = target_commit - m_committed;
#if defined(_WIN32)
            // Commits pages inside the already-MEM_RESERVE'd region `m_base` (released as a whole in ~Arena).
            if (!VirtualAlloc(m_base + m_committed, static_cast<SIZE_T>(commit_bytes), MEM_COMMIT, PAGE_READWRITE)) { //-V773
                return false;
            }
#elif !defined(__EMSCRIPTEN__)
            if (mprotect(m_base + m_committed, commit_bytes, PROT_READ | PROT_WRITE) != 0) {
                return false;
            }
#endif
            detail::on_arena_commit(commit_bytes);
            m_committed = target_commit;
        }
        m_offset = new_offset;
        m_last_alloc_end = new_offset;
        return true;
    }

    if (m_overflow_head && m_overflow_head->is_bump_chunk) {
        u8* base = m_overflow_head->data;
        if (byte_ptr < base || byte_ptr + old_size != base + m_overflow_head->chunk_used) {
            return false;
        }
        if (new_size <= old_size) {
            const usize new_chunk_used = as<usize>(byte_ptr - base) + new_size;
            if (new_chunk_used == 0) {
                return false;
            }
            const usize shrink = m_overflow_head->chunk_used - new_chunk_used;
            m_overflow_head->chunk_used = new_chunk_used;
            m_overflow_used -= shrink;
            return true;
        }
        const usize extra = new_size - old_size;
        if (extra > m_overflow_head->chunk_cap - m_overflow_head->chunk_used) {
            return false;
        }
        if (extra > Limits<usize>::kMax - m_overflow_used || m_offset > Limits<usize>::kMax - (m_overflow_used + extra)) {
            return false;
        }
        m_overflow_head->chunk_used += extra;
        m_overflow_used += extra;
        return true;
    }

    return false;
}

void* Arena::try_realloc(void* ptr, usize old_size, usize new_size, usize align) noexcept {
    if (!ptr) return try_alloc(new_size, align);
    if (new_size == 0) {
        keel::discard(try_extend(ptr, old_size, 0));
        return nullptr;
    }

    if ((reinterpret_cast<usize>(ptr) & (align - 1)) == 0 && try_extend(ptr, old_size, new_size)) {
        return ptr;
    }

    void* new_ptr = try_alloc(new_size, align);
    if (new_ptr && old_size > 0) {
        mem_copy(new_ptr, ptr, min(old_size, new_size));
    }
    return new_ptr;
}

void* Arena::realloc(void* ptr, usize old_size, usize new_size, usize align) {
    if (!ptr) return alloc(new_size, align);
    if (new_size == 0) {
        keel::discard(try_extend(ptr, old_size, 0));
        return nullptr;
    }
    void* new_ptr = try_realloc(ptr, old_size, new_size, align);
    if (!new_ptr) [[unlikely]] {
        handle_oom(new_size, align);
    }
    return new_ptr;
}

void Arena::run_destructors_from(usize offset) noexcept {
    while (m_dtor_head && m_dtor_head->offset >= offset) {
        DtorNode* node = m_dtor_head;
        m_dtor_head = node->next;
        node->destroy(node->obj);
    }
}

void Arena::free_overflow_from(usize offset) noexcept {
    Allocator* upstream = m_upstream ? m_upstream : default_allocator();
    while (m_overflow_head && m_overflow_head->birth_mark() >= offset) {
        OverflowBlock* blk = m_overflow_head;
        m_overflow_head = blk->prev;
        m_overflow_used = blk->birth_overflow_used;
        const usize bytes = blk->alloc_bytes;
        const usize align = blk->alloc_align;
        blk->~OverflowBlock();
        upstream->free_bytes(blk, bytes, align);
    }
    if (m_overflow_head && m_overflow_head->is_bump_chunk) {
        m_offset = m_overflow_head->birth_slab_offset;
        const usize new_chunk_used = offset - m_offset - m_overflow_head->birth_overflow_used;
        m_overflow_head->chunk_used = new_chunk_used;
        m_overflow_used = m_overflow_head->birth_overflow_used + new_chunk_used;
        m_has_bump_chunk = true;
    } else {
        m_has_bump_chunk = false;
        m_offset = offset - m_overflow_used;
    }
    m_last_alloc_end = m_offset;
}

void Arena::reset() noexcept { rewind_to(0); }

void Arena::rewind_to(usize offset) noexcept {
    KEEL_ASSERT(offset <= used());
    run_destructors_from(offset);
    free_overflow_from(offset);
}

void Arena::release_memory() noexcept {
    rewind_to(0);
    if (m_base) {
        if (m_committed > 0) {
            detail::on_arena_decommit(m_committed);
        }
#if defined(_WIN32)
        VirtualFree(m_base, 0, MEM_RELEASE);
#elif defined(__EMSCRIPTEN__)
        std::free(m_base);
#else
        munmap(m_base, m_reserved);
#endif
        m_base = nullptr;
    }
    m_offset = 0;
    m_committed = 0;
    m_reserved = 0;
    m_last_alloc_end = 0;
    m_overflow_used = 0;
    m_has_bump_chunk = false;
}

namespace detail {
[[nodiscard]] bool should_trap_no_alloc() noexcept;
void on_no_alloc_violation(usize size, usize align) noexcept;
[[nodiscard]] bool should_track_raw_tag_alloc() noexcept;
void on_raw_tagged_alloc(void* ptr, usize size) noexcept;
[[nodiscard]] bool has_raw_tagged_blocks() noexcept;
void on_raw_tagged_free(void* ptr) noexcept;
void on_raw_tagged_realloc(void* old_ptr, void* new_ptr, usize new_size) noexcept;
void on_arena_commit(usize delta_bytes) noexcept;
void on_arena_decommit(usize released_bytes) noexcept;
[[nodiscard]] Allocator* bootstrap_default_allocator() noexcept;
} // namespace detail

namespace {
struct ScratchPool {
    Arena arenas[2];
};

ScratchPool& thread_scratch_pool() noexcept {
    thread_local ScratchPool pool;
    return pool;
}
} // namespace

ArenaTemp get_scratch(Arena* const* conflicts, usize conflict_count) noexcept {
    ScratchPool& pool = thread_scratch_pool();
    for (int i = 0; i < 2; ++i) {
        Arena* candidate = &pool.arenas[i];
        bool has_conflict = false;
        if (conflicts) {
            for (usize c = 0; c < conflict_count; ++c) {
                if (conflicts[c] == candidate) {
                    has_conflict = true;
                    break;
                }
            }
        }
        if (!has_conflict) {
            return candidate->begin_temp();
        }
    }
    KEEL_ASSERT(false && "all thread-local scratch arenas are in conflict");
    return pool.arenas[0].begin_temp();
}

ArenaTemp get_scratch(const Allocator* conflict_alloc) noexcept {
    if (conflict_alloc && conflict_alloc->ctx) {
        Arena* conflict = static_cast<Arena*>(conflict_alloc->ctx);
        return get_scratch(&conflict, 1);
    }
    return get_scratch(nullptr, 0);
}

// ============================================================================
// SIMD/SWAR + Crochemore–Perrin Two-Way O(N + M) Search Engine
// ============================================================================

namespace detail {
[[nodiscard]] bool should_trap_no_alloc() noexcept;
void on_no_alloc_violation(usize size, usize align) noexcept;
[[nodiscard]] bool should_track_raw_tag_alloc() noexcept;
void on_raw_tagged_alloc(void* ptr, usize size) noexcept;
[[nodiscard]] bool has_raw_tagged_blocks() noexcept;
void on_raw_tagged_free(void* ptr) noexcept;
void on_raw_tagged_realloc(void* old_ptr, void* new_ptr, usize new_size) noexcept;
void on_arena_commit(usize delta_bytes) noexcept;
void on_arena_decommit(usize released_bytes) noexcept;
[[nodiscard]] Allocator* bootstrap_default_allocator() noexcept;
} // namespace detail

namespace {

// Approximate English / UTF-8 / code / JSON byte rarity rank (higher = rarer = fewer false positives).
constexpr u8 kMemSearchByteRank[256] = {
    240, 250, 250, 250, 250, 250, 250, 250, 250, 140, 90,  245, 240, 130, 250, 250,
    250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250,
    10,  210, 80,  200, 205, 195, 190, 175, 135, 135, 180, 185, 75,  110, 85,  115,
    95,  95,  105, 115, 120, 120, 125, 125, 125, 125, 85,  150, 170, 130, 170, 200,
    205, 130, 160, 135, 145, 120, 155, 165, 155, 130, 215, 195, 145, 150, 140, 145,
    150, 225, 140, 130, 130, 160, 185, 175, 210, 180, 225, 155, 190, 155, 220, 100,
    220, 25,  110, 55,  65,  15,  90,  95,  65,  30,  210, 140, 50,  75,  35,  30,
    80,  215, 35,  35,  20,  60,  125, 100, 175, 95,  205, 140, 185, 140, 220, 250,
    190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190,
    190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190,
    190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190,
    190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190,
    210, 210, 180, 170, 195, 195, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200,
    160, 160, 195, 195, 205, 205, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210,
    185, 185, 175, 185, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195,
    215, 220, 220, 220, 225, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
};

inline void pick_rare_pair(const u8* needle, usize needle_len, usize& off1, usize& off2) noexcept {
    const usize scan_end = keel::min<usize>(needle_len, 64);
    usize r1 = needle_len - 1;
    u8 best1 = kMemSearchByteRank[needle[r1]];
    usize r2 = 0;
    u8 best2 = kMemSearchByteRank[needle[0]];
    if (best2 > best1) {
        keel::swap(r1, r2);
        keel::swap(best1, best2);
    }
    for (usize i = 1; i + 1 < scan_end; ++i) {
        const u8 rk = kMemSearchByteRank[needle[i]];
        if (rk > best1) {
            if (needle[i] != needle[r1]) {
                r2 = r1;
                best2 = best1;
            }
            r1 = i;
            best1 = rk;
        } else if (rk > best2 && i != r1 && needle[i] != needle[r1]) {
            r2 = i;
            best2 = rk;
        }
    }
    if (r1 == r2) {
        r1 = 0;
        r2 = needle_len - 1;
    }
    off1 = r1;
    off2 = r2;
}

struct FwdByteAccessor {
    const u8* base;
    [[nodiscard]] inline u8 operator[](usize i) const noexcept { return base[i]; }
};

struct RevByteAccessor {
    const u8* last;
    [[nodiscard]] inline u8 operator[](usize i) const noexcept { return *(last - i); }
};

template <typename Accessor>
void two_way_maximal_suffix(Accessor s, usize n, bool order_gt, usize& out_crit, usize& out_period) noexcept {
    usize ms = kInvalidIndex;
    usize j = 0;
    usize k = 1;
    usize p = 1;
    while (j + k < n) {
        const u8 a = s[j + k];
        const u8 b = s[ms + k];
        const bool less = order_gt ? (a > b) : (a < b);
        if (less) {
            j += k;
            k = 1;
            p = j - ms;
        } else if (a == b) {
            if (k != p) {
                ++k;
            } else {
                j += p;
                k = 1;
            }
        } else {
            ms = j;
            j = ms + 1;
            k = 1;
            p = 1;
        }
    }
    out_crit = ms + 1;
    out_period = p;
}

template <typename Accessor>
[[nodiscard]] usize two_way_search(Accessor hay, usize hay_len, Accessor needle, usize needle_len) noexcept {
    if (needle_len == 0) return 0;
    if (hay_len < needle_len) return kInvalidIndex;

    usize crit_lt = 0;
    usize per_lt = 1;
    usize crit_gt = 0;
    usize per_gt = 1;
    two_way_maximal_suffix(needle, needle_len, false, crit_lt, per_lt);
    two_way_maximal_suffix(needle, needle_len, true, crit_gt, per_gt);

    const usize crit = (crit_gt > crit_lt) ? crit_gt : crit_lt;
    const usize period = (crit_gt > crit_lt) ? per_gt : per_lt;

    bool periodic = (period <= needle_len - crit);
    for (usize i = 0; periodic && i < crit; ++i) {
        if (needle[i] != needle[period + i]) {
            periodic = false;
        }
    }

    const usize limit = hay_len - needle_len;
    if (periodic) {
        usize pos = 0;
        usize memory = 0;
        while (pos <= limit) {
            usize i = keel::max(crit, memory);
            while (i < needle_len && needle[i] == hay[pos + i]) {
                ++i;
            }
            if (i < needle_len) {
                pos += (i - crit + 1);
                memory = 0;
                continue;
            }
            usize j = crit;
            while (j > memory && needle[j - 1] == hay[pos + j - 1]) {
                --j;
            }
            if (j <= memory) {
                return pos;
            }
            pos += period;
            memory = needle_len - period;
        }
        return kInvalidIndex;
    }

    const usize shift_period = keel::max(crit, needle_len - crit) + 1;
    usize pos = 0;
    while (pos <= limit) {
        usize i = crit;
        while (i < needle_len && needle[i] == hay[pos + i]) {
            ++i;
        }
        if (i < needle_len) {
            pos += (i - crit + 1);
            continue;
        }
        usize j = crit;
        while (j > 0 && needle[j - 1] == hay[pos + j - 1]) {
            --j;
        }
        if (j == 0) {
            return pos;
        }
        pos += shift_period;
    }
    return kInvalidIndex;
}

[[nodiscard]] usize two_way_find_fwd(const u8* hay, usize hay_len, const u8* needle, usize needle_len) noexcept {
    return two_way_search(FwdByteAccessor{hay}, hay_len, FwdByteAccessor{needle}, needle_len);
}

[[nodiscard]] usize two_way_find_rev(const u8* hay, usize hay_len, const u8* needle, usize needle_len) noexcept {
    const usize rpos = two_way_search(RevByteAccessor{hay + hay_len - 1}, hay_len,
                                      RevByteAccessor{needle + needle_len - 1}, needle_len);
    return (rpos == kInvalidIndex) ? kInvalidIndex : ((hay_len - needle_len) - rpos);
}

#if defined(__x86_64__) || defined(_M_X64)
#if defined(__GNUC__) || defined(__clang__)
#define KEEL_MEM_TARGET_AVX2 __attribute__((target("avx2")))
#else
#define KEEL_MEM_TARGET_AVX2
#endif

KEEL_MEM_TARGET_AVX2 const void* mem_rchr_avx2(const u8* base, u8 byte, usize len) noexcept {
    const __m256i splat = _mm256_set1_epi8(as<char>(byte));
    usize rem = len;
    while (rem >= 32) {
        rem -= 32;
        const __m256i chunk = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(base + rem));
        const u32 mask = as<u32>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(chunk, splat)));
        if (mask != 0) {
            const usize hi_bit = 31u - as<usize>(countl_zero(mask));
            return base + rem + hi_bit;
        }
    }
    while (rem > 0) {
        --rem;
        if (base[rem] == byte) return base + rem;
    }
    return nullptr;
}

const void* mem_rchr_sse2(const u8* base, u8 byte, usize len) noexcept {
    const __m128i splat = _mm_set1_epi8(as<char>(byte));
    usize rem = len;
    while (rem >= 16) {
        rem -= 16;
        const __m128i chunk = _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + rem));
        const u32 mask = as<u32>(_mm_movemask_epi8(_mm_cmpeq_epi8(chunk, splat)));
        if (mask != 0) {
            const usize hi_bit = 31u - as<usize>(countl_zero(mask));
            return base + rem + hi_bit;
        }
    }
    while (rem > 0) {
        --rem;
        if (base[rem] == byte) return base + rem;
    }
    return nullptr;
}

KEEL_MEM_TARGET_AVX2 usize mem_find_avx2(const u8* hay, usize hay_len,
                                         const u8* needle, usize needle_len,
                                         usize off1, usize off2) noexcept {
    const __m256i v1 = _mm256_set1_epi8(as<char>(needle[off1]));
    const __m256i v2 = _mm256_set1_epi8(as<char>(needle[off2]));
    const usize limit = hay_len - needle_len;
    usize i = 0;
    usize verify_budget = 0;
    usize dense_streak = 0;

    while (i + 128 <= limit + 1 && dense_streak < 4) {
        const __m256i eq0 = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + off1)), v1);
        const __m256i eq1 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + 32 + off1)), v1);
        const __m256i eq2 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + 64 + off1)), v1);
        const __m256i eq3 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + 96 + off1)), v1);
        const __m256i any = _mm256_or_si256(_mm256_or_si256(eq0, eq1), _mm256_or_si256(eq2, eq3));
        if (_mm256_testz_si256(any, any)) [[likely]] {
            dense_streak = 0;
            i += 128;
            continue;
        }
        ++dense_streak;
        const __m256i eqs[4] = {eq0, eq1, eq2, eq3};
        for (usize blk = 0; blk < 4; ++blk) {
            if (_mm256_testz_si256(eqs[blk], eqs[blk])) {
                continue;
            }
            const usize blk_pos = i + blk * 32u;
            const __m256i c2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + blk_pos + off2));
            u32 mask = as<u32>(_mm256_movemask_epi8(_mm256_and_si256(eqs[blk], _mm256_cmpeq_epi8(c2, v2))));
            while (mask != 0) {
                const usize bit = as<usize>(countr_zero(mask));
                const usize pos = blk_pos + bit;
                if (mem_eq(hay + pos, needle, needle_len)) {
                    return pos;
                }
                verify_budget += needle_len;
                if (verify_budget > 128u + pos * 2u) [[unlikely]] {
                    const usize tw = two_way_find_fwd(hay + pos + 1, hay_len - (pos + 1), needle, needle_len);
                    return (tw == kInvalidIndex) ? kInvalidIndex : (pos + 1 + tw);
                }
                mask &= (mask - 1u);
            }
        }
        i += 128;
    }

    while (i + 32 <= limit + 1) {
        const __m256i c1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + off1));
        const __m256i c2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + i + off2));
        u32 mask = as<u32>(_mm256_movemask_epi8(_mm256_and_si256(_mm256_cmpeq_epi8(c1, v1),
                                                                  _mm256_cmpeq_epi8(c2, v2))));
        while (mask != 0) {
            const usize bit = as<usize>(countr_zero(mask));
            const usize pos = i + bit;
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            if (verify_budget > 128u + pos * 2u) [[unlikely]] {
                const usize tw = two_way_find_fwd(hay + pos + 1, hay_len - (pos + 1), needle, needle_len);
                return (tw == kInvalidIndex) ? kInvalidIndex : (pos + 1 + tw);
            }
            mask &= (mask - 1u);
        }
        i += 32;
    }

    for (; i <= limit; ++i) {
        if (hay[i + off1] == needle[off1] && hay[i + off2] == needle[off2] &&
            mem_eq(hay + i, needle, needle_len)) {
            return i;
        }
    }
    return kInvalidIndex;
}

usize mem_find_sse2(const u8* hay, usize hay_len,
                    const u8* needle, usize needle_len,
                    usize off1, usize off2) noexcept {
    const __m128i v1 = _mm_set1_epi8(as<char>(needle[off1]));
    const __m128i v2 = _mm_set1_epi8(as<char>(needle[off2]));
    const usize limit = hay_len - needle_len;
    usize i = 0;
    usize verify_budget = 0;

    while (i + 16 <= limit + 1) {
        const __m128i c1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(hay + i + off1));
        const __m128i c2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(hay + i + off2));
        u32 mask = as<u32>(_mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(c1, v1),
                                                           _mm_cmpeq_epi8(c2, v2))));
        while (mask != 0) {
            const usize bit = as<usize>(countr_zero(mask));
            const usize pos = i + bit;
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            if (verify_budget > 128u + pos * 2u) [[unlikely]] {
                const usize tw = two_way_find_fwd(hay + pos + 1, hay_len - (pos + 1), needle, needle_len);
                return (tw == kInvalidIndex) ? kInvalidIndex : (pos + 1 + tw);
            }
            mask &= (mask - 1u);
        }
        i += 16;
    }

    for (; i <= limit; ++i) {
        if (hay[i + off1] == needle[off1] && hay[i + off2] == needle[off2] &&
            mem_eq(hay + i, needle, needle_len)) {
            return i;
        }
    }
    return kInvalidIndex;
}

KEEL_MEM_TARGET_AVX2 usize mem_rfind_avx2(const u8* hay, usize hay_len,
                                          const u8* needle, usize needle_len,
                                          usize off1, usize off2) noexcept {
    const __m256i v1 = _mm256_set1_epi8(as<char>(needle[off1]));
    const __m256i v2 = _mm256_set1_epi8(as<char>(needle[off2]));
    usize rem = (hay_len - needle_len) + 1;
    usize verify_budget = 0;
    usize dense_streak = 0;

    while (rem >= 128 && dense_streak < 4) {
        rem -= 128;
        const __m256i eq0 = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + off1)), v1);
        const __m256i eq1 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + 32 + off1)), v1);
        const __m256i eq2 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + 64 + off1)), v1);
        const __m256i eq3 =
            _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + 96 + off1)), v1);
        const __m256i any = _mm256_or_si256(_mm256_or_si256(eq0, eq1), _mm256_or_si256(eq2, eq3));
        if (_mm256_testz_si256(any, any)) [[likely]] {
            dense_streak = 0;
            continue;
        }
        ++dense_streak;
        const __m256i eqs[4] = {eq0, eq1, eq2, eq3};
        for (usize rev_blk = 0; rev_blk < 4; ++rev_blk) {
            const usize blk = 3u - rev_blk;
            if (_mm256_testz_si256(eqs[blk], eqs[blk])) {
                continue;
            }
            const usize blk_pos = rem + blk * 32u;
            const __m256i c2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + blk_pos + off2));
            u32 mask = as<u32>(_mm256_movemask_epi8(_mm256_and_si256(eqs[blk], _mm256_cmpeq_epi8(c2, v2))));
            while (mask != 0) {
                const u32 bit = 31u - as<u32>(countl_zero(mask));
                const usize pos = blk_pos + as<usize>(bit);
                if (mem_eq(hay + pos, needle, needle_len)) {
                    return pos;
                }
                verify_budget += needle_len;
                const usize scanned = (hay_len - needle_len) - pos;
                if (verify_budget > 128u + scanned * 2u) [[unlikely]] {
                    if (pos == 0) return kInvalidIndex;
                    return two_way_find_rev(hay, pos + needle_len - 1, needle, needle_len);
                }
                mask ^= (u32{1u} << bit);
            }
        }
    }

    while (rem >= 32) {
        rem -= 32;
        const __m256i c1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + off1));
        const __m256i c2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(hay + rem + off2));
        u32 mask = as<u32>(_mm256_movemask_epi8(_mm256_and_si256(_mm256_cmpeq_epi8(c1, v1),
                                                                 _mm256_cmpeq_epi8(c2, v2))));
        while (mask != 0) {
            const u32 bit = 31u - as<u32>(countl_zero(mask));
            const usize pos = rem + as<usize>(bit);
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            const usize scanned = (hay_len - needle_len) - pos;
            if (verify_budget > 128u + scanned * 2u) [[unlikely]] {
                if (pos == 0) return kInvalidIndex;
                return two_way_find_rev(hay, pos + needle_len - 1, needle, needle_len);
            }
            mask ^= (u32{1u} << bit);
        }
    }

    while (rem > 0) {
        --rem;
        if (hay[rem + off1] == needle[off1] && hay[rem + off2] == needle[off2] &&
            mem_eq(hay + rem, needle, needle_len)) {
            return rem;
        }
    }
    return kInvalidIndex;
}

usize mem_rfind_sse2(const u8* hay, usize hay_len,
                     const u8* needle, usize needle_len,
                     usize off1, usize off2) noexcept {
    const __m128i v1 = _mm_set1_epi8(as<char>(needle[off1]));
    const __m128i v2 = _mm_set1_epi8(as<char>(needle[off2]));
    usize rem = (hay_len - needle_len) + 1;
    usize verify_budget = 0;

    while (rem >= 16) {
        rem -= 16;
        const __m128i c1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(hay + rem + off1));
        const __m128i c2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(hay + rem + off2));
        u32 mask = as<u32>(_mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(c1, v1),
                                                           _mm_cmpeq_epi8(c2, v2))));
        while (mask != 0) {
            const u32 bit = 31u - as<u32>(countl_zero(mask));
            const usize pos = rem + as<usize>(bit);
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            const usize scanned = (hay_len - needle_len) - pos;
            if (verify_budget > 128u + scanned * 2u) [[unlikely]] {
                if (pos == 0) return kInvalidIndex;
                return two_way_find_rev(hay, pos + needle_len - 1, needle, needle_len);
            }
            mask ^= (u32{1u} << bit);
        }
    }

    while (rem > 0) {
        --rem;
        if (hay[rem + off1] == needle[off1] && hay[rem + off2] == needle[off2] &&
            mem_eq(hay + rem, needle, needle_len)) {
            return rem;
        }
    }
    return kInvalidIndex;
}

#undef KEEL_MEM_TARGET_AVX2

#elif defined(__aarch64__) || defined(_M_ARM64)

const void* mem_rchr_neon(const u8* base, u8 byte, usize len) noexcept {
    const uint8x16_t splat = vdupq_n_u8(byte);
    usize rem = len;
    while (rem >= 16) {
        rem -= 16;
        const uint8x16_t chunk = vld1q_u8(base + rem);
        const uint8x8_t narrowed = vshrn_n_u16(vreinterpretq_u16_u8(vceqq_u8(chunk, splat)), 4);
        const u64 mask64 = vget_lane_u64(vreinterpret_u64_u8(narrowed), 0);
        if (mask64 != 0) {
            const usize lane = 15u - as<usize>(countl_zero(mask64) >> 2);
            return base + rem + lane;
        }
    }
    while (rem > 0) {
        --rem;
        if (base[rem] == byte) return base + rem;
    }
    return nullptr;
}

usize mem_find_neon(const u8* hay, usize hay_len,
                    const u8* needle, usize needle_len,
                    usize off1, usize off2) noexcept {
    const uint8x16_t v1 = vdupq_n_u8(needle[off1]);
    const uint8x16_t v2 = vdupq_n_u8(needle[off2]);
    const usize limit = hay_len - needle_len;
    usize i = 0;
    usize verify_budget = 0;

    while (i + 16 <= limit + 1) {
        const uint8x16_t c1 = vld1q_u8(hay + i + off1);
        const uint8x16_t c2 = vld1q_u8(hay + i + off2);
        const uint8x16_t both = vandq_u8(vceqq_u8(c1, v1), vceqq_u8(c2, v2));
        u64 mask64 = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(both), 4)), 0);
        while (mask64 != 0) {
            const usize bit = as<usize>(countr_zero(mask64)) & ~usize{3u};
            const usize pos = i + (bit >> 2);
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            if (verify_budget > 128u + pos * 2u) [[unlikely]] {
                const usize tw = two_way_find_fwd(hay + pos + 1, hay_len - (pos + 1), needle, needle_len);
                return (tw == kInvalidIndex) ? kInvalidIndex : (pos + 1 + tw);
            }
            mask64 &= ~(u64{0xFu} << bit);
        }
        i += 16;
    }

    for (; i <= limit; ++i) {
        if (hay[i + off1] == needle[off1] && hay[i + off2] == needle[off2] &&
            mem_eq(hay + i, needle, needle_len)) {
            return i;
        }
    }
    return kInvalidIndex;
}

usize mem_rfind_neon(const u8* hay, usize hay_len,
                     const u8* needle, usize needle_len,
                     usize off1, usize off2) noexcept {
    const uint8x16_t v1 = vdupq_n_u8(needle[off1]);
    const uint8x16_t v2 = vdupq_n_u8(needle[off2]);
    usize rem = (hay_len - needle_len) + 1;
    usize verify_budget = 0;

    while (rem >= 16) {
        rem -= 16;
        const uint8x16_t c1 = vld1q_u8(hay + rem + off1);
        const uint8x16_t c2 = vld1q_u8(hay + rem + off2);
        const uint8x16_t both = vandq_u8(vceqq_u8(c1, v1), vceqq_u8(c2, v2));
        u64 mask64 = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(both), 4)), 0);
        while (mask64 != 0) {
            const usize bit = (63u - as<usize>(countl_zero(mask64))) & ~usize{3u};
            const usize pos = rem + (bit >> 2);
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            const usize scanned = (hay_len - needle_len) - pos;
            if (verify_budget > 128u + scanned * 2u) [[unlikely]] {
                if (pos == 0) return kInvalidIndex;
                return two_way_find_rev(hay, pos + needle_len - 1, needle, needle_len);
            }
            mask64 &= ~(u64{0xFu} << bit);
        }
    }

    while (rem > 0) {
        --rem;
        if (hay[rem + off1] == needle[off1] && hay[rem + off2] == needle[off2] &&
            mem_eq(hay + rem, needle, needle_len)) {
            return rem;
        }
    }
    return kInvalidIndex;
}

#else

[[nodiscard]] inline u64 mem_search_read_le64(const u8* p) noexcept {
    u64 v = 0;
    mem_copy(&v, p, sizeof(v));
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    v = byteswap(v);
#endif
    return v;
}

[[nodiscard]] inline u64 swar_zero_bytes_mask(u64 x) noexcept {
    return (x - 0x0101010101010101ULL) & ~x & 0x8080808080808080ULL;
}

const void* mem_rchr_swar(const u8* base, u8 byte, usize len) noexcept {
    const u64 splat = as<u64>(byte) * 0x0101010101010101ULL;
    usize rem = len;
    while (rem >= 8) {
        rem -= 8;
        const u64 m = swar_zero_bytes_mask(mem_search_read_le64(base + rem) ^ splat);
        if (m != 0) {
            const usize lane = 7u - as<usize>(countl_zero(m) >> 3);
            return base + rem + lane;
        }
    }
    while (rem > 0) {
        --rem;
        if (base[rem] == byte) return base + rem;
    }
    return nullptr;
}

usize mem_find_swar(const u8* hay, usize hay_len,
                    const u8* needle, usize needle_len,
                    usize off1, usize off2) noexcept {
    const u64 s1 = as<u64>(needle[off1]) * 0x0101010101010101ULL;
    const u64 s2 = as<u64>(needle[off2]) * 0x0101010101010101ULL;
    const usize limit = hay_len - needle_len;
    usize i = 0;
    usize verify_budget = 0;

    while (i + 8 <= limit + 1) {
        const u64 x1 = mem_search_read_le64(hay + i + off1) ^ s1;
        const u64 x2 = mem_search_read_le64(hay + i + off2) ^ s2;
        u64 m = swar_zero_bytes_mask(x1) & swar_zero_bytes_mask(x2);
        while (m != 0) {
            const usize lane = as<usize>(countr_zero(m) >> 3);
            const usize pos = i + lane;
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            if (verify_budget > 128u + pos * 2u) [[unlikely]] {
                const usize tw = two_way_find_fwd(hay + pos + 1, hay_len - (pos + 1), needle, needle_len);
                return (tw == kInvalidIndex) ? kInvalidIndex : (pos + 1 + tw);
            }
            m &= (m - 1u);
        }
        i += 8;
    }

    for (; i <= limit; ++i) {
        if (hay[i + off1] == needle[off1] && hay[i + off2] == needle[off2] &&
            mem_eq(hay + i, needle, needle_len)) {
            return i;
        }
    }
    return kInvalidIndex;
}

usize mem_rfind_swar(const u8* hay, usize hay_len,
                     const u8* needle, usize needle_len,
                     usize off1, usize off2) noexcept {
    const u64 s1 = as<u64>(needle[off1]) * 0x0101010101010101ULL;
    const u64 s2 = as<u64>(needle[off2]) * 0x0101010101010101ULL;
    usize rem = (hay_len - needle_len) + 1;
    usize verify_budget = 0;

    while (rem >= 8) {
        rem -= 8;
        const u64 x1 = mem_search_read_le64(hay + rem + off1) ^ s1;
        const u64 x2 = mem_search_read_le64(hay + rem + off2) ^ s2;
        u64 m = swar_zero_bytes_mask(x1) & swar_zero_bytes_mask(x2);
        while (m != 0) {
            const usize lane = 7u - as<usize>(countl_zero(m) >> 3);
            const usize pos = rem + lane;
            if (mem_eq(hay + pos, needle, needle_len)) {
                return pos;
            }
            verify_budget += needle_len;
            const usize scanned = (hay_len - needle_len) - pos;
            if (verify_budget > 128u + scanned * 2u) [[unlikely]] {
                if (pos == 0) return kInvalidIndex;
                return two_way_find_rev(hay, pos + needle_len - 1, needle, needle_len);
            }
            m ^= (u64{0x80u} << (lane * 8u));
        }
    }

    while (rem > 0) {
        --rem;
        if (hay[rem + off1] == needle[off1] && hay[rem + off2] == needle[off2] &&
            mem_eq(hay + rem, needle, needle_len)) {
            return rem;
        }
    }
    return kInvalidIndex;
}

#endif

} // namespace

const void* mem_rchr(const void* hay, u8 byte, usize bytes) noexcept {
    if (bytes == 0 || !hay) return nullptr;
    const u8* base = static_cast<const u8*>(hay);
#if defined(__x86_64__) || defined(_M_X64)
    if (bytes >= 32 && sys_cpu_features().avx2) [[likely]] {
        return mem_rchr_avx2(base, byte, bytes);
    }
    return mem_rchr_sse2(base, byte, bytes);
#elif defined(__aarch64__) || defined(_M_ARM64)
    return mem_rchr_neon(base, byte, bytes);
#else
    return mem_rchr_swar(base, byte, bytes);
#endif
}

usize mem_find(const void* hay, usize hay_len, const void* needle, usize needle_len) noexcept {
    if (needle_len == 0) return 0;
    if (hay_len < needle_len || !hay || !needle) return kInvalidIndex;

    const u8* h = static_cast<const u8*>(hay);
    const u8* n = static_cast<const u8*>(needle);

    if (needle_len == 1) {
        const void* p = mem_chr(h, n[0], hay_len);
        return p ? as<usize>(static_cast<const u8*>(p) - h) : kInvalidIndex;
    }
    if (hay_len == needle_len) {
        return mem_eq(h, n, needle_len) ? 0 : kInvalidIndex;
    }

    usize off1 = 0;
    usize off2 = needle_len - 1;
    pick_rare_pair(n, needle_len, off1, off2);

#if defined(__x86_64__) || defined(_M_X64)
    if ((hay_len - needle_len + 1) >= 32 && sys_cpu_features().avx2) [[likely]] {
        return mem_find_avx2(h, hay_len, n, needle_len, off1, off2);
    }
    return mem_find_sse2(h, hay_len, n, needle_len, off1, off2);
#elif defined(__aarch64__) || defined(_M_ARM64)
    return mem_find_neon(h, hay_len, n, needle_len, off1, off2);
#else
    return mem_find_swar(h, hay_len, n, needle_len, off1, off2);
#endif
}

usize mem_rfind(const void* hay, usize hay_len, const void* needle, usize needle_len) noexcept {
    if (needle_len == 0) return hay_len;
    if (hay_len < needle_len || !hay || !needle) return kInvalidIndex;

    const u8* h = static_cast<const u8*>(hay);
    const u8* n = static_cast<const u8*>(needle);

    if (needle_len == 1) {
        const void* p = mem_rchr(h, n[0], hay_len);
        return p ? as<usize>(static_cast<const u8*>(p) - h) : kInvalidIndex;
    }
    if (hay_len == needle_len) {
        return mem_eq(h, n, needle_len) ? 0 : kInvalidIndex;
    }

    usize off1 = 0;
    usize off2 = needle_len - 1;
    pick_rare_pair(n, needle_len, off1, off2);

#if defined(__x86_64__) || defined(_M_X64)
    if ((hay_len - needle_len + 1) >= 32 && sys_cpu_features().avx2) [[likely]] {
        return mem_rfind_avx2(h, hay_len, n, needle_len, off1, off2);
    }
    return mem_rfind_sse2(h, hay_len, n, needle_len, off1, off2);
#elif defined(__aarch64__) || defined(_M_ARM64)
    return mem_rfind_neon(h, hay_len, n, needle_len, off1, off2);
#else
    return mem_rfind_swar(h, hay_len, n, needle_len, off1, off2);
#endif
}

} // namespace keel
