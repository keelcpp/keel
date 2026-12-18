#pragma once

#include "keel/result.h"
#include "keel/string.h"

namespace keel {

// Locale-independent integer and floating-point parsing & formatting, plus explicit
// `NumberSeparators` overloads (zero global locale state, zero heap allocations).
// Floating-point formatting produces the shortest round-trip representation.

struct NumberSeparators {
    char decimal = '.';
    char group = '\0'; // '\0' = no thousands grouping; e.g. ' ', ',', '.', '\''

    constexpr bool operator==(const NumberSeparators&) const noexcept = default;
};

[[nodiscard]] Result<i64, ParseError> parse_i64(StringRef str, i32 base = 10) noexcept;
[[nodiscard]] Result<u64, ParseError> parse_u64(StringRef str, i32 base = 10) noexcept;
[[nodiscard]] Result<f64, ParseError> parse_f64(StringRef str) noexcept;
[[nodiscard]] Result<f32, ParseError> parse_f32(StringRef str) noexcept;

// Parses base-10 integer or floating-point values using explicit `sep` (no global locale state).
// When `group == ' '`, also accepts UTF-8 non-breaking spaces (U+00A0 / U+202F) between integer digits.
[[nodiscard]] Result<i64, ParseError> parse_i64_localized(StringRef str, char group_sep = '\0') noexcept;
[[nodiscard]] Result<f64, ParseError> parse_f64_localized(StringRef str, NumberSeparators sep = {}) noexcept;

// Writes integer representation into `buf` (up to `cap` bytes, not null-terminated) and returns length written.
[[nodiscard]] usize format_i64(i64 value, i32 base, bool uppercase, char* buf, usize cap) noexcept;
[[nodiscard]] inline usize format_i64(i64 value, char* buf, usize cap) noexcept {
    return format_i64(value, 10, false, buf, cap);
}

[[nodiscard]] usize format_u64(u64 value, i32 base, bool uppercase, char* buf, usize cap) noexcept;
[[nodiscard]] inline usize format_u64(u64 value, char* buf, usize cap) noexcept {
    return format_u64(value, 10, false, buf, cap);
}

// Shortest round-trip formatting of `value` into `buf` (up to `cap` bytes) and returns length written.
[[nodiscard]] usize format_f64(f64 value, char* buf, usize cap) noexcept;
[[nodiscard]] usize format_f32(f32 value, char* buf, usize cap) noexcept;

// Fixed-precision (`%.Nf`) formatting of `value` into `buf`.
[[nodiscard]] usize format_f64_fixed(f64 value, i32 precision, char* buf, usize cap) noexcept;

// Base-10 integer and fixed-precision `f64` formatting with explicit decimal & 3-digit thousands separators
// into `buf` (up to `cap` bytes, not null-terminated; returns length written).
[[nodiscard]] usize format_i64_grouped(i64 value, char group_sep, char* buf, usize cap) noexcept;
[[nodiscard]] usize format_u64_grouped(u64 value, char group_sep, char* buf, usize cap) noexcept;
[[nodiscard]] usize format_f64_grouped(f64 value, i32 precision, NumberSeparators sep, char* buf, usize cap) noexcept;

// General (`%.Ng` / `{:g}`) formatting of `value` into `buf` with `precision` significant digits
// and trailing zeros stripped.
[[nodiscard]] usize format_f64_general(f64 value, i32 precision, bool uppercase, char* buf, usize cap) noexcept;
[[nodiscard]] inline usize format_f64_general(f64 value, i32 precision, char* buf, usize cap) noexcept {
    return format_f64_general(value, precision, false, buf, cap);
}
[[nodiscard]] inline usize format_f64_general(f64 value, char* buf, usize cap) noexcept {
    return format_f64_general(value, 6, false, buf, cap);
}

// Scientific (`%.Ne` / `{:e}`) formatting of `value` into `buf` with `precision` digits after the decimal point.
[[nodiscard]] usize format_f64_scientific(f64 value, i32 precision, bool uppercase, char* buf, usize cap) noexcept;
[[nodiscard]] inline usize format_f64_scientific(f64 value, i32 precision, char* buf, usize cap) noexcept {
    return format_f64_scientific(value, precision, false, buf, cap);
}
[[nodiscard]] inline usize format_f64_scientific(f64 value, char* buf, usize cap) noexcept {
    return format_f64_scientific(value, 6, false, buf, cap);
}

// Safe MutStringRef (`MutArrayRef<char>`) buffer overloads returning the written StringRef slice.
// Accepts `char[N]`, `StaticArray<char, N>`, `Array<char>`, or `MutStringRef(ptr, cap)`.
[[nodiscard]] inline StringRef format_i64_to(i64 value, i32 base, bool uppercase, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_i64(value, base, uppercase, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_i64_to(i64 value, i32 base, MutStringRef buf) noexcept {
    return format_i64_to(value, base, false, buf);
}
[[nodiscard]] inline StringRef format_i64_to(i64 value, MutStringRef buf) noexcept {
    return format_i64_to(value, 10, false, buf);
}

[[nodiscard]] inline StringRef format_u64_to(u64 value, i32 base, bool uppercase, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_u64(value, base, uppercase, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_u64_to(u64 value, i32 base, MutStringRef buf) noexcept {
    return format_u64_to(value, base, false, buf);
}
[[nodiscard]] inline StringRef format_u64_to(u64 value, MutStringRef buf) noexcept {
    return format_u64_to(value, 10, false, buf);
}

[[nodiscard]] inline StringRef format_f64_to(f64 value, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f64(value, buf.data(), buf.size()));
}

[[nodiscard]] inline StringRef format_f32_to(f32 value, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f32(value, buf.data(), buf.size()));
}

[[nodiscard]] inline StringRef format_f64_fixed_to(f64 value, i32 precision, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f64_fixed(value, precision, buf.data(), buf.size()));
}

[[nodiscard]] inline StringRef format_i64_grouped_to(i64 value, char group_sep, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_i64_grouped(value, group_sep, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_u64_grouped_to(u64 value, char group_sep, MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_u64_grouped(value, group_sep, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_f64_grouped_to(f64 value, i32 precision, NumberSeparators sep,
                                                     MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f64_grouped(value, precision, sep, buf.data(), buf.size()));
}

[[nodiscard]] inline StringRef format_f64_general_to(f64 value, i32 precision, bool uppercase,
                                                     MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f64_general(value, precision, uppercase, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_f64_general_to(f64 value, i32 precision, MutStringRef buf) noexcept {
    return format_f64_general_to(value, precision, false, buf);
}
[[nodiscard]] inline StringRef format_f64_general_to(f64 value, MutStringRef buf) noexcept {
    return format_f64_general_to(value, 6, false, buf);
}

[[nodiscard]] inline StringRef format_f64_scientific_to(f64 value, i32 precision, bool uppercase,
                                                        MutStringRef buf) noexcept {
    return StringRef(buf.data(), format_f64_scientific(value, precision, uppercase, buf.data(), buf.size()));
}
[[nodiscard]] inline StringRef format_f64_scientific_to(f64 value, i32 precision, MutStringRef buf) noexcept {
    return format_f64_scientific_to(value, precision, false, buf);
}
[[nodiscard]] inline StringRef format_f64_scientific_to(f64 value, MutStringRef buf) noexcept {
    return format_f64_scientific_to(value, 6, false, buf);
}

template <typename T>
    requires IsFloatingPoint<T>
struct Complex;

[[nodiscard]] ParseError keel_parse(StringRef str, Complex<f32>& out) noexcept;
[[nodiscard]] ParseError keel_parse(StringRef str, Complex<f64>& out) noexcept;

namespace detail {

template <typename T>
inline constexpr bool IsNumericInt =
    IsIntegral<keel::RemoveCv<T>> && (!IsSame<keel::RemoveCv<T>, bool>) && (!IsSame<keel::RemoveCv<T>, char>);

[[nodiscard]] constexpr i32 parse_char_to_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return as<i32>(c - '0');
    if (c >= 'a' && c <= 'z') return 10 + as<i32>(c - 'a');
    if (c >= 'A' && c <= 'Z') return 10 + as<i32>(c - 'A');
    return -1;
}

template <typename T>
concept HasAdlKeelParse = requires(StringRef s, T& out) {
    { keel_parse(s, out) } -> SameAs<ParseError>;
};

template <typename T>
concept HasMemberKeelParse = requires(StringRef s, T& out) {
    { out.keel_parse(s) } -> SameAs<ParseError>;
};

template <typename T>
concept HasStaticParseResultParseError = requires(StringRef s) {
    { T::parse(s) } -> SameAs<Result<T, ParseError>>;
};

template <typename T>
concept HasStaticParseResultError = requires(StringRef s) {
    { T::parse(s) } -> SameAs<Result<T, Error>>;
};

} // namespace detail

// Constexpr strict integer parser for any numeric integral type (`i8..i64`, `u8..u64`, `isize`, `usize`).
// `u8` and `i8` are always parsed as numeric values (never ASCII characters).
// Consumes the entire `StringRef` and reports exact byte offset on `InvalidData` or `Overflow`.
template <typename T>
    requires detail::IsNumericInt<T>
[[nodiscard]] constexpr Result<RemoveCv<T>, ParseError> parse_int(StringRef str, i32 base = 10) noexcept {
    using CleanT = RemoveCv<T>;
    if (base < 2 || base > 36) return ParseError{ErrorCode::InvalidArgument, 0u};
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0u};

    usize i = 0u;
    const u64 u_base = as<u64>(base);

    if constexpr (IsSigned<CleanT>) {
        bool negative = false;
        if (str[0] == '-') {
            negative = true;
            ++i;
        } else if (str[0] == '+') {
            ++i;
        }
        if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};

        const u64 pos_max = as<u64>(Limits<CleanT>::kMax);
        const u64 max_abs = negative ? (pos_max + 1ULL) : pos_max;
        const u64 cutoff = max_abs / u_base;
        const u64 cutlim = max_abs % u_base;

        u64 acc = 0ULL;
        for (; i < str.size(); ++i) {
            const i32 d = detail::parse_char_to_digit(str[i]);
            if (d < 0 || d >= base) return ParseError{ErrorCode::InvalidData, i};
            const u64 ud = as<u64>(d);
            if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
                return ParseError{ErrorCode::Overflow, i};
            }
            acc = acc * u_base + ud;
        }

        if (negative) {
            if (acc == pos_max + 1ULL) return Limits<CleanT>::kMin;
            return as<CleanT>(-as<i64>(acc));
        }
        return as<CleanT>(acc);
    } else {
        if (str[0] == '+') {
            ++i;
        } else if (str[0] == '-') {
            return ParseError{ErrorCode::InvalidData, 0u};
        }
        if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};

        const u64 max_val = as<u64>(Limits<CleanT>::kMax);
        const u64 cutoff = max_val / u_base;
        const u64 cutlim = max_val % u_base;

        u64 acc = 0ULL;
        for (; i < str.size(); ++i) {
            const i32 d = detail::parse_char_to_digit(str[i]);
            if (d < 0 || d >= base) return ParseError{ErrorCode::InvalidData, i};
            const u64 ud = as<u64>(d);
            if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
                return ParseError{ErrorCode::Overflow, i};
            }
            acc = acc * u_base + ud;
        }
        return as<CleanT>(acc);
    }
}

// Case-insensitive flexible boolean parser for configs/CLI/env ("true"/"false", "1"/"0", "yes"/"no", "on"/"off").
[[nodiscard]] constexpr Result<bool, ParseError> parse_bool(StringRef str) noexcept {
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0u};
    if (str.equals_ignore_ascii_case("true") || str == "1" ||
        str.equals_ignore_ascii_case("yes") || str.equals_ignore_ascii_case("on")) {
        return true;
    }
    if (str.equals_ignore_ascii_case("false") || str == "0" ||
        str.equals_ignore_ascii_case("no") || str.equals_ignore_ascii_case("off")) {
        return false;
    }
    return ParseError{ErrorCode::InvalidData, 0u};
}

namespace detail {

template <typename T>
inline constexpr bool IsParseSupported =
    IsNumericInt<T> || IsSame<T, f64> || IsSame<T, f32> || IsSame<T, bool> || IsSame<T, char> ||
    HasAdlKeelParse<T> || HasMemberKeelParse<T> || HasStaticParseResultParseError<T> ||
    HasStaticParseResultError<T>;

template <typename T>
[[nodiscard]] consteval bool parse_is_noexcept() noexcept {
    if constexpr (IsNumericInt<T> || IsSame<T, f64> || IsSame<T, f32> || IsSame<T, bool> || IsSame<T, char>) {
        return true;
    } else if constexpr (HasAdlKeelParse<T>) {
        return noexcept(keel_parse(detail::declval<StringRef>(), detail::declval<T&>()));
    } else if constexpr (HasMemberKeelParse<T>) {
        return noexcept(detail::declval<T&>().keel_parse(detail::declval<StringRef>()));
    } else if constexpr (HasStaticParseResultParseError<T>) {
        return noexcept(T::parse(detail::declval<StringRef>()));
    } else if constexpr (HasStaticParseResultError<T>) {
        return noexcept(T::parse(detail::declval<StringRef>()));
    } else {
        return false;
    }
}

} // namespace detail

// Open customization point for generic `keel::parse<T>(StringRef)`.
template <typename T>
struct ParseTraits {
    static_assert(!IsConst<T> && !IsReference<T>, "ParseTraits<T> requires an unqualified non-reference type");

    [[nodiscard]] static constexpr Result<T, ParseError> parse(StringRef str) noexcept(
        detail::parse_is_noexcept<T>()
    )
        requires(detail::IsParseSupported<T>)
    {
        if constexpr (detail::IsNumericInt<T>) {
            return parse_int<T>(str, 10);
        } else if constexpr (IsSame<T, f64>) {
            return parse_f64(str);
        } else if constexpr (IsSame<T, f32>) {
            return parse_f32(str);
        } else if constexpr (IsSame<T, bool>) {
            if (str == "true") return true;
            if (str == "false") return false;
            return ParseError{ErrorCode::InvalidData, 0u};
        } else if constexpr (IsSame<T, char>) {
            if (str.size() == 1u) return str[0];
            return ParseError{ErrorCode::InvalidData, str.empty() ? 0u : 1u};
        } else if constexpr (detail::HasAdlKeelParse<T>) {
            T out{};
            const ParseError err = keel_parse(str, out);
            if (err.is_err()) return err;
            return out;
        } else if constexpr (detail::HasMemberKeelParse<T>) {
            T out{};
            const ParseError err = out.keel_parse(str);
            if (err.is_err()) return err;
            return out;
        } else if constexpr (detail::HasStaticParseResultParseError<T>) {
            return T::parse(str);
        } else {
            auto res = T::parse(str);
            if (res.is_err()) return ParseError{res.error().code, 0u};
            return keel::move(*res);
        }
    }
};

template <typename T>
concept Parsable = (!IsConst<T>) && (!IsReference<T>) && requires(StringRef s) {
    { ParseTraits<T>::parse(s) } -> SameAs<Result<T, ParseError>>;
};

// Strict value parser consuming the entire `StringRef` (no implicit whitespace trimming, no exceptions).
template <Parsable T>
[[nodiscard]] constexpr Result<T, ParseError> parse(StringRef str)
    noexcept(noexcept(ParseTraits<T>::parse(str))) {
    return ParseTraits<T>::parse(str);
}

template <Parsable T>
[[nodiscard]] constexpr T parse_or(StringRef str, T fallback)
    noexcept(noexcept(ParseTraits<T>::parse(str)) && IsNothrowMoveConstructible<T>) {
    auto res = ParseTraits<T>::parse(str);
    if (res.is_ok()) return keel::move(*res);
    return keel::move(fallback);
}

template <Parsable T>
[[nodiscard]] constexpr bool try_parse(StringRef str, T& out)
    noexcept(noexcept(ParseTraits<T>::parse(str)) && noexcept(out = detail::declval<T&&>())) {
    auto res = ParseTraits<T>::parse(str);
    if (!res.is_ok()) return false;
    out = keel::move(*res);
    return true;
}

} // namespace keel
