#pragma once

#include "keel/error.h"

namespace keel {

template <typename T, typename E = Error> class [[nodiscard]] Result {
public:
    constexpr Result(const T& val)
        requires IsConstructible<T, const T&>
        : m_value(val), m_has_value(true) {}
    constexpr Result(T&& val) noexcept : m_value(keel::move(val)), m_has_value(true) {}

    constexpr Result(const E& err) noexcept : m_error(err), m_has_value(false) { KEEL_ASSERT(!err.is_ok()); }
    constexpr Result(E&& err) noexcept : m_error(keel::move(err)), m_has_value(false) { KEEL_ASSERT(!m_error.is_ok()); }

    constexpr Result(ErrorCode code) noexcept
        requires IsSame<E, Error>
        : m_error(Error{code, 0}), m_has_value(false) {
        KEEL_ASSERT(code != ErrorCode::Ok);
    }

    constexpr ~Result() noexcept
        requires(IsTriviallyDestructible<T> && IsTriviallyDestructible<E>)
    = default;

    constexpr ~Result() noexcept
        requires(!(IsTriviallyDestructible<T> && IsTriviallyDestructible<E>))
    {
        destroy();
    }

    constexpr Result(const Result&) = default;
    constexpr Result(const Result& other)
        requires(!(IsTriviallyCopyable<T> && IsTriviallyCopyable<E>) &&
                 IsConstructible<T, const T&> && IsConstructible<E, const E&>)
        : m_has_value(other.m_has_value) {
        if (m_has_value) {
            ::new (&m_value) T(other.m_value);
        } else {
            ::new (&m_error) E(other.m_error);
        }
    }
    Result(const Result&)
        requires(!(IsConstructible<T, const T&> && IsConstructible<E, const E&>))
    = delete;

    constexpr Result(Result&&) noexcept = default;
    constexpr Result(Result&& other) noexcept
        requires(!(IsTriviallyCopyable<T> && IsTriviallyCopyable<E>))
        : m_has_value(other.m_has_value) {
        if (m_has_value) {
            ::new (&m_value) T(keel::move(other.m_value));
        } else {
            ::new (&m_error) E(keel::move(other.m_error));
        }
    }

    constexpr Result& operator=(const Result&) = default;
    constexpr Result& operator=(const Result& other)
        requires(!(IsTriviallyCopyable<T> && IsTriviallyCopyable<E>) &&
                 IsConstructible<T, const T&> && IsConstructible<E, const E&>)
    {
        if (this != &other) {
            destroy();
            m_has_value = other.m_has_value;
            if (m_has_value) {
                ::new (&m_value) T(other.m_value);
            } else {
                ::new (&m_error) E(other.m_error);
            }
        }
        return *this;
    }
    Result& operator=(const Result&)
        requires(!(IsConstructible<T, const T&> && IsConstructible<E, const E&>))
    = delete;

    constexpr Result& operator=(Result&&) noexcept = default;
    constexpr Result& operator=(Result&& other) noexcept
        requires(!(IsTriviallyCopyable<T> && IsTriviallyCopyable<E>))
    {
        if (this != &other) {
            destroy();
            m_has_value = other.m_has_value;
            if (m_has_value) {
                ::new (&m_value) T(keel::move(other.m_value));
            } else {
                ::new (&m_error) E(keel::move(other.m_error));
            }
        }
        return *this;
    }

    [[nodiscard]] constexpr bool is_ok() const noexcept { return m_has_value; }
    [[nodiscard]] constexpr bool is_err() const noexcept { return !m_has_value; }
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

    [[nodiscard]] constexpr const T&& value() const&& noexcept {
        KEEL_ASSERT(m_has_value);
        return static_cast<const T&&>(m_value);
    }

    [[nodiscard]] constexpr T& operator*() & noexcept { return value(); }
    [[nodiscard]] constexpr const T& operator*() const& noexcept { return value(); }
    [[nodiscard]] constexpr T&& operator*() && noexcept { return keel::move(value()); }
    [[nodiscard]] constexpr const T&& operator*() const&& noexcept { return static_cast<const T&&>(value()); }

    [[nodiscard]] constexpr T* operator->() noexcept {
        KEEL_ASSERT(m_has_value);
        return &m_value;
    }

    [[nodiscard]] constexpr const T* operator->() const noexcept {
        KEEL_ASSERT(m_has_value);
        return &m_value;
    }

    [[nodiscard]] constexpr E& error() & noexcept {
        KEEL_ASSERT(!m_has_value);
        return m_error;
    }

    [[nodiscard]] constexpr const E& error() const& noexcept {
        KEEL_ASSERT(!m_has_value);
        return m_error;
    }

    [[nodiscard]] constexpr E&& error() && noexcept {
        KEEL_ASSERT(!m_has_value);
        return keel::move(m_error);
    }

    [[nodiscard]] constexpr const E&& error() const&& noexcept {
        KEEL_ASSERT(!m_has_value);
        return static_cast<const E&&>(m_error);
    }

    template <typename U> [[nodiscard]] constexpr T value_or(U&& fallback) const& {
        return m_has_value ? m_value : static_cast<T>(keel::forward<U>(fallback));
    }

    template <typename U> [[nodiscard]] constexpr T value_or(U&& fallback) && {
        return m_has_value ? keel::move(m_value) : static_cast<T>(keel::forward<U>(fallback));
    }

private:
    constexpr void destroy() noexcept {
        if (m_has_value) {
            m_value.~T();
        } else {
            m_error.~E();
        }
    }

    union {
        T m_value;
        E m_error;
    };
    bool m_has_value = false;
};

template <typename E> class [[nodiscard]] Result<void, E> {
public:
    constexpr Result() noexcept : m_error{}, m_has_value(true) {}
    constexpr Result(const E& err)
        requires IsConstructible<E, const E&>
        : m_error(err), m_has_value(err.is_ok()) {}
    constexpr Result(E&& err) noexcept : m_error(keel::move(err)), m_has_value(m_error.is_ok()) {}
    constexpr Result(ErrorCode code) noexcept
        requires IsSame<E, Error>
        : m_error(Error{code, 0}), m_has_value(code == ErrorCode::Ok) {}

    [[nodiscard]] constexpr bool is_ok() const noexcept { return m_has_value; }
    [[nodiscard]] constexpr bool is_err() const noexcept { return !m_has_value; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_has_value; }

    [[nodiscard]] constexpr E& error() & noexcept {
        KEEL_ASSERT(!m_has_value);
        return m_error;
    }

    [[nodiscard]] constexpr const E& error() const& noexcept {
        KEEL_ASSERT(!m_has_value);
        return m_error;
    }

    [[nodiscard]] constexpr E&& error() && noexcept {
        KEEL_ASSERT(!m_has_value);
        return keel::move(m_error);
    }

    [[nodiscard]] constexpr const E&& error() const&& noexcept {
        KEEL_ASSERT(!m_has_value);
        return static_cast<const E&&>(m_error);
    }

private:
    E m_error{};
    bool m_has_value = true;
};

#define KEEL_CONCAT_INNER_(a, ...) a##__VA_ARGS__
#define KEEL_CONCAT_(a, ...) KEEL_CONCAT_INNER_(a, __VA_ARGS__)

#define KEEL_DETAIL_EXPAND_(...) __VA_ARGS__
#define KEEL_DETAIL_UNPAREN_IMPL_(...) KEEL_DETAIL_STRIP_ __VA_ARGS__
#define KEEL_DETAIL_NOTHING_KEEL_DETAIL_UNPAREN_IMPL_
#define KEEL_DETAIL_NOTHING_KEEL_DETAIL_STRIP_
#define KEEL_UNPAREN_(x) KEEL_DETAIL_EXPAND_(KEEL_CONCAT_(KEEL_DETAIL_NOTHING_, KEEL_DETAIL_UNPAREN_IMPL_ x))

#if defined(__clang__)
#if __has_warning("-Wcounter-extension")
#pragma clang diagnostic ignored "-Wcounter-extension"
#endif
#endif

#define KEEL_TRY_IMPL_(var, ...)                                                                                       \
    do {                                                                                                               \
        auto&& var = (__VA_ARGS__);                                                                                    \
        if (!var.is_ok()) [[unlikely]] {                                                                               \
            return ::keel::forward<decltype(var)>(var).error();                                                        \
        }                                                                                                              \
    } while (0)

#define KEEL_TRY(...) KEEL_TRY_IMPL_(KEEL_CONCAT_(keel_try_v_, __COUNTER__), __VA_ARGS__)

// Evaluates `expr`, returns `error()` on failure, or initializes/assigns `lhs` from `value()`.
// Parenthesize `lhs` if its declaration contains commas, e.g.:
//   KEEL_TRY_ASSIGN((Pair<u64, u16> p), alloc_pair<u64, u16>());
//   KEEL_TRY_ASSIGN((auto [addr, idx]), alloc_pair<u64, u16>());
#define KEEL_TRY_ASSIGN_IMPL_(var, lhs, ...)                                                                           \
    auto&& var = (__VA_ARGS__);                                                                                        \
    if (!var.is_ok()) [[unlikely]] {                                                                                   \
        return ::keel::forward<decltype(var)>(var).error();                                                            \
    }                                                                                                                  \
    KEEL_UNPAREN_(lhs) = ::keel::forward<decltype(var)>(var).value()

#define KEEL_TRY_ASSIGN(lhs, ...) KEEL_TRY_ASSIGN_IMPL_(KEEL_CONCAT_(keel_res_v_, __COUNTER__), lhs, __VA_ARGS__)

// Single-statement variant for assigning into an already-declared `lhs`: destroys the temporary `Result` immediately
// and is safe inside unbraced `if (...) KEEL_TRY_SET(x, expr); else ...`.
#define KEEL_TRY_SET_IMPL_(var, lhs, ...)                                                                              \
    do {                                                                                                               \
        auto&& var = (__VA_ARGS__);                                                                                    \
        if (!var.is_ok()) [[unlikely]] {                                                                               \
            return ::keel::forward<decltype(var)>(var).error();                                                        \
        }                                                                                                              \
        KEEL_UNPAREN_(lhs) = ::keel::forward<decltype(var)>(var).value();                                              \
    } while (0)

#define KEEL_TRY_SET(lhs, ...) KEEL_TRY_SET_IMPL_(KEEL_CONCAT_(keel_set_v_, __COUNTER__), lhs, __VA_ARGS__)

} // namespace keel
