#pragma once

#include "keel/core.h"

namespace keel {

struct NullOptT {
    explicit constexpr NullOptT(i32) noexcept {}
};

inline constexpr NullOptT kNullOpt{0};

template <typename T> class Optional {
public:
    constexpr Optional() noexcept : m_dummy(0), m_has_value(false) {}
    constexpr Optional(NullOptT) noexcept : m_dummy(0), m_has_value(false) {}

    constexpr Optional(const T& val)
        requires IsConstructible<T, const T&>
        : m_value(val), m_has_value(true) {}
    constexpr Optional(T&& val) noexcept : m_value(keel::move(val)), m_has_value(true) {}

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) &&
                (!IsSame<RemoveCvRef<U>, T>) && IsConstructible<T, U>
    explicit(!IsConvertible<U, T>) constexpr Optional(U&& val) noexcept(IsTriviallyCopyable<T>)
        : m_value(static_cast<T>(keel::forward<U>(val))), m_has_value(true) {}

    // Zero-header conversion from external optional-like types (e.g. std::optional<U>)
    template <typename Opt>
        requires(!IsSame<RemoveCvRef<Opt>, Optional>) && (!IsSame<RemoveCvRef<Opt>, NullOptT>) &&
                (!IsPointer<RemoveCvRef<Opt>>) && (!IsConstructible<T, const Opt&>) &&
                requires(const Opt& o) {
                    static_cast<bool>(o.has_value());
                    *o;
                } && IsConstructible<T, decltype(*detail::declval<const Opt&>())>
    explicit(!IsConvertible<decltype(*detail::declval<const Opt&>()), T>) constexpr Optional(const Opt& other)
        : m_dummy(0), m_has_value(static_cast<bool>(other.has_value())) {
        if (m_has_value) {
            if constexpr (IsArithmetic<T>) {
                ::new (&m_value) T(static_cast<T>(*other));
            } else {
                ::new (&m_value) T(*other);
            }
        }
    }

    constexpr ~Optional() noexcept
        requires IsTriviallyDestructible<T>
    = default;

    constexpr ~Optional() noexcept
        requires(!IsTriviallyDestructible<T>)
    {
        reset();
    }

    constexpr Optional(const Optional&) = default;
    constexpr Optional(const Optional& other)
        requires(!IsTriviallyCopyable<T> && IsConstructible<T, const T&>)
        : m_dummy(0), m_has_value(other.m_has_value) {
        if (m_has_value) {
            ::new (&m_value) T(other.m_value);
        }
    }
    Optional(const Optional&)
        requires(!IsConstructible<T, const T&>)
    = delete;

    constexpr Optional(Optional&&) noexcept = default;
    constexpr Optional(Optional&& other) noexcept
        requires(!IsTriviallyCopyable<T>)
        : m_dummy(0), m_has_value(other.m_has_value) {
        if (m_has_value) {
            ::new (&m_value) T(keel::move(other.m_value));
            other.reset();
        }
    }

    constexpr Optional& operator=(const Optional&) = default;
    constexpr Optional& operator=(const Optional& other)
        requires(!IsTriviallyCopyable<T> && IsConstructible<T, const T&>)
    {
        if (this != &other) {
            if (m_has_value && other.m_has_value) {
                m_value = other.m_value;
            } else if (other.m_has_value) {
                emplace(other.m_value);
            } else {
                reset();
            }
        }
        return *this;
    }
    Optional& operator=(const Optional&)
        requires(!IsConstructible<T, const T&>)
    = delete;

    [[nodiscard]] constexpr Optional clone() const {
        if (!m_has_value) return kNullOpt;
        if constexpr (requires { m_value.clone(); }) {
            return Optional(m_value.clone());
        } else {
            return Optional(m_value);
        }
    }

    constexpr Optional& operator=(Optional&&) noexcept = default;
    constexpr Optional& operator=(Optional&& other) noexcept
        requires(!IsTriviallyCopyable<T>)
    {
        if (this != &other) {
            if (m_has_value && other.m_has_value) {
                m_value = keel::move(other.m_value);
                other.reset();
            } else if (other.m_has_value) {
                emplace(keel::move(other.m_value));
                other.reset();
            } else {
                reset();
            }
        }
        return *this;
    }

    constexpr Optional& operator=(NullOptT) noexcept {
        reset();
        return *this;
    }

    template <typename U = T>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) &&
                IsConstructible<T, U> && IsConvertible<U, T>
    constexpr Optional& operator=(U&& val) {
        if (m_has_value) {
            m_value = static_cast<T>(keel::forward<U>(val));
        } else {
            emplace(keel::forward<U>(val));
        }
        return *this;
    }

    template <typename... Args> constexpr T& emplace(Args&&... args) {
        reset();
        ::new (&m_value) T(keel::forward<Args>(args)...);
        m_has_value = true;
        return m_value;
    }

    constexpr void reset() noexcept {
        if (m_has_value) {
            if constexpr (!IsTriviallyDestructible<T>) {
                m_value.~T();
            }
            m_has_value = false;
        }
    }

    [[nodiscard]] constexpr bool has_value() const noexcept { return m_has_value; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_has_value; }

    [[nodiscard]] constexpr T& value() & noexcept {
        KEEL_ASSERT(m_has_value);
        return m_value;
    }

    [[nodiscard]] constexpr const T& value() const& noexcept {
        KEEL_ASSERT(m_has_value);
        return m_value;
    }

    [[nodiscard]] constexpr T&& value() && noexcept {
        KEEL_ASSERT(m_has_value);
        return keel::move(m_value);
    }

    [[nodiscard]] constexpr T& operator*() & noexcept { return value(); }
    [[nodiscard]] constexpr const T& operator*() const& noexcept { return value(); }
    [[nodiscard]] constexpr T&& operator*() && noexcept { return keel::move(value()); }

    [[nodiscard]] constexpr T* operator->() noexcept {
        KEEL_ASSERT(m_has_value);
        return &m_value;
    }

    [[nodiscard]] constexpr const T* operator->() const noexcept {
        KEEL_ASSERT(m_has_value);
        return &m_value;
    }

    template <typename U> [[nodiscard]] constexpr T value_or(U&& fallback) const& {
        return m_has_value ? m_value : static_cast<T>(keel::forward<U>(fallback));
    }

    template <typename U> [[nodiscard]] constexpr T value_or(U&& fallback) && {
        return m_has_value ? keel::move(m_value) : static_cast<T>(keel::forward<U>(fallback));
    }

    [[nodiscard]] friend constexpr bool operator==(const Optional& a, const Optional& b) noexcept {
        if (a.m_has_value != b.m_has_value) return false;
        return !a.m_has_value || (a.m_value == b.m_value);
    }

    [[nodiscard]] friend constexpr bool operator==(const Optional& a, NullOptT) noexcept { return !a.m_has_value; }
    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) &&
                requires(const T& x, const U& y) { static_cast<bool>(x == y); }
    [[nodiscard]] friend constexpr bool operator==(const Optional& a, const U& val) noexcept {
        return a.m_has_value && (a.m_value == val);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Optional& opt) noexcept
        requires requires(H& hasher, const T& v) { hasher.add(v); }
    {
        h.add_int(opt.m_has_value);
        if (opt.m_has_value) {
            h.add(opt.m_value);
        }
    }

private:
    union {
        char m_dummy;
        T m_value;
    };
    bool m_has_value = false;
};

// Partial specialization for lvalue references (`sizeof(Optional<T&>) == sizeof(T*)`, zero-overhead, rebinding on assign).
template <typename T> class Optional<T&> {
public:
    constexpr Optional() noexcept = default;
    constexpr Optional(NullOptT) noexcept : m_ptr(nullptr) {}
    constexpr Optional(const Optional&) noexcept = default;
    constexpr Optional(Optional&&) noexcept = default;

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) && IsConvertible<U*, T*>
    constexpr Optional(U& val) noexcept : m_ptr(keel::addressof(val)) {}

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) && IsConvertible<U*, T*>
    constexpr Optional(const Optional<U&>& other) noexcept
        : m_ptr(other.has_value() ? keel::addressof(*other) : nullptr) {}

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>)
    Optional(const U&&) = delete;

    constexpr ~Optional() noexcept = default;

    constexpr Optional& operator=(const Optional&) noexcept = default;
    constexpr Optional& operator=(Optional&&) noexcept = default;

    constexpr Optional& operator=(NullOptT) noexcept {
        reset();
        return *this;
    }

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) && IsConvertible<U*, T*>
    constexpr Optional& operator=(U& val) noexcept {
        m_ptr = keel::addressof(val);
        return *this;
    }

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>)
    Optional& operator=(const U&&) = delete;

    template <typename U>
        requires IsConvertible<U*, T*>
    constexpr T& emplace(U& val) noexcept {
        m_ptr = keel::addressof(val);
        return *m_ptr;
    }

    template <typename U> void emplace(const U&&) = delete;

    constexpr void reset() noexcept { m_ptr = nullptr; }

    [[nodiscard]] constexpr bool has_value() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_ptr != nullptr; }

    [[nodiscard]] constexpr T& value() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] constexpr T& operator*() const noexcept { return value(); }

    [[nodiscard]] constexpr T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    template <typename U> [[nodiscard]] constexpr RemoveCv<T> value_or(U&& fallback) const {
        return (m_ptr != nullptr) ? *m_ptr : static_cast<RemoveCv<T>>(keel::forward<U>(fallback));
    }

    [[nodiscard]] friend constexpr bool operator==(const Optional& a, const Optional& b) noexcept {
        if (a.m_ptr == nullptr || b.m_ptr == nullptr) {
            return a.m_ptr == b.m_ptr;
        }
        return *a.m_ptr == *b.m_ptr;
    }

    [[nodiscard]] friend constexpr bool operator==(const Optional& a, NullOptT) noexcept {
        return a.m_ptr == nullptr;
    }

    template <typename U>
        requires(!IsSame<RemoveCvRef<U>, Optional>) && (!IsSame<RemoveCvRef<U>, NullOptT>) &&
                requires(const T& x, const U& y) { static_cast<bool>(x == y); }
    [[nodiscard]] friend constexpr bool operator==(const Optional& a, const U& val) noexcept {
        return (a.m_ptr != nullptr) && (*a.m_ptr == val);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Optional& opt) noexcept
        requires requires(H& hasher, const T& v) { hasher.add(v); }
    {
        h.add_int(opt.m_ptr != nullptr);
        if (opt.m_ptr != nullptr) {
            h.add(*opt.m_ptr);
        }
    }

private:
    T* m_ptr{nullptr};
};

// Rvalue-reference optionals are disallowed to prevent dangling references.
template <typename T> class Optional<T&&>;

// Zero-overhead optional storing a reserved sentinel value inside T itself (sizeof == sizeof(T)).
template <typename T, T Sentinel> class SentinelOptional {
public:
    constexpr SentinelOptional() noexcept : m_value(Sentinel) {}
    constexpr SentinelOptional(NullOptT) noexcept : m_value(Sentinel) {}
    constexpr SentinelOptional(T val) noexcept : m_value(val) { KEEL_ASSERT(!(val == Sentinel)); }

    constexpr void reset() noexcept { m_value = Sentinel; }

    [[nodiscard]] constexpr bool has_value() const noexcept { return !(m_value == Sentinel); }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return !(m_value == Sentinel); }

    [[nodiscard]] constexpr const T& value() const noexcept {
        KEEL_ASSERT(has_value());
        return m_value;
    }

    [[nodiscard]] constexpr const T& operator*() const noexcept { return value(); }
    [[nodiscard]] constexpr const T* operator->() const noexcept {
        KEEL_ASSERT(has_value());
        return &m_value;
    }

    [[nodiscard]] constexpr T value_or(T fallback) const noexcept { return has_value() ? m_value : fallback; }

    [[nodiscard]] friend constexpr bool operator==(SentinelOptional a, SentinelOptional b) noexcept {
        return a.m_value == b.m_value;
    }

    [[nodiscard]] friend constexpr bool operator==(SentinelOptional a, NullOptT) noexcept { return !a.has_value(); }
    [[nodiscard]] friend constexpr bool operator==(SentinelOptional a, T val) noexcept {
        return a.has_value() && a.m_value == val;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, SentinelOptional opt) noexcept
        requires requires(H& hasher, const T& v) { hasher.add(v); }
    {
        const bool present = opt.has_value();
        h.add_int(present);
        if (present) {
            h.add(opt.m_value);
        }
    }

private:
    T m_value = Sentinel;
};

// Runtime-checked narrowing / sign-changing arithmetic conversion (returns kNullOpt if out of range).
template <typename To, typename From>
    requires(IsArithmetic<To> && IsArithmetic<From>)
[[nodiscard]] constexpr Optional<RemoveCv<To>> try_narrow(From val) noexcept {
    using ToT = RemoveCv<To>;
    if (!detail::in_numeric_range<ToT>(val)) {
        return kNullOpt;
    }
    if constexpr (IsFloatingPoint<ToT> && IsFloatingPoint<RemoveCv<From>> && sizeof(ToT) < sizeof(From)) {
        return saturate<ToT>(val);
    } else {
        return static_cast<ToT>(val);
    }
}

// Runtime-checked int -> enum conversion against inclusive bounds [min_val, max_val] (returns kNullOpt if out of range).
template <typename E, typename From>
    requires(IsEnum<E> && IsIntegral<From> && !IsSame<RemoveCv<From>, bool>)
[[nodiscard]] constexpr Optional<RemoveCv<E>> try_enum(From val, E min_val, E max_val) noexcept {
    using U = UnderlyingType<E>;
    if (!detail::in_numeric_range<U>(val)) {
        return kNullOpt;
    }
    const U u = static_cast<U>(val);
    if (u < to_underlying(min_val) || u > to_underlying(max_val)) {
        return kNullOpt;
    }
    return static_cast<RemoveCv<E>>(u);
}

} // namespace keel
