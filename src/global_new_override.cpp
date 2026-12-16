#include "keel/memory.h"
#include "keel/memory_diag.h"
#include "keel/thread.h"

#include <new>

namespace keel::detail {
[[nodiscard]] bool precheck_global_delete_quarantined(void* user_ptr) noexcept;
void handle_corrupt_global_delete(
    void* user_ptr,
    void* est_raw_ptr,
    bool looks_poisoned_double_free,
    usize est_raw_size,
    usize eff_align
) noexcept;

// Reuses the internal violation dispatcher from memory_diag.cpp when bogus/double C++ `delete` is caught.
namespace memdiag_bridge {

inline constexpr u64 kGlobalNewLiveMagic = 0x4B45454C474E4557ULL; // "KEELGNEW"
inline constexpr u64 kDebugFreedPoison64 = 0xDDDDDDDDDDDDDDDDULL;

struct alignas(8) GlobalNewHeader {
    u64 magic = 0;
    Allocator* origin = nullptr;
    usize raw_total = 0;
    usize head_pad = 0;
    usize req_size = 0;
    usize eff_align = 0;
};

[[nodiscard]] inline u64 make_header_magic(const void* user_ptr) noexcept {
    return kGlobalNewLiveMagic ^
           (static_cast<u64>(reinterpret_cast<usize>(user_ptr)) * 0x9E3779B97F4A7C15ULL);
}

[[nodiscard]] inline bool is_pow2(usize x) noexcept {
    return x != 0u && (x & (x - 1u)) == 0u;
}

[[nodiscard]] inline void* allocate_impl(usize size, usize align, bool throwing) {
    if (!is_pow2(align)) [[unlikely]] {
        if (throwing) {
#if defined(__cpp_exceptions) && (!defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0)
            throw std::bad_alloc();
#else
            handle_oom(size, kDefaultAlign);
#endif
        }
        return nullptr;
    }

    const usize req_size = (size == 0u) ? 1u : size;
    const usize eff_align = max(align, max(kDefaultAlign, alignof(GlobalNewHeader)));
    const usize mask = eff_align - 1u;
    if (sizeof(GlobalNewHeader) > Limits<usize>::kMax - mask) [[unlikely]] {
        if (throwing) {
#if defined(__cpp_exceptions) && (!defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0)
            throw std::bad_alloc();
#else
            handle_oom(req_size, eff_align);
#endif
        }
        return nullptr;
    }
    const usize head_pad = (sizeof(GlobalNewHeader) + mask) & ~mask;
    if (req_size > Limits<usize>::kMax - head_pad) [[unlikely]] {
        if (throwing) {
#if defined(__cpp_exceptions) && (!defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0)
            throw std::bad_alloc();
#else
            handle_oom(Limits<usize>::kMax, eff_align);
#endif
        }
        return nullptr;
    }
    const usize raw_total = head_pad + req_size;

    Allocator* origin = default_allocator();
    void* raw_ptr = origin->try_alloc_bytes(raw_total, eff_align);
    if (!raw_ptr) [[unlikely]] {
        if (throwing) {
#if defined(__cpp_exceptions) && (!defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0)
            throw std::bad_alloc();
#else
            handle_oom(raw_total, eff_align);
#endif
        }
        return nullptr;
    }

    u8* user_ptr = static_cast<u8*>(raw_ptr) + head_pad;
    GlobalNewHeader hdr{};
    hdr.magic = make_header_magic(user_ptr);
    hdr.origin = origin;
    hdr.raw_total = raw_total;
    hdr.head_pad = head_pad;
    hdr.req_size = size;
    hdr.eff_align = eff_align;
    mem_copy(user_ptr - sizeof(GlobalNewHeader), &hdr, sizeof(hdr));
    return user_ptr;
}

inline void deallocate_impl(
    void* ptr,
    bool has_size,
    usize given_size,
    bool has_align,
    usize given_align
) noexcept {
    if (!ptr) return;
    if (precheck_global_delete_quarantined(ptr)) {
        return;
    }

    const usize raw_uaddr = reinterpret_cast<usize>(ptr);
    if (raw_uaddr <= sizeof(GlobalNewHeader) || (raw_uaddr & (alignof(GlobalNewHeader) - 1u)) != 0u) [[unlikely]] {
        handle_corrupt_global_delete(ptr, ptr, false, has_size ? given_size : 1u, kDefaultAlign);
        return;
    }

    auto* user_bytes = static_cast<u8*>(ptr);
    GlobalNewHeader hdr{};
    mem_copy(&hdr, user_bytes - sizeof(GlobalNewHeader), sizeof(hdr));

    const u64 expected = make_header_magic(ptr);
    if (hdr.magic != expected || !hdr.origin || hdr.head_pad < sizeof(GlobalNewHeader)) [[unlikely]] {
        const usize req_al = (has_align && is_pow2(given_align)) ? given_align : kDefaultAlign;
        const usize eff_al = max(req_al, max(kDefaultAlign, alignof(GlobalNewHeader)));
        const usize est_head = (sizeof(GlobalNewHeader) + (eff_al - 1u)) & ~(eff_al - 1u);
        const bool looks_poisoned = (hdr.magic == kDebugFreedPoison64);
        void* probe_ptr = (looks_poisoned && raw_uaddr > est_head)
                              ? static_cast<void*>(user_bytes - est_head)
                              : ptr;
        handle_corrupt_global_delete(
            ptr,
            probe_ptr,
            looks_poisoned,
            has_size ? (est_head + given_size) : 1u,
            eff_al);
        return;
    }

    void* raw_ptr = user_bytes - hdr.head_pad;
    usize free_total = hdr.raw_total;
    usize free_align = hdr.eff_align;

    // Forward any C++14 sized-delete or C++17 aligned-delete mismatch into the origin allocator so
    // `DebugAllocator` / `GuardPageAllocator` deterministically catches `SizeMismatch` / `AlignMismatch`!
    if (has_size && given_size != hdr.req_size) {
        free_total = hdr.head_pad + given_size;
        if (free_total == hdr.raw_total) {
            ++free_total;
        }
    }
    if (has_align) {
        const usize expected_eff = max(given_align, max(kDefaultAlign, alignof(GlobalNewHeader)));
        if (expected_eff != hdr.eff_align) {
            free_align = is_pow2(given_align) ? given_align : (hdr.eff_align * 2u);
        }
    }

    Allocator* origin = hdr.origin;
    // Poison header magic before freeing so double-delete on raw system_allocator cannot re-free raw_ptr.
    const u64 dead_magic = kDebugFreedPoison64;
    mem_copy(user_bytes - sizeof(GlobalNewHeader), &dead_magic, sizeof(dead_magic));
    origin->free_bytes(raw_ptr, free_total, free_align);
}

} // namespace memdiag_bridge
} // namespace keel::detail

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 28251)
#endif

void* operator new(std::size_t size) {
    return keel::detail::memdiag_bridge::allocate_impl(size, keel::kDefaultAlign, true);
}

void* operator new[](std::size_t size) {
    return keel::detail::memdiag_bridge::allocate_impl(size, keel::kDefaultAlign, true);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return keel::detail::memdiag_bridge::allocate_impl(size, keel::kDefaultAlign, false);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    return keel::detail::memdiag_bridge::allocate_impl(size, keel::kDefaultAlign, false);
}

void operator delete(void* ptr) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, false, 0u);
}

void operator delete[](void* ptr) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, false, 0u);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, false, 0u);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, false, 0u);
}

void operator delete(void* ptr, std::size_t size) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, true, size, false, 0u);
}

void operator delete[](void* ptr, std::size_t size) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, true, size, false, 0u);
}

#if defined(__cpp_aligned_new)

void* operator new(std::size_t size, std::align_val_t al) {
    return keel::detail::memdiag_bridge::allocate_impl(size, static_cast<keel::usize>(al), true);
}

void* operator new[](std::size_t size, std::align_val_t al) {
    return keel::detail::memdiag_bridge::allocate_impl(size, static_cast<keel::usize>(al), true);
}

void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    return keel::detail::memdiag_bridge::allocate_impl(size, static_cast<keel::usize>(al), false);
}

void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    return keel::detail::memdiag_bridge::allocate_impl(size, static_cast<keel::usize>(al), false);
}

void operator delete(void* ptr, std::align_val_t al) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, true, static_cast<keel::usize>(al));
}

void operator delete[](void* ptr, std::align_val_t al) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, true, static_cast<keel::usize>(al));
}

void operator delete(void* ptr, std::size_t size, std::align_val_t al) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, true, size, true, static_cast<keel::usize>(al));
}

void operator delete[](void* ptr, std::size_t size, std::align_val_t al) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, true, size, true, static_cast<keel::usize>(al));
}

void operator delete(void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, true, static_cast<keel::usize>(al));
}

void operator delete[](void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept {
    keel::detail::memdiag_bridge::deallocate_impl(ptr, false, 0u, true, static_cast<keel::usize>(al));
}

#endif // __cpp_aligned_new

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
