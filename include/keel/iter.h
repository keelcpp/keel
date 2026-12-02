#pragma once

#include "keel/core.h"

namespace keel {

namespace detail {
template <typename>
inline constexpr bool kIsStridedMdRef = false;
} // namespace detail

// Proxy wrapper enabling `it->field` when `*it` returns a lightweight value/tuple struct (e.g. HashMap::Entry).
template <typename T> struct ArrowProxy {
    T value;

    [[nodiscard]] constexpr const T* operator->() const noexcept { return &value; }
    [[nodiscard]] constexpr T* operator->() noexcept { return &value; }
};

// Concept matching any contiguous range with `.data()` pointer and `.size()` (excluding strided MdRef views).
template <typename R>
concept ContiguousRange =
    (!detail::kIsStridedMdRef<RemoveCvRef<R>>) &&
    requires(R& r) {
        r.data();
        r.size();
    } && IsPointer<decltype(detail::declval<R&>().data())>;

template <typename R>
concept MutContiguousRange =
    ContiguousRange<R> && (!IsConst<RemoveReference<R>>) &&
    (!IsConst<RemovePointer<decltype(detail::declval<R&>().data())>>);

// Concept matching any iterable range with `.begin()` and `.end()`.
template <typename R>
concept IterableRange = requires(R& r) {
    r.begin();
    r.end();
};

// Zero-header reverse iterator adapter (works on raw pointers `T*` and custom bidirectional/random-access iterators).
template <typename Iter> class ReverseIterator {
public:
    using iterator_type = Iter;
    using difference_type = isize;
    using reference = decltype(*detail::declval<Iter&>());
    using value_type = RemoveCvRef<reference>;
    using pointer = Conditional<IsPointer<Iter>, Iter, ArrowProxy<reference>>;

    constexpr ReverseIterator() noexcept = default;
    explicit constexpr ReverseIterator(Iter current) noexcept : m_current(current) {}

    template <typename Other>
        requires(!IsSame<Other, Iter> && IsConvertible<Other, Iter>)
    constexpr ReverseIterator(const ReverseIterator<Other>& other) noexcept : m_current(other.base()) {}

    [[nodiscard]] constexpr Iter base() const noexcept { return m_current; }

    [[nodiscard]] constexpr reference operator*() const noexcept {
        Iter tmp = m_current;
        --tmp;
        return *tmp;
    }

    [[nodiscard]] constexpr auto operator->() const noexcept {
        Iter tmp = m_current;
        --tmp;
        if constexpr (IsPointer<Iter>) {
            return tmp;
        } else if constexpr (requires { tmp.operator->(); }) {
            return tmp.operator->();
        } else {
            return ArrowProxy<reference>{*tmp};
        }
    }

    constexpr ReverseIterator& operator++() noexcept {
        --m_current;
        return *this;
    }

    constexpr ReverseIterator operator++(i32) noexcept {
        ReverseIterator tmp = *this;
        --m_current;
        return tmp;
    }

    constexpr ReverseIterator& operator--() noexcept {
        ++m_current;
        return *this;
    }

    constexpr ReverseIterator operator--(i32) noexcept {
        ReverseIterator tmp = *this;
        ++m_current;
        return tmp;
    }

    constexpr ReverseIterator& operator+=(isize n) noexcept
        requires requires(Iter& it, isize d) { it -= d; }
    {
        m_current -= n;
        return *this;
    }

    constexpr ReverseIterator& operator-=(isize n) noexcept
        requires requires(Iter& it, isize d) { it += d; }
    {
        m_current += n;
        return *this;
    }

    [[nodiscard]] constexpr ReverseIterator operator+(isize n) const noexcept
        requires requires(const Iter& it, isize d) { it - d; }
    {
        return ReverseIterator(m_current - n);
    }

    [[nodiscard]] friend constexpr ReverseIterator operator+(isize n, const ReverseIterator& it) noexcept
        requires requires(const Iter& x, isize d) { x - d; }
    {
        return ReverseIterator(it.m_current - n);
    }

    [[nodiscard]] constexpr ReverseIterator operator-(isize n) const noexcept
        requires requires(const Iter& it, isize d) { it + d; }
    {
        return ReverseIterator(m_current + n);
    }

    template <typename Other>
    [[nodiscard]] friend constexpr isize operator-(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { b.base() - a.base(); }
    {
        return as<isize>(b.base() - a.base());
    }

    [[nodiscard]] constexpr reference operator[](isize n) const noexcept
        requires requires(const Iter& it, isize d) { it - d; }
    {
        return *(*this + n);
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator==(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { a.base() == b.base(); }
    {
        return a.base() == b.base();
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator!=(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { a.base() != b.base(); }
    {
        return a.base() != b.base();
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator<(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { b.base() < a.base(); }
    {
        return b.base() < a.base();
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator<=(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { b.base() <= a.base(); }
    {
        return b.base() <= a.base();
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator>(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { b.base() > a.base(); }
    {
        return b.base() > a.base();
    }

    template <typename Other>
    [[nodiscard]] friend constexpr bool operator>=(const ReverseIterator& a, const ReverseIterator<Other>& b) noexcept
        requires requires { b.base() >= a.base(); }
    {
        return b.base() >= a.base();
    }

private:
    Iter m_current{};
};

template <typename Iter>
[[nodiscard]] constexpr ReverseIterator<Iter> make_reverse_iterator(Iter it) noexcept {
    return ReverseIterator<Iter>(it);
}

// Lifetime-safe reverse range view: binds lvalue ranges by reference and moves rvalue ranges/views by value.
template <typename Range> class ReversedView {
public:
    explicit constexpr ReversedView(Range&& range) noexcept : m_range(keel::forward<Range>(range)) {}

    [[nodiscard]] constexpr auto begin() noexcept {
        if constexpr (requires { m_range.rbegin(); }) {
            return m_range.rbegin();
        } else {
            return make_reverse_iterator(m_range.end());
        }
    }

    [[nodiscard]] constexpr auto end() noexcept {
        if constexpr (requires { m_range.rend(); }) {
            return m_range.rend();
        } else {
            return make_reverse_iterator(m_range.begin());
        }
    }

    [[nodiscard]] constexpr auto begin() const noexcept {
        if constexpr (requires { m_range.rbegin(); }) {
            return m_range.rbegin();
        } else {
            return make_reverse_iterator(m_range.end());
        }
    }

    [[nodiscard]] constexpr auto end() const noexcept {
        if constexpr (requires { m_range.rend(); }) {
            return m_range.rend();
        } else {
            return make_reverse_iterator(m_range.begin());
        }
    }

private:
    Range m_range;
};

template <typename R>
    requires IterableRange<R>
[[nodiscard]] constexpr ReversedView<R> reversed(R&& range) noexcept {
    return ReversedView<R>(keel::forward<R>(range));
}

// Structured-binding friendly pair yielded by `keel::enumerate(range)`.
template <typename Ref> struct Enumerated {
    usize index;
    Ref value;
};

template <typename Iter, typename EndIter> class EnumerateIterator {
public:
    using ItemRef = decltype(*detail::declval<Iter&>());
    using value_type = Enumerated<ItemRef>;
    using difference_type = isize;
    using reference = value_type;
    using pointer = ArrowProxy<value_type>;

    constexpr EnumerateIterator() noexcept = default;
    constexpr EnumerateIterator(Iter it, usize idx) noexcept : m_it(it), m_idx(idx) {}

    [[nodiscard]] constexpr value_type operator*() const noexcept {
        Iter copy = m_it;
        return value_type{m_idx, *copy};
    }

    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{**this}; }

    constexpr EnumerateIterator& operator++() noexcept {
        ++m_it;
        ++m_idx;
        return *this;
    }

    constexpr EnumerateIterator operator++(i32) noexcept {
        EnumerateIterator tmp = *this;
        ++(*this);
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const EnumerateIterator& other) const noexcept {
        return m_it == other.m_it;
    }
    [[nodiscard]] constexpr bool operator!=(const EnumerateIterator& other) const noexcept {
        return m_it != other.m_it;
    }

    [[nodiscard]] constexpr bool operator==(const EndIter& sentinel) const noexcept
        requires(!IsSame<Iter, EndIter>)
    {
        return m_it == sentinel;
    }
    [[nodiscard]] constexpr bool operator!=(const EndIter& sentinel) const noexcept
        requires(!IsSame<Iter, EndIter>)
    {
        return m_it != sentinel;
    }

private:
    Iter m_it{};
    usize m_idx = 0;
};

template <typename Range> class EnumerateView {
public:
    constexpr EnumerateView(Range&& range, usize start) noexcept
        : m_range(keel::forward<Range>(range)), m_start(start) {}

    [[nodiscard]] constexpr auto begin() noexcept {
        using B = decltype(m_range.begin());
        using E = decltype(m_range.end());
        return EnumerateIterator<B, E>(m_range.begin(), m_start);
    }

    [[nodiscard]] constexpr auto end() noexcept {
        using B = decltype(m_range.begin());
        using E = decltype(m_range.end());
        if constexpr (IsSame<B, E>) {
            return EnumerateIterator<B, E>(m_range.end(), 0);
        } else {
            return m_range.end();
        }
    }

    [[nodiscard]] constexpr auto begin() const noexcept {
        using B = decltype(m_range.begin());
        using E = decltype(m_range.end());
        return EnumerateIterator<B, E>(m_range.begin(), m_start);
    }

    [[nodiscard]] constexpr auto end() const noexcept {
        using B = decltype(m_range.begin());
        using E = decltype(m_range.end());
        if constexpr (IsSame<B, E>) {
            return EnumerateIterator<B, E>(m_range.end(), 0);
        } else {
            return m_range.end();
        }
    }

private:
    Range m_range;
    usize m_start = 0;
};

template <typename R>
    requires IterableRange<R>
[[nodiscard]] constexpr EnumerateView<R> enumerate(R&& range, usize start = 0) noexcept {
    return EnumerateView<R>(keel::forward<R>(range), start);
}

} // namespace keel
