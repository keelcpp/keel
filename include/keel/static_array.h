#pragma once

#include "keel/ref.h"

namespace keel {

// Trivially copyable, constexpr aggregate fixed-size array (replacement for std::array<T, N>).
// Remains a pure C++20 aggregate (no base classes) so brace initialization `StaticArray<i32, 3>{1, 2, 3}` works.
template <typename T, usize N> struct KEEL_LIFETIME_OWNER StaticArray {
    using ValueType = T;
    using Iterator = T*;
    using ConstIterator = const T*;
    using value_type = T;
    using pointer = T*;
    using const_pointer = const T*;
    using reference = T&;
    using const_reference = const T&;
    using iterator = T*;
    using const_iterator = const T*;
    using reverse_iterator = ReverseIterator<T*>;
    using const_reverse_iterator = ReverseIterator<const T*>;
    using size_type = usize;
    using difference_type = isize;

    static constexpr usize npos = kInvalidIndex;

    T m_data[N];

    [[nodiscard]] constexpr T* data() noexcept KEEL_LIFETIMEBOUND { return m_data; }
    [[nodiscard]] constexpr const T* data() const noexcept KEEL_LIFETIMEBOUND { return m_data; }

    [[nodiscard]] static constexpr usize size() noexcept { return N; }
    [[nodiscard]] static constexpr bool empty() noexcept { return false; }

    [[nodiscard]] constexpr T* begin() noexcept { return m_data; }
    [[nodiscard]] constexpr const T* begin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const T* cbegin() const noexcept { return m_data; }

    [[nodiscard]] constexpr T* end() noexcept { return m_data + N; }
    [[nodiscard]] constexpr const T* end() const noexcept { return m_data + N; }
    [[nodiscard]] constexpr const T* cend() const noexcept { return m_data + N; }

    [[nodiscard]] constexpr reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }

    [[nodiscard]] constexpr reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    [[nodiscard]] constexpr T& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < N);
        return m_data[i];
    }

    [[nodiscard]] constexpr const T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < N);
        return m_data[i];
    }

    [[nodiscard]] constexpr T& front() noexcept { return m_data[0]; }
    [[nodiscard]] constexpr const T& front() const noexcept { return m_data[0]; }

    [[nodiscard]] constexpr T& back() noexcept { return m_data[N - 1]; }
    [[nodiscard]] constexpr const T& back() const noexcept { return m_data[N - 1]; }

    constexpr void fill(const T& val) noexcept {
        for (usize i = 0; i < N; ++i) {
            m_data[i] = val;
        }
    }

    [[nodiscard]] constexpr operator ArrayRef<T>() const noexcept KEEL_LIFETIMEBOUND { return ArrayRef<T>(m_data, N); }
    [[nodiscard]] constexpr operator MutArrayRef<T>() noexcept KEEL_LIFETIMEBOUND { return MutArrayRef<T>(m_data, N); }
    [[nodiscard]] constexpr ArrayRef<T> as_ref() const noexcept KEEL_LIFETIMEBOUND { return ArrayRef<T>(m_data, N); }
    [[nodiscard]] constexpr MutArrayRef<T> as_mut_ref() noexcept KEEL_LIFETIMEBOUND { return MutArrayRef<T>(m_data, N); }

    [[nodiscard]] constexpr ArrayRef<T> slice(usize offset, usize count = kInvalidIndex) const noexcept KEEL_LIFETIMEBOUND {
        return as_ref().slice(offset, count);
    }

    template <typename V>
    [[nodiscard]] constexpr usize find(const V& val, usize from = 0) const {
        return as_ref().find(val, from);
    }
    template <typename V>
    [[nodiscard]] constexpr usize rfind(const V& val, usize from = kInvalidIndex) const {
        return as_ref().rfind(val, from);
    }
    template <typename Pred>
    [[nodiscard]] constexpr usize find_if(Pred&& pred, usize from = 0) const {
        return as_ref().find_if(keel::forward<Pred>(pred), from);
    }
    template <typename Pred>
    [[nodiscard]] constexpr usize rfind_if(Pred&& pred, usize from = kInvalidIndex) const {
        return as_ref().rfind_if(keel::forward<Pred>(pred), from);
    }
    template <typename V>
    [[nodiscard]] constexpr T* find_ptr(const V& val, usize from = 0) KEEL_LIFETIMEBOUND {
        const usize idx = as_ref().find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }
    template <typename V>
    [[nodiscard]] constexpr const T* find_ptr(const V& val, usize from = 0) const KEEL_LIFETIMEBOUND {
        const usize idx = as_ref().find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }
    template <typename Pred>
    [[nodiscard]] constexpr T* find_if_ptr(Pred&& pred, usize from = 0) KEEL_LIFETIMEBOUND {
        const usize idx = as_ref().find_if(keel::forward<Pred>(pred), from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }
    template <typename Pred>
    [[nodiscard]] constexpr const T* find_if_ptr(Pred&& pred, usize from = 0) const KEEL_LIFETIMEBOUND {
        const usize idx = as_ref().find_if(keel::forward<Pred>(pred), from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }
    template <typename V>
    [[nodiscard]] constexpr bool contains(const V& val) const {
        return as_ref().contains(val);
    }
    [[nodiscard]] constexpr bool starts_with(ArrayRef<T> prefix) const { return as_ref().starts_with(prefix); }
    [[nodiscard]] constexpr bool ends_with(ArrayRef<T> suffix) const { return as_ref().ends_with(suffix); }
    [[nodiscard]] constexpr usize find_slice(ArrayRef<T> needle, usize from = 0) const {
        return as_ref().find_slice(needle, from);
    }
    [[nodiscard]] constexpr usize rfind_slice(ArrayRef<T> needle, usize from = kInvalidIndex) const {
        return as_ref().rfind_slice(needle, from);
    }

    [[nodiscard]] constexpr bool operator==(const StaticArray& other) const
        noexcept(noexcept(m_data[0] == other.m_data[0])) {
        return as_ref() == other.as_ref();
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const StaticArray& a) noexcept
        requires Hashable<T, H>
    {
        keel_hash(h, a.as_ref());
    }
};

template <typename T> struct KEEL_LIFETIME_OWNER StaticArray<T, 0> {
    using value_type = T;
    using pointer = T*;
    using const_pointer = const T*;
    using reference = T&;
    using const_reference = const T&;
    using iterator = T*;
    using const_iterator = const T*;
    using reverse_iterator = ReverseIterator<T*>;
    using const_reverse_iterator = ReverseIterator<const T*>;
    using size_type = usize;
    using difference_type = isize;

    static constexpr usize npos = kInvalidIndex;

    [[nodiscard]] constexpr T* data() noexcept { return nullptr; }
    [[nodiscard]] constexpr const T* data() const noexcept { return nullptr; }

    [[nodiscard]] static constexpr usize size() noexcept { return 0; }
    [[nodiscard]] static constexpr bool empty() noexcept { return true; }

    [[nodiscard]] constexpr T* begin() noexcept { return nullptr; }
    [[nodiscard]] constexpr const T* begin() const noexcept { return nullptr; }
    [[nodiscard]] constexpr const T* cbegin() const noexcept { return nullptr; }

    [[nodiscard]] constexpr T* end() noexcept { return nullptr; }
    [[nodiscard]] constexpr const T* end() const noexcept { return nullptr; }
    [[nodiscard]] constexpr const T* cend() const noexcept { return nullptr; }

    [[nodiscard]] constexpr reverse_iterator rbegin() noexcept { return reverse_iterator(nullptr); }
    [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(nullptr); }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(nullptr); }
    [[nodiscard]] constexpr reverse_iterator rend() noexcept { return reverse_iterator(nullptr); }
    [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept { return const_reverse_iterator(nullptr); }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept { return const_reverse_iterator(nullptr); }

    [[nodiscard]] constexpr T& operator[](usize) noexcept {
        KEEL_BOUNDS_ASSERT(false);
        return *static_cast<T*>(nullptr);
    }

    [[nodiscard]] constexpr const T& operator[](usize) const noexcept {
        KEEL_BOUNDS_ASSERT(false);
        return *static_cast<const T*>(nullptr);
    }

    constexpr void fill(const T&) noexcept {}

    [[nodiscard]] constexpr operator ArrayRef<T>() const noexcept { return ArrayRef<T>(); }
    [[nodiscard]] constexpr operator MutArrayRef<T>() noexcept { return MutArrayRef<T>(); }
    [[nodiscard]] constexpr ArrayRef<T> as_ref() const noexcept { return ArrayRef<T>(); }
    [[nodiscard]] constexpr MutArrayRef<T> as_mut_ref() noexcept { return MutArrayRef<T>(); }

    template <typename V> [[nodiscard]] constexpr usize find(const V&, usize = 0) const noexcept { return kInvalidIndex; }
    template <typename V> [[nodiscard]] constexpr usize rfind(const V&, usize = kInvalidIndex) const noexcept { return kInvalidIndex; }
    template <typename Pred> [[nodiscard]] constexpr usize find_if(Pred&&, usize = 0) const noexcept { return kInvalidIndex; }
    template <typename Pred> [[nodiscard]] constexpr usize rfind_if(Pred&&, usize = kInvalidIndex) const noexcept { return kInvalidIndex; }
    template <typename V> [[nodiscard]] constexpr T* find_ptr(const V&, usize = 0) noexcept { return nullptr; }
    template <typename V> [[nodiscard]] constexpr const T* find_ptr(const V&, usize = 0) const noexcept { return nullptr; }
    template <typename Pred> [[nodiscard]] constexpr T* find_if_ptr(Pred&&, usize = 0) noexcept { return nullptr; }
    template <typename Pred> [[nodiscard]] constexpr const T* find_if_ptr(Pred&&, usize = 0) const noexcept { return nullptr; }
    template <typename V> [[nodiscard]] constexpr bool contains(const V&) const noexcept { return false; }
    [[nodiscard]] constexpr bool starts_with(ArrayRef<T> prefix) const noexcept { return prefix.empty(); }
    [[nodiscard]] constexpr bool ends_with(ArrayRef<T> suffix) const noexcept { return suffix.empty(); }
    [[nodiscard]] constexpr usize find_slice(ArrayRef<T> needle, usize from = 0) const noexcept {
        return (from == 0 && needle.empty()) ? 0 : kInvalidIndex;
    }
    [[nodiscard]] constexpr usize rfind_slice(ArrayRef<T> needle, usize = kInvalidIndex) const noexcept {
        return needle.empty() ? 0 : kInvalidIndex;
    }

    [[nodiscard]] constexpr bool operator==(const StaticArray&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const StaticArray& a) noexcept
        requires Hashable<T, H>
    {
        keel_hash(h, a.as_ref());
    }
};

template <typename T, typename... U>
    requires(IsSame<T, U> && ...)
StaticArray(T, U...) -> StaticArray<T, 1 + sizeof...(U)>;

} // namespace keel
