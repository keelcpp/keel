#pragma once

#include "keel/core.h"

namespace keel {

inline constexpr usize kDefaultAlign = alignof(std::max_align_t);
inline constexpr usize kSimdAlign = 64;

using OomHandler = void (*)(usize size, usize align, void* user_data);

void set_oom_handler(OomHandler handler, void* user_data = nullptr) noexcept;
[[noreturn]] void handle_oom(usize size, usize align);

struct Allocator {
    void* (*alloc)(void* ctx, usize size, usize align) noexcept = nullptr;
    void* (*realloc)(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept = nullptr;
    void (*free)(void* ctx, void* ptr, usize size, usize align) noexcept = nullptr;
    void* ctx = nullptr;

    [[nodiscard]] void* try_alloc_bytes(usize size, usize align = kDefaultAlign) noexcept {
        KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
        if (size == 0) return nullptr;
        return alloc(ctx, size, align);
    }

    [[nodiscard]] void* try_realloc_bytes(void* ptr, usize old_size, usize new_size,
                                          usize align = kDefaultAlign) noexcept {
        KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
        if (new_size == 0) {
            if (ptr) this->free(ctx, ptr, old_size, align);
            return nullptr;
        }
        if (!ptr) {
            return alloc(ctx, new_size, align);
        }
        return this->realloc(ctx, ptr, old_size, new_size, align);
    }

    [[nodiscard]] void* alloc_bytes(usize size, usize align = kDefaultAlign) {
        KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
        if (size == 0) return nullptr;
        void* p = alloc(ctx, size, align);
        if (!p) [[unlikely]] {
            handle_oom(size, align);
        }
        return p;
    }

    [[nodiscard]] void* realloc_bytes(void* ptr, usize old_size, usize new_size, usize align = kDefaultAlign) {
        KEEL_ASSERT(align > 0 && (align & (align - 1)) == 0);
        if (new_size == 0) {
            if (ptr) this->free(ctx, ptr, old_size, align);
            return nullptr;
        }
        if (!ptr) {
            return alloc_bytes(new_size, align);
        }
        void* p = this->realloc(ctx, ptr, old_size, new_size, align);
        if (!p) [[unlikely]] {
            handle_oom(new_size, align);
        }
        return p;
    }

    void free_bytes(void* ptr, usize size, usize align = kDefaultAlign) noexcept {
        if (ptr) {
            this->free(ctx, ptr, size, align);
        }
    }

    template <typename T> [[nodiscard]] T* try_alloc_array(usize count, usize align = alignof(T)) noexcept {
        const usize actual_align = max(align, alignof(T));
        if (count == 0) return nullptr;
        if (count > Limits<usize>::kMax / sizeof(T)) [[unlikely]] {
            return nullptr;
        }
        return static_cast<T*>(try_alloc_bytes(count * sizeof(T), actual_align));
    }

    template <typename T> [[nodiscard]] T* alloc_array(usize count) {
        if (count == 0) return nullptr;
        if (count > Limits<usize>::kMax / sizeof(T)) [[unlikely]] {
            handle_oom(Limits<usize>::kMax, alignof(T));
        }
        return static_cast<T*>(alloc_bytes(count * sizeof(T), alignof(T)));
    }

    template <typename T> void free_array(T* ptr, usize count) noexcept {
        if (ptr) {
            free_bytes(ptr, count * sizeof(T), alignof(T));
        }
    }

    template <typename T> [[nodiscard]] T* try_alloc_aligned_array(usize count, usize align = kSimdAlign) noexcept {
        return try_alloc_array<T>(count, align);
    }

    template <typename T> [[nodiscard]] T* alloc_aligned_array(usize count, usize align = kSimdAlign) {
        const usize actual_align = max(align, alignof(T));
        if (count == 0) return nullptr;
        if (count > Limits<usize>::kMax / sizeof(T)) [[unlikely]] {
            handle_oom(Limits<usize>::kMax, actual_align);
        }
        return static_cast<T*>(alloc_bytes(count * sizeof(T), actual_align));
    }

    template <typename T> void free_aligned_array(T* ptr, usize count, usize align = kSimdAlign) noexcept {
        if (ptr) {
            free_bytes(ptr, count * sizeof(T), max(align, alignof(T)));
        }
    }

    template <typename T, typename... Args> [[nodiscard]] T* create(Args&&... args) {
        void* mem = alloc_bytes(sizeof(T), alignof(T));
        return ::new (mem) T(keel::forward<Args>(args)...);
    }

    template <typename T> void destroy(T* ptr) noexcept {
        if (ptr) {
            ptr->~T();
            free_bytes(ptr, sizeof(T), alignof(T));
        }
    }
};

// Raw unintercepted OS heap allocator (`_aligned_malloc` on Win32, `malloc`/`posix_memalign` on POSIX).
[[nodiscard]] Allocator* system_allocator() noexcept;

[[nodiscard]] Allocator* default_allocator() noexcept;
void set_default_allocator(Allocator* alloc) noexcept;

// Hints the OS heap allocator to release unused free memory pages back to the system.
void memory_trim() noexcept;

// Raw memory primitives without <cstring> in public headers.
// On GCC/Clang these inline directly to compiler builtins (zero call overhead for small copies)
// while guarding bytes == 0 against C/C++ UB on null pointers.
#if defined(__GNUC__) || defined(__clang__)
inline void mem_copy(void* dst, const void* src, usize bytes) noexcept {
    if (bytes > 0) {
        __builtin_memcpy(dst, src, bytes);
    }
}
inline void mem_move(void* dst, const void* src, usize bytes) noexcept {
    if (bytes > 0) {
        __builtin_memmove(dst, src, bytes);
    }
}
inline void mem_set(void* dst, u8 val, usize bytes) noexcept {
    if (bytes > 0) {
        __builtin_memset(dst, as<i32>(val), bytes);
    }
}
inline void mem_zero(void* dst, usize bytes) noexcept { mem_set(dst, 0, bytes); }
[[nodiscard]] inline i32 mem_cmp(const void* a, const void* b, usize bytes) noexcept {
    if (bytes == 0) return 0;
    return as<i32>(__builtin_memcmp(a, b, bytes));
}
[[nodiscard]] inline const void* mem_chr(const void* hay, u8 byte, usize bytes) noexcept {
    if (bytes == 0) return nullptr;
    return __builtin_memchr(hay, as<i32>(byte), bytes);
}
#else
void mem_copy(void* dst, const void* src, usize bytes) noexcept;
void mem_move(void* dst, const void* src, usize bytes) noexcept;
void mem_set(void* dst, u8 val, usize bytes) noexcept;
inline void mem_zero(void* dst, usize bytes) noexcept { mem_set(dst, 0, bytes); }
[[nodiscard]] i32 mem_cmp(const void* a, const void* b, usize bytes) noexcept;
[[nodiscard]] const void* mem_chr(const void* hay, u8 byte, usize bytes) noexcept;
#endif
[[nodiscard]] inline bool mem_eq(const void* a, const void* b, usize bytes) noexcept {
    return bytes == 0 || mem_cmp(a, b, bytes) == 0;
}

// SIMD/SWAR + Two-Way O(N + M) byte and substring search primitives (zero heap allocations).
[[nodiscard]] const void* mem_rchr(const void* hay, u8 byte, usize bytes) noexcept;
[[nodiscard]] usize mem_find(const void* hay, usize hay_len, const void* needle, usize needle_len) noexcept;
[[nodiscard]] usize mem_rfind(const void* hay, usize hay_len, const void* needle, usize needle_len) noexcept;

namespace detail {
template <typename T> [[nodiscard]] T clone_value(const T& item, Allocator* dst_alloc) {
    if constexpr (requires { item.clone(dst_alloc); }) {
        return item.clone(dst_alloc);
    } else if constexpr (requires { item.clone(); }) {
        return item.clone();
    } else {
        return T(item);
    }
}

template <typename T> [[nodiscard]] T clone_value_inline(const T& item) {
    if constexpr (requires { item.clone(); }) {
        return item.clone();
    } else {
        return T(item);
    }
}
} // namespace detail

} // namespace keel
