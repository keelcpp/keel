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

} // namespace keel
