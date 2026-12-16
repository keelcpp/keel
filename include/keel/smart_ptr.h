#pragma once

#include "keel/hash.h"
#include "keel/memory.h"

#if defined(_MSC_VER) && !defined(__clang__)
extern "C" long _InterlockedIncrement(long volatile* addend); // keel-lint: ignore
extern "C" long _InterlockedDecrement(long volatile* addend); // keel-lint: ignore
#pragma intrinsic(_InterlockedIncrement)
#pragma intrinsic(_InterlockedDecrement)
#endif

namespace keel {

namespace detail {

#if defined(_MSC_VER) && !defined(__clang__)
using AtomicRefCount = volatile long; // keel-lint: ignore

inline u32 arc_inc(AtomicRefCount& refs) noexcept { return as<u32>(_InterlockedIncrement(&refs)); }
inline u32 arc_dec(AtomicRefCount& refs) noexcept { return as<u32>(_InterlockedDecrement(&refs)); }
inline u32 arc_load(const AtomicRefCount& refs) noexcept {
    // Volatile 32-bit aligned load on x86/x64/ARM64 MSVC is atomic.
    return as<u32>(refs);
}
#else
using AtomicRefCount = u32;

inline u32 arc_inc(AtomicRefCount& refs) noexcept { return __atomic_add_fetch(&refs, 1u, __ATOMIC_RELAXED); }
inline u32 arc_dec(AtomicRefCount& refs) noexcept { return __atomic_sub_fetch(&refs, 1u, __ATOMIC_ACQ_REL); }
inline u32 arc_load(const AtomicRefCount& refs) noexcept { return __atomic_load_n(&refs, __ATOMIC_RELAXED); }
#endif

struct ArcControlBlock {
    AtomicRefCount refs = 1;
    Allocator* alloc = nullptr;
    void (*destroy_and_free)(ArcControlBlock* cb) noexcept = nullptr;
};

template <typename U> struct ArcInlineNode final : ArcControlBlock {
    alignas(U) u8 storage[sizeof(U)];

    [[nodiscard]] U* ptr() noexcept { return reinterpret_cast<U*>(storage); }
};

template <typename U> struct ArcExternalNode final : ArcControlBlock {
    U* raw_ptr = nullptr;
    Allocator* obj_alloc = nullptr;
    void (*obj_destroy)(void* raw, Allocator* alloc) noexcept = nullptr;
};

struct RawSmartPtrGuard {
    Allocator* alloc = nullptr;
    void* ptr = nullptr;
    usize size = 0;
    usize align = 0;

    ~RawSmartPtrGuard() noexcept {
        if (ptr) {
            alloc->free_bytes(ptr, size, align);
        }
    }

    void disarm() noexcept { ptr = nullptr; }
};

struct InlinePtrOps {
    void (*move_and_destroy)(void* dst, void* src) noexcept;
    void (*destroy)(void* storage) noexcept;
    usize size;
    usize align;
};

template <typename CleanU> [[nodiscard]] const InlinePtrOps& inline_ptr_ops_for() noexcept {
    static constexpr InlinePtrOps kTable = {
        +[](void* dst, void* src) noexcept {
            auto* s = static_cast<CleanU*>(src);
            ::new (dst) CleanU(keel::move(*s));
            s->~CleanU();
        },
        +[](void* storage) noexcept { static_cast<CleanU*>(storage)->~CleanU(); },
        sizeof(CleanU),
        alignof(CleanU),
    };
    return kTable;
}

struct SmallPtrHeapPayload {
    void* raw = nullptr;
    Allocator* heap_alloc = nullptr;
    void (*destroy)(void* raw, Allocator* alloc) noexcept = nullptr;
    const InlinePtrOps* spilled_ops = nullptr;
};

[[nodiscard]] inline isize subobject_byte_offset(const volatile void* subobj, const void* storage_base) noexcept {
    const auto* sub_bytes = static_cast<const u8*>(const_cast<const void*>(subobj));
    const auto* base_bytes = static_cast<const u8*>(storage_base);
    return sub_bytes - base_bytes;
}

template <typename T>
[[nodiscard]] inline T* subobject_at_offset(void* storage_base, isize byte_off) noexcept {
    auto* raw = static_cast<u8*>(storage_base) + byte_off;
    return keel::launder(reinterpret_cast<keel::RemoveCv<T>*>(raw));
}

} // namespace detail

template <typename T, usize N = 48, usize Align = kDefaultAlign> class FixedPtr;
template <typename T, usize N = 48, usize Align = kDefaultAlign> class SmallPtr;

// Allocator-aware exclusive smart pointer supporting incomplete types and polymorphic base upcasting.
template <typename T> class KEEL_LIFETIME_OWNER UniquePtr {
public:
    constexpr UniquePtr() noexcept = default;
    constexpr UniquePtr(decltype(nullptr)) noexcept {}

    template <typename U>
        requires IsConvertible<U*, T*>
    explicit UniquePtr(U* ptr, Allocator* alloc = nullptr) noexcept
        : m_ptr(ptr),
          m_raw(const_cast<RemoveCv<U>*>(ptr)),
          m_alloc(ptr ? (alloc ? alloc : default_allocator()) : nullptr),
          m_destroy(ptr ? +[](void* raw, Allocator* a) noexcept {
              using CleanU = RemoveCv<U>;
              auto* typed = static_cast<CleanU*>(raw);
              typed->~CleanU();
              a->free_bytes(typed, sizeof(CleanU), alignof(CleanU));
          } : nullptr) {}

    [[nodiscard]] static UniquePtr from_raw(T* ptr, void (*custom_destroy)(void* raw, Allocator* alloc) noexcept,
                                            Allocator* alloc = nullptr) noexcept {
        UniquePtr out;
        if (ptr) {
            out.m_ptr = ptr;
            out.m_raw = const_cast<RemoveCv<T>*>(ptr);
            out.m_alloc = alloc;
            out.m_destroy = custom_destroy;
        }
        return out;
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static UniquePtr make_in(Allocator* alloc, Args&&... args) {
        using CleanU = RemoveCv<U>;
        Allocator* a = alloc ? alloc : default_allocator();
        void* mem = a->alloc_bytes(sizeof(CleanU), alignof(CleanU));
        detail::RawSmartPtrGuard guard{a, mem, sizeof(CleanU), alignof(CleanU)};
        CleanU* obj = ::new (mem) CleanU(keel::forward<Args>(args)...);
        guard.disarm();
        U* qualified = obj;
        return UniquePtr(qualified, a);
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static UniquePtr make(Args&&... args) {
        return make_in<U>(default_allocator(), keel::forward<Args>(args)...);
    }

    ~UniquePtr() noexcept { reset(); }

    UniquePtr(const UniquePtr&) = delete;
    UniquePtr& operator=(const UniquePtr&) = delete;

    UniquePtr(UniquePtr&& other) noexcept
        : m_ptr(other.m_ptr), m_raw(other.m_raw), m_alloc(other.m_alloc), m_destroy(other.m_destroy) {
        other.m_ptr = nullptr;
        other.m_raw = nullptr;
        other.m_alloc = nullptr;
        other.m_destroy = nullptr;
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    UniquePtr(UniquePtr<U>&& other) noexcept
        : m_ptr(other.m_ptr), m_raw(other.m_raw), m_alloc(other.m_alloc), m_destroy(other.m_destroy) {
        other.m_ptr = nullptr;
        other.m_raw = nullptr;
        other.m_alloc = nullptr;
        other.m_destroy = nullptr;
    }

    UniquePtr& operator=(UniquePtr&& other) noexcept {
        if (this != &other) {
            T* next_ptr = other.m_ptr;
            void* next_raw = other.m_raw;
            Allocator* next_alloc = other.m_alloc;
            auto next_destroy = other.m_destroy;
            other.m_ptr = nullptr;
            other.m_raw = nullptr;
            other.m_alloc = nullptr;
            other.m_destroy = nullptr;
            reset();
            m_ptr = next_ptr;
            m_raw = next_raw;
            m_alloc = next_alloc;
            m_destroy = next_destroy;
        }
        return *this;
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    UniquePtr& operator=(UniquePtr<U>&& other) noexcept {
        T* next_ptr = other.m_ptr;
        void* next_raw = other.m_raw;
        Allocator* next_alloc = other.m_alloc;
        auto next_destroy = other.m_destroy;
        other.m_ptr = nullptr;
        other.m_raw = nullptr;
        other.m_alloc = nullptr;
        other.m_destroy = nullptr;
        reset();
        m_ptr = next_ptr;
        m_raw = next_raw;
        m_alloc = next_alloc;
        m_destroy = next_destroy;
        return *this;
    }

    UniquePtr& operator=(decltype(nullptr)) noexcept {
        reset();
        return *this;
    }

    void reset() noexcept {
        if (m_destroy && m_raw) {
            void* raw = m_raw;
            Allocator* alloc = m_alloc;
            auto destroy_fn = m_destroy;
            m_ptr = nullptr;
            m_raw = nullptr;
            m_alloc = nullptr;
            m_destroy = nullptr;
            destroy_fn(raw, alloc);
        } else {
            m_ptr = nullptr;
            m_raw = nullptr;
            m_alloc = nullptr;
            m_destroy = nullptr;
        }
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    void reset(U* ptr, Allocator* alloc = nullptr) noexcept {
        *this = UniquePtr<T>(ptr, alloc);
    }

    [[nodiscard]] T* release() noexcept {
        T* p = m_ptr;
        m_ptr = nullptr;
        m_raw = nullptr;
        m_alloc = nullptr;
        m_destroy = nullptr;
        return p;
    }

    [[nodiscard]] T* get() const noexcept { return m_ptr; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_ptr != nullptr; }

    [[nodiscard]] T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    template <typename U>
        requires requires(const T* a, const U* b) {
            { a == b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator==(const UniquePtr<U>& other) const noexcept {
        return m_ptr == other.get();
    }

    template <typename U>
        requires requires(const T* a, const U* b) {
            { a != b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator!=(const UniquePtr<U>& other) const noexcept {
        return m_ptr != other.get();
    }

    [[nodiscard]] friend bool operator==(const UniquePtr& a, decltype(nullptr)) noexcept { return a.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(const UniquePtr& a, decltype(nullptr)) noexcept { return a.m_ptr != nullptr; }
    [[nodiscard]] friend bool operator==(decltype(nullptr), const UniquePtr& b) noexcept { return b.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(decltype(nullptr), const UniquePtr& b) noexcept { return b.m_ptr != nullptr; }

private:
    template <typename> friend class UniquePtr;
    template <typename> friend class Arc;
    template <typename, usize, usize> friend class SmallPtr;

    T* m_ptr = nullptr;
    void* m_raw = nullptr;
    Allocator* m_alloc = nullptr;
    void (*m_destroy)(void* raw, Allocator* alloc) noexcept = nullptr;
};

template <typename T, typename... Args> [[nodiscard]] UniquePtr<T> make_unique_in(Allocator* alloc, Args&&... args) {
    return UniquePtr<T>::template make_in<T>(alloc, keel::forward<Args>(args)...);
}

template <typename T, typename... Args> [[nodiscard]] UniquePtr<T> make_unique(Args&&... args) {
    return UniquePtr<T>::template make<T>(keel::forward<Args>(args)...);
}

// Thread-safe atomic reference-counted smart pointer (single-allocation via make_arc<T>).
template <typename T> class KEEL_LIFETIME_OWNER Arc {
public:
    constexpr Arc() noexcept = default;
    constexpr Arc(decltype(nullptr)) noexcept {}

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static Arc make_in(Allocator* alloc, Args&&... args) {
        using CleanU = RemoveCv<U>;
        using Node = detail::ArcInlineNode<CleanU>;
        Allocator* a = alloc ? alloc : default_allocator();
        void* mem = a->alloc_bytes(sizeof(Node), alignof(Node));
        detail::RawSmartPtrGuard guard{a, mem, sizeof(Node), alignof(Node)};
        auto* node = ::new (mem) Node{};
        node->refs = 1;
        node->alloc = a;
        node->destroy_and_free = +[](detail::ArcControlBlock* base) noexcept {
            auto* self = static_cast<Node*>(base);
            self->ptr()->~CleanU();
            Allocator* ca = self->alloc;
            self->~Node();
            ca->free_bytes(self, sizeof(Node), alignof(Node));
        };
        CleanU* obj = ::new (node->storage) CleanU(keel::forward<Args>(args)...);
        guard.disarm();
        U* qualified = obj;
        return Arc(qualified, node);
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static Arc make(Args&&... args) {
        return make_in<U>(default_allocator(), keel::forward<Args>(args)...);
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    explicit Arc(U* ptr, Allocator* alloc = nullptr) {
        if (!ptr) return;
        using CleanU = RemoveCv<U>;
        using Node = detail::ArcExternalNode<CleanU>;
        Allocator* a = alloc ? alloc : default_allocator();
        void* mem = a->alloc_bytes(sizeof(Node), alignof(Node));
        auto* node = ::new (mem) Node{};
        node->refs = 1;
        node->alloc = a;
        node->raw_ptr = const_cast<CleanU*>(ptr);
        node->obj_alloc = a;
        node->obj_destroy = +[](void* raw, Allocator* oa) noexcept {
            auto* typed = static_cast<CleanU*>(raw);
            typed->~CleanU();
            oa->free_bytes(typed, sizeof(CleanU), alignof(CleanU));
        };
        node->destroy_and_free = +[](detail::ArcControlBlock* base) noexcept {
            auto* ext = static_cast<Node*>(base);
            if (ext->obj_destroy && ext->raw_ptr) {
                ext->obj_destroy(ext->raw_ptr, ext->obj_alloc);
            }
            Allocator* ca = ext->alloc;
            ext->~Node();
            ca->free_bytes(ext, sizeof(Node), alignof(Node));
        };
        m_ptr = ptr;
        m_cb = node;
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    Arc(UniquePtr<U>&& unique) {
        if (!unique.m_ptr) return;
        using Node = detail::ArcExternalNode<void>;
        Allocator* a = unique.m_alloc ? unique.m_alloc : default_allocator();
        void* mem = a->alloc_bytes(sizeof(Node), alignof(Node));
        auto* node = ::new (mem) Node{};
        node->refs = 1;
        node->alloc = a;
        node->raw_ptr = unique.m_raw;
        node->obj_alloc = unique.m_alloc;
        node->obj_destroy = unique.m_destroy;
        node->destroy_and_free = +[](detail::ArcControlBlock* base) noexcept {
            auto* ext = static_cast<Node*>(base);
            if (ext->obj_destroy && ext->raw_ptr) {
                ext->obj_destroy(ext->raw_ptr, ext->obj_alloc);
            }
            Allocator* ca = ext->alloc;
            ext->~Node();
            ca->free_bytes(ext, sizeof(Node), alignof(Node));
        };
        m_ptr = unique.m_ptr;
        m_cb = node;
        unique.m_ptr = nullptr;
        unique.m_raw = nullptr;
        unique.m_alloc = nullptr;
        unique.m_destroy = nullptr;
    }

    ~Arc() noexcept { reset(); }

    Arc(const Arc& other) noexcept : m_ptr(other.m_ptr), m_cb(other.m_cb) {
        if (m_cb) {
            detail::arc_inc(m_cb->refs);
        }
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    Arc(const Arc<U>& other) noexcept : m_ptr(other.m_ptr), m_cb(other.m_cb) {
        if (m_cb) {
            detail::arc_inc(m_cb->refs);
        }
    }

    Arc(Arc&& other) noexcept : m_ptr(other.m_ptr), m_cb(other.m_cb) {
        other.m_ptr = nullptr;
        other.m_cb = nullptr;
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    Arc(Arc<U>&& other) noexcept : m_ptr(other.m_ptr), m_cb(other.m_cb) {
        other.m_ptr = nullptr;
        other.m_cb = nullptr;
    }

    Arc& operator=(const Arc& other) noexcept {
        if (this != &other) {
            T* next_ptr = other.m_ptr;
            detail::ArcControlBlock* next_cb = other.m_cb;
            if (next_cb) {
                detail::arc_inc(next_cb->refs);
            }
            reset();
            m_ptr = next_ptr;
            m_cb = next_cb;
        }
        return *this;
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    Arc& operator=(const Arc<U>& other) noexcept {
        T* next_ptr = other.m_ptr;
        detail::ArcControlBlock* next_cb = other.m_cb;
        if (next_cb) {
            detail::arc_inc(next_cb->refs);
        }
        reset();
        m_ptr = next_ptr;
        m_cb = next_cb;
        return *this;
    }

    Arc& operator=(Arc&& other) noexcept {
        if (this != &other) {
            T* next_ptr = other.m_ptr;
            detail::ArcControlBlock* next_cb = other.m_cb;
            other.m_ptr = nullptr;
            other.m_cb = nullptr;
            reset();
            m_ptr = next_ptr;
            m_cb = next_cb;
        }
        return *this;
    }

    template <typename U>
        requires(!IsSame<U, T>) && IsConvertible<U*, T*>
    Arc& operator=(Arc<U>&& other) noexcept {
        T* next_ptr = other.m_ptr;
        detail::ArcControlBlock* next_cb = other.m_cb;
        other.m_ptr = nullptr;
        other.m_cb = nullptr;
        reset();
        m_ptr = next_ptr;
        m_cb = next_cb;
        return *this;
    }

    Arc& operator=(decltype(nullptr)) noexcept {
        reset();
        return *this;
    }

    [[nodiscard]] Arc clone() const noexcept { return *this; }

    void reset() noexcept {
        if (m_cb) {
            detail::ArcControlBlock* cb = m_cb;
            m_ptr = nullptr;
            m_cb = nullptr;
            if (detail::arc_dec(cb->refs) == 0u) {
                cb->destroy_and_free(cb);
            }
        } else {
            m_ptr = nullptr;
        }
    }

    [[nodiscard]] T* get() const noexcept { return m_ptr; }
    [[nodiscard]] u32 use_count() const noexcept { return m_cb ? detail::arc_load(m_cb->refs) : 0u; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_ptr != nullptr; }

    [[nodiscard]] T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    template <typename U>
        requires requires(const T* a, const U* b) {
            { a == b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator==(const Arc<U>& other) const noexcept {
        return m_ptr == other.get();
    }

    template <typename U>
        requires requires(const T* a, const U* b) {
            { a != b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator!=(const Arc<U>& other) const noexcept {
        return m_ptr != other.get();
    }

    [[nodiscard]] friend bool operator==(const Arc& a, decltype(nullptr)) noexcept { return a.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(const Arc& a, decltype(nullptr)) noexcept { return a.m_ptr != nullptr; }
    [[nodiscard]] friend bool operator==(decltype(nullptr), const Arc& b) noexcept { return b.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(decltype(nullptr), const Arc& b) noexcept { return b.m_ptr != nullptr; }

private:
    template <typename> friend class Arc;

    constexpr Arc(T* ptr, detail::ArcControlBlock* cb) noexcept : m_ptr(ptr), m_cb(cb) {}

    T* m_ptr = nullptr;
    detail::ArcControlBlock* m_cb = nullptr;
};

template <typename T, typename... Args> [[nodiscard]] Arc<T> make_arc_in(Allocator* alloc, Args&&... args) {
    return Arc<T>::template make_in<T>(alloc, keel::forward<Args>(args)...);
}

template <typename T, typename... Args> [[nodiscard]] Arc<T> make_arc(Args&&... args) {
    return Arc<T>::template make<T>(keel::forward<Args>(args)...);
}

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4324) // structure was padded due to alignment specifier
#endif

// Polymorphic exclusive smart pointer with fixed inline storage N bytes and zero heap allocations.
// Supports multiple/virtual inheritance subobject offsets, non-virtual base destructors, and in-place RVO.
template <typename T, usize N, usize Align> class KEEL_LIFETIME_OWNER FixedPtr {
    static_assert(!IsSame<RemoveCv<T>, void> && !IsReference<T> && !IsArray<T>,
                  "FixedPtr<T> requires a complete or incomplete object type");
    static_assert(N > 0, "FixedPtr inline capacity N must be positive");
    static_assert(Align > 0 && (Align & (Align - 1)) == 0, "FixedPtr alignment Align must be a power of two");

public:
    constexpr FixedPtr() noexcept = default;
    constexpr FixedPtr(decltype(nullptr)) noexcept {}

    template <typename U, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    explicit FixedPtr(InPlaceTypeT<U>, Args&&... args) noexcept(
        __is_nothrow_constructible(RemoveCv<U>, Args...)) {
        init_emplace<U>(keel::forward<Args>(args)...);
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static FixedPtr make(Args&&... args) noexcept(
        __is_nothrow_constructible(RemoveCv<U>, Args...)) {
        return FixedPtr(kInPlaceType<U>, keel::forward<Args>(args)...);
    }

    constexpr ~FixedPtr() noexcept { reset(); }

    FixedPtr(const FixedPtr&) = delete;
    FixedPtr& operator=(const FixedPtr&) = delete;

    FixedPtr(FixedPtr&& other) noexcept { move_from(other); }

    template <typename U, usize M, usize A2>
        requires(!IsSame<FixedPtr<U, M, A2>, FixedPtr>) && IsConvertible<U*, T*> && (M <= N) && (A2 <= Align)
    FixedPtr(FixedPtr<U, M, A2>&& other) noexcept {
        move_from(other);
    }

    FixedPtr& operator=(FixedPtr&& other) noexcept {
        if (this != &other) {
            FixedPtr tmp(keel::move(other));
            reset();
            move_from(tmp);
        }
        return *this;
    }

    template <typename U, usize M, usize A2>
        requires(!IsSame<FixedPtr<U, M, A2>, FixedPtr>) && IsConvertible<U*, T*> && (M <= N) && (A2 <= Align)
    FixedPtr& operator=(FixedPtr<U, M, A2>&& other) noexcept {
        FixedPtr tmp(keel::move(other));
        reset();
        move_from(tmp);
        return *this;
    }

    FixedPtr& operator=(decltype(nullptr)) noexcept {
        reset();
        return *this;
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    U& emplace(Args&&... args) noexcept(__is_nothrow_constructible(RemoveCv<U>, Args...)) {
        FixedPtr tmp;
        U& tmp_u = tmp.init_emplace<U>(keel::forward<Args>(args)...);
        const isize u_off = detail::subobject_byte_offset(keel::addressof(tmp_u), tmp.m_storage.inline_buf);
        reset();
        move_from(tmp);
        return *detail::subobject_at_offset<U>(m_storage.inline_buf, u_off);
    }

    constexpr void reset() noexcept {
        if (m_ops) {
            const detail::InlinePtrOps* ops = m_ops;
            m_ptr = nullptr;
            m_ops = nullptr;
            ops->destroy(m_storage.inline_buf);
        } else {
            m_ptr = nullptr;
        }
    }

    [[nodiscard]] T* get() const noexcept { return m_ptr; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] static constexpr usize inline_capacity() noexcept { return N; }
    [[nodiscard]] static constexpr usize inline_alignment() noexcept { return Align; }

    [[nodiscard]] T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    template <typename U, usize M, usize A2>
        requires requires(const T* a, const U* b) {
            { a == b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator==(const FixedPtr<U, M, A2>& other) const noexcept {
        return m_ptr == other.get();
    }

    template <typename U, usize M, usize A2>
        requires requires(const T* a, const U* b) {
            { a != b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator!=(const FixedPtr<U, M, A2>& other) const noexcept {
        return m_ptr != other.get();
    }

    [[nodiscard]] friend bool operator==(const FixedPtr& a, decltype(nullptr)) noexcept { return a.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(const FixedPtr& a, decltype(nullptr)) noexcept { return a.m_ptr != nullptr; }
    [[nodiscard]] friend bool operator==(decltype(nullptr), const FixedPtr& b) noexcept { return b.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(decltype(nullptr), const FixedPtr& b) noexcept { return b.m_ptr != nullptr; }

private:
    template <typename, usize, usize> friend class FixedPtr;
    template <typename, usize, usize> friend class SmallPtr;

    union Storage {
        u8 dummy;
        alignas(Align) u8 inline_buf[N];

        constexpr Storage() noexcept : dummy(0) {}
    };

    template <typename U, typename... Args> U& init_emplace(Args&&... args) {
        using CleanU = RemoveCv<U>;
        static_assert(sizeof(CleanU) <= N, "Concrete type exceeds FixedPtr<T, N, Align> inline capacity N");
        static_assert(alignof(CleanU) <= Align, "Concrete type alignment exceeds FixedPtr<T, N, Align> Align");
        static_assert(IsNothrowMoveConstructible<CleanU>, "FixedPtr requires noexcept move-constructible concrete type");
        static_assert(IsNothrowDestructible<CleanU>, "FixedPtr requires noexcept destructible concrete type");

        CleanU* obj = ::new (m_storage.inline_buf) CleanU(keel::forward<Args>(args)...);
        U* qualified = obj;
        m_ptr = qualified;
        m_ops = &detail::inline_ptr_ops_for<CleanU>();
        return *qualified;
    }

    template <typename U, usize M, usize A2> void move_from(FixedPtr<U, M, A2>& other) noexcept {
        if (!other.m_ops) {
            return;
        }
        T* live_target = other.m_ptr;
        const isize byte_off = detail::subobject_byte_offset(live_target, other.m_storage.inline_buf);
        const detail::InlinePtrOps* ops = other.m_ops;
        ops->move_and_destroy(m_storage.inline_buf, other.m_storage.inline_buf);
        m_ptr = detail::subobject_at_offset<T>(m_storage.inline_buf, byte_off);
        m_ops = ops;
        other.m_ptr = nullptr;
        other.m_ops = nullptr;
    }

    Storage m_storage{};
    T* m_ptr = nullptr;
    const detail::InlinePtrOps* m_ops = nullptr;
};

template <typename U, typename... Args>
    requires(!IsReference<U> && !IsArray<U> && !IsSame<RemoveCv<U>, void> && IsConstructible<RemoveCv<U>, Args...>)
[[nodiscard]] auto make_fixed_ptr(Args&&... args) noexcept(__is_nothrow_constructible(RemoveCv<U>, Args...)) {
    using CleanU = RemoveCv<U>;
    constexpr usize kCap = sizeof(CleanU) > 0 ? sizeof(CleanU) : 1;
    constexpr usize kAlign = alignof(CleanU) > kDefaultAlign ? alignof(CleanU) : kDefaultAlign;
    return FixedPtr<U, kCap, kAlign>(kInPlaceType<U>, keel::forward<Args>(args)...);
}

// Small-buffer optimized polymorphic exclusive smart pointer: stores concrete types <= N bytes
// (with alignment <= Align and noexcept move) inline with zero heap allocations, and transparently
// spills larger, over-aligned, or immovable types to `Allocator*`. Also adopts `FixedPtr` and `UniquePtr`.
template <typename T, usize N, usize Align> class KEEL_LIFETIME_OWNER SmallPtr {
    static_assert(!IsSame<RemoveCv<T>, void> && !IsReference<T> && !IsArray<T>,
                  "SmallPtr<T> requires a complete or incomplete object type");
    static_assert(N > 0, "SmallPtr inline capacity N must be positive");
    static_assert(Align > 0 && (Align & (Align - 1)) == 0, "SmallPtr alignment Align must be a power of two");

public:
    SmallPtr() noexcept : m_alloc(default_allocator()) {}
    SmallPtr(decltype(nullptr), Allocator* alloc = nullptr) noexcept
        : m_alloc(alloc ? alloc : default_allocator()) {}
    explicit SmallPtr(Allocator* alloc) noexcept : m_alloc(alloc ? alloc : default_allocator()) {}

    template <typename U>
        requires IsConvertible<U*, T*>
    explicit SmallPtr(U* ptr, Allocator* alloc = nullptr) noexcept
        : m_alloc(alloc ? alloc : default_allocator()) {
        if (ptr) {
            using CleanU = RemoveCv<U>;
            static_assert(IsNothrowDestructible<CleanU>, "SmallPtr requires noexcept destructible concrete type");
            m_ptr = ptr;
            m_storage.heap = detail::SmallPtrHeapPayload{
                const_cast<CleanU*>(ptr),
                m_alloc,
                +[](void* raw, Allocator* a) noexcept {
                    auto* typed = static_cast<CleanU*>(raw);
                    typed->~CleanU();
                    a->free_bytes(typed, sizeof(CleanU), alignof(CleanU));
                },
                nullptr,
            };
            m_inline_ops = nullptr;
        }
    }

    template <typename U, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    explicit SmallPtr(InPlaceTypeT<U>, Args&&... args) : m_alloc(default_allocator()) {
        init_emplace<U>(keel::forward<Args>(args)...);
    }

    template <typename U, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    explicit SmallPtr(Allocator* alloc, InPlaceTypeT<U>, Args&&... args)
        : m_alloc(alloc ? alloc : default_allocator()) {
        init_emplace<U>(keel::forward<Args>(args)...);
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static SmallPtr make(Args&&... args) {
        return SmallPtr(kInPlaceType<U>, keel::forward<Args>(args)...);
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    [[nodiscard]] static SmallPtr make_in(Allocator* alloc, Args&&... args) {
        return SmallPtr(alloc, kInPlaceType<U>, keel::forward<Args>(args)...);
    }

    template <typename U, usize M, usize A2>
        requires IsConvertible<U*, T*>
    SmallPtr(FixedPtr<U, M, A2>&& fixed, Allocator* alloc = nullptr) noexcept((M <= N) && (A2 <= Align))
        : m_alloc(alloc ? alloc : default_allocator()) {
        move_from_fixed(fixed);
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    SmallPtr(UniquePtr<U>&& unique) noexcept
        : m_alloc(unique.m_alloc ? unique.m_alloc : default_allocator()) {
        adopt_unique(unique);
    }

    ~SmallPtr() noexcept { reset(); }

    SmallPtr(const SmallPtr&) = delete;
    SmallPtr& operator=(const SmallPtr&) = delete;

    SmallPtr(SmallPtr&& other) noexcept : m_alloc(other.m_alloc) { move_from_small(other); }

    template <typename U, usize M, usize A2>
        requires(!IsSame<SmallPtr<U, M, A2>, SmallPtr>) && IsConvertible<U*, T*>
    SmallPtr(SmallPtr<U, M, A2>&& other) noexcept((M <= N) && (A2 <= Align))
        : m_alloc(other.m_alloc) {
        move_from_small(other);
    }

    SmallPtr& operator=(SmallPtr&& other) noexcept {
        if (this != &other) {
            SmallPtr tmp(keel::move(other));
            reset();
            m_alloc = tmp.m_alloc;
            move_from_small(tmp);
        }
        return *this;
    }

    template <typename U, usize M, usize A2>
        requires(!IsSame<SmallPtr<U, M, A2>, SmallPtr>) && IsConvertible<U*, T*>
    SmallPtr& operator=(SmallPtr<U, M, A2>&& other) noexcept((M <= N) && (A2 <= Align)) {
        SmallPtr tmp(keel::move(other));
        reset();
        m_alloc = tmp.m_alloc;
        move_from_small(tmp);
        return *this;
    }

    template <typename U, usize M, usize A2>
        requires IsConvertible<U*, T*>
    SmallPtr& operator=(FixedPtr<U, M, A2>&& fixed) noexcept((M <= N) && (A2 <= Align)) {
        SmallPtr tmp(keel::move(fixed), m_alloc);
        reset();
        move_from_small(tmp);
        return *this;
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    SmallPtr& operator=(UniquePtr<U>&& unique) noexcept {
        Allocator* uq_alloc = unique.m_alloc;
        SmallPtr tmp(keel::move(unique));
        reset();
        if (uq_alloc) {
            m_alloc = uq_alloc;
        }
        move_from_small(tmp);
        return *this;
    }

    SmallPtr& operator=(decltype(nullptr)) noexcept {
        reset();
        return *this;
    }

    template <typename U = T, typename... Args>
        requires(!IsReference<U> && !IsArray<U> && IsConvertible<U*, T*> &&
                 IsConstructible<RemoveCv<U>, Args...>)
    U& emplace(Args&&... args) {
        SmallPtr tmp(m_alloc);
        U& tmp_u = tmp.init_emplace<U>(keel::forward<Args>(args)...);
        if (tmp.is_inline()) {
            const isize u_off = detail::subobject_byte_offset(keel::addressof(tmp_u), tmp.m_storage.inline_buf);
            reset();
            move_from_small(tmp);
            return *detail::subobject_at_offset<U>(m_storage.inline_buf, u_off);
        }
        U* heap_u = keel::addressof(tmp_u);
        reset();
        move_from_small(tmp);
        return *heap_u;
    }

    void reset() noexcept {
        if (!m_ptr) {
            return;
        }
        if (m_inline_ops) {
            const detail::InlinePtrOps* ops = m_inline_ops;
            m_ptr = nullptr;
            m_inline_ops = nullptr;
            ops->destroy(m_storage.inline_buf);
        } else {
            const detail::SmallPtrHeapPayload hp = m_storage.heap;
            m_ptr = nullptr;
            m_storage.heap = detail::SmallPtrHeapPayload{};
            if (hp.destroy && hp.raw) {
                hp.destroy(hp.raw, hp.heap_alloc);
            } else if (hp.spilled_ops && hp.raw) {
                hp.spilled_ops->destroy(hp.raw);
                hp.heap_alloc->free_bytes(hp.raw, hp.spilled_ops->size, hp.spilled_ops->align);
            }
        }
    }

    template <typename U>
        requires IsConvertible<U*, T*>
    void reset(U* ptr, Allocator* alloc = nullptr) noexcept {
        *this = SmallPtr(ptr, alloc ? alloc : m_alloc);
    }

    [[nodiscard]] T* get() const noexcept { return m_ptr; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] bool is_inline() const noexcept { return m_ptr == nullptr || m_inline_ops != nullptr; }
    [[nodiscard]] static constexpr usize inline_capacity() noexcept { return N; }
    [[nodiscard]] static constexpr usize inline_alignment() noexcept { return Align; }

    [[nodiscard]] T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    template <typename U, usize M, usize A2>
        requires requires(const T* a, const U* b) {
            { a == b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator==(const SmallPtr<U, M, A2>& other) const noexcept {
        return m_ptr == other.get();
    }

    template <typename U, usize M, usize A2>
        requires requires(const T* a, const U* b) {
            { a != b } -> SameAs<bool>;
        }
    [[nodiscard]] bool operator!=(const SmallPtr<U, M, A2>& other) const noexcept {
        return m_ptr != other.get();
    }

    [[nodiscard]] friend bool operator==(const SmallPtr& a, decltype(nullptr)) noexcept { return a.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(const SmallPtr& a, decltype(nullptr)) noexcept { return a.m_ptr != nullptr; }
    [[nodiscard]] friend bool operator==(decltype(nullptr), const SmallPtr& b) noexcept { return b.m_ptr == nullptr; }
    [[nodiscard]] friend bool operator!=(decltype(nullptr), const SmallPtr& b) noexcept { return b.m_ptr != nullptr; }

private:
    template <typename, usize, usize> friend class SmallPtr;

    union Storage {
        u8 dummy;
        alignas(Align) u8 inline_buf[N];
        detail::SmallPtrHeapPayload heap;

        constexpr Storage() noexcept : dummy(0) {}
    };

    template <typename U, typename... Args> U& init_emplace(Args&&... args) {
        using CleanU = RemoveCv<U>;
        static_assert(IsNothrowDestructible<CleanU>, "SmallPtr requires noexcept destructible concrete type");

        constexpr bool kFitsInline =
            (sizeof(CleanU) <= N) && (alignof(CleanU) <= Align) && IsNothrowMoveConstructible<CleanU>;

        if constexpr (kFitsInline) {
            CleanU* obj = ::new (m_storage.inline_buf) CleanU(keel::forward<Args>(args)...);
            U* qualified = obj;
            m_ptr = qualified;
            m_inline_ops = &detail::inline_ptr_ops_for<CleanU>();
            return *qualified;
        } else {
            void* mem = m_alloc->alloc_bytes(sizeof(CleanU), alignof(CleanU));
            detail::RawSmartPtrGuard guard{m_alloc, mem, sizeof(CleanU), alignof(CleanU)};
            CleanU* obj = ::new (mem) CleanU(keel::forward<Args>(args)...);
            guard.disarm();
            U* qualified = obj;
            m_ptr = qualified;
            m_storage.heap = detail::SmallPtrHeapPayload{
                obj,
                m_alloc,
                +[](void* raw, Allocator* a) noexcept {
                    auto* typed = static_cast<CleanU*>(raw);
                    typed->~CleanU();
                    a->free_bytes(typed, sizeof(CleanU), alignof(CleanU));
                },
                nullptr,
            };
            m_inline_ops = nullptr;
            return *qualified;
        }
    }

    template <typename U> void adopt_unique(UniquePtr<U>& unique) noexcept {
        if (!unique.m_ptr) {
            return;
        }
        m_ptr = unique.m_ptr;
        m_storage.heap = detail::SmallPtrHeapPayload{
            unique.m_raw,
            unique.m_alloc,
            unique.m_destroy,
            nullptr,
        };
        m_inline_ops = nullptr;
        unique.m_ptr = nullptr;
        unique.m_raw = nullptr;
        unique.m_alloc = nullptr;
        unique.m_destroy = nullptr;
    }

    void relocate_erased_inline(void* src_buf, const detail::InlinePtrOps* ops, isize byte_off) {
        if (ops->size <= N && ops->align <= Align) {
            ops->move_and_destroy(m_storage.inline_buf, src_buf);
            m_ptr = detail::subobject_at_offset<T>(m_storage.inline_buf, byte_off);
            m_inline_ops = ops;
        } else {
            void* mem = m_alloc->alloc_bytes(ops->size, ops->align);
            ops->move_and_destroy(mem, src_buf);
            m_ptr = detail::subobject_at_offset<T>(mem, byte_off);
            m_storage.heap = detail::SmallPtrHeapPayload{mem, m_alloc, nullptr, ops};
            m_inline_ops = nullptr;
        }
    }

    template <typename U, usize M, usize A2>
    void move_from_fixed(FixedPtr<U, M, A2>& fixed) noexcept((M <= N) && (A2 <= Align)) {
        if (!fixed.m_ops) {
            return;
        }
        T* live_target = fixed.m_ptr;
        const isize byte_off = detail::subobject_byte_offset(live_target, fixed.m_storage.inline_buf);
        const detail::InlinePtrOps* ops = fixed.m_ops;
        if constexpr ((M <= N) && (A2 <= Align)) {
            ops->move_and_destroy(m_storage.inline_buf, fixed.m_storage.inline_buf);
            m_ptr = detail::subobject_at_offset<T>(m_storage.inline_buf, byte_off);
            m_inline_ops = ops;
        } else {
            relocate_erased_inline(fixed.m_storage.inline_buf, ops, byte_off);
        }
        fixed.m_ptr = nullptr;
        fixed.m_ops = nullptr;
    }

    template <typename U, usize M, usize A2>
    void move_from_small(SmallPtr<U, M, A2>& other) noexcept((M <= N) && (A2 <= Align)) {
        if (!other.m_ptr) {
            return;
        }
        if (!other.m_inline_ops) {
            m_ptr = other.m_ptr;
            m_storage.heap = other.m_storage.heap;
            m_inline_ops = nullptr;
            other.m_ptr = nullptr;
            other.m_storage.heap = detail::SmallPtrHeapPayload{};
            return;
        }
        T* live_target = other.m_ptr;
        const isize byte_off = detail::subobject_byte_offset(live_target, other.m_storage.inline_buf);
        const detail::InlinePtrOps* ops = other.m_inline_ops;
        if constexpr ((M <= N) && (A2 <= Align)) {
            ops->move_and_destroy(m_storage.inline_buf, other.m_storage.inline_buf);
            m_ptr = detail::subobject_at_offset<T>(m_storage.inline_buf, byte_off);
            m_inline_ops = ops;
        } else {
            relocate_erased_inline(other.m_storage.inline_buf, ops, byte_off);
        }
        other.m_ptr = nullptr;
        other.m_inline_ops = nullptr;
    }

    Storage m_storage{};
    T* m_ptr = nullptr;
    Allocator* m_alloc = nullptr;
    const detail::InlinePtrOps* m_inline_ops = nullptr;
};

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

template <typename U, usize N = 48, usize Align = kDefaultAlign, typename... Args>
    requires(!IsReference<U> && !IsArray<U> && !IsSame<RemoveCv<U>, void> && IsConstructible<RemoveCv<U>, Args...>)
[[nodiscard]] SmallPtr<U, N, Align> make_small_ptr_in(Allocator* alloc, Args&&... args) {
    return SmallPtr<U, N, Align>(alloc, kInPlaceType<U>, keel::forward<Args>(args)...);
}

template <typename U, usize N = 48, usize Align = kDefaultAlign, typename... Args>
    requires(!IsReference<U> && !IsArray<U> && !IsSame<RemoveCv<U>, void> && IsConstructible<RemoveCv<U>, Args...>)
[[nodiscard]] SmallPtr<U, N, Align> make_small_ptr(Args&&... args) {
    return SmallPtr<U, N, Align>(kInPlaceType<U>, keel::forward<Args>(args)...);
}

template <typename T> struct Hash<UniquePtr<T>> {
    [[nodiscard]] u64 operator()(const UniquePtr<T>& p) const noexcept { return Hash<const T*>{}(p.get()); }
    [[nodiscard]] u64 operator()(const T* p) const noexcept { return Hash<const T*>{}(p); }
};

template <typename T> struct Equal<UniquePtr<T>> {
    [[nodiscard]] bool operator()(const UniquePtr<T>& a, const UniquePtr<T>& b) const noexcept {
        return a.get() == b.get();
    }
    [[nodiscard]] bool operator()(const UniquePtr<T>& a, const T* b) const noexcept { return a.get() == b; }
    [[nodiscard]] bool operator()(const T* a, const UniquePtr<T>& b) const noexcept { return a == b.get(); }
};

template <typename T> struct Hash<Arc<T>> {
    [[nodiscard]] u64 operator()(const Arc<T>& p) const noexcept { return Hash<const T*>{}(p.get()); }
    [[nodiscard]] u64 operator()(const T* p) const noexcept { return Hash<const T*>{}(p); }
};

template <typename T> struct Equal<Arc<T>> {
    [[nodiscard]] bool operator()(const Arc<T>& a, const Arc<T>& b) const noexcept { return a.get() == b.get(); }
    [[nodiscard]] bool operator()(const Arc<T>& a, const T* b) const noexcept { return a.get() == b; }
    [[nodiscard]] bool operator()(const T* a, const Arc<T>& b) const noexcept { return a == b.get(); }
};

template <typename H, typename T>
void keel_hash(H& h, const UniquePtr<T>& p) noexcept {
    h.add(p.get());
}

template <typename H, typename T>
void keel_hash(H& h, const Arc<T>& p) noexcept {
    h.add(p.get());
}

// Note: `FixedPtr` and `SmallPtr` intentionally do NOT specialize `Hash` / `keel_hash`.
// Unlike `UniquePtr` and `Arc`, moving an inline `FixedPtr` or inline `SmallPtr` relocates the
// owned object to a new inline buffer address, changing `get()` and violating hash-table key
// move-invariance. Use `UniquePtr<T>` or `Arc<T>` when pointer-identity hashing is needed.

} // namespace keel
