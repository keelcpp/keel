#pragma once

#include "keel/optional.h"
#include "keel/ref.h"

namespace keel {

struct Utf8ByteRange {
    usize start = 0;
    usize end = 0;

    [[nodiscard]] constexpr usize len() const noexcept { return end - start; }
    [[nodiscard]] constexpr bool empty() const noexcept { return start == end; }
    [[nodiscard]] constexpr bool operator==(const Utf8ByteRange&) const noexcept = default;
};

inline constexpr u32 kReplacementChar = 0xFFFDu;

// Locale-independent, UB-free ASCII character classification and case folding.
[[nodiscard]] constexpr bool is_ascii_digit(char c) noexcept { return c >= '0' && c <= '9'; }
[[nodiscard]] constexpr bool is_ascii_hex_digit(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
[[nodiscard]] constexpr bool is_ascii_upper(char c) noexcept { return c >= 'A' && c <= 'Z'; }
[[nodiscard]] constexpr bool is_ascii_lower(char c) noexcept { return c >= 'a' && c <= 'z'; }
[[nodiscard]] constexpr bool is_ascii_alpha(char c) noexcept { return is_ascii_upper(c) || is_ascii_lower(c); }
[[nodiscard]] constexpr bool is_ascii_alnum(char c) noexcept { return is_ascii_alpha(c) || is_ascii_digit(c); }
[[nodiscard]] constexpr bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}
[[nodiscard]] constexpr bool is_ascii_blank(char c) noexcept { return c == ' ' || c == '\t'; }
[[nodiscard]] constexpr bool is_ascii_cntrl(char c) noexcept {
    const u8 uc = as<u8>(c);
    return uc < 0x20u || uc == 0x7Fu;
}
[[nodiscard]] constexpr bool is_ascii_print(char c) noexcept {
    const u8 uc = as<u8>(c);
    return uc >= 0x20u && uc <= 0x7Eu;
}
[[nodiscard]] constexpr bool is_ascii_graph(char c) noexcept {
    const u8 uc = as<u8>(c);
    return uc >= 0x21u && uc <= 0x7Eu;
}
[[nodiscard]] constexpr bool is_ascii_punct(char c) noexcept {
    return is_ascii_graph(c) && !is_ascii_alnum(c);
}
[[nodiscard]] constexpr char to_ascii_lower(char c) noexcept {
    return is_ascii_upper(c) ? as<char>(c + ('a' - 'A')) : c;
}
[[nodiscard]] constexpr char to_ascii_upper(char c) noexcept {
    return is_ascii_lower(c) ? as<char>(c - ('a' - 'A')) : c;
}

// Returns true if `str` is valid UTF-8 (no overlong encodings, surrogates, or out-of-range codepoints).
[[nodiscard]] bool utf8_validate(StringRef str) noexcept;

// Decodes the next UTF-8 codepoint starting at `byte_offset` and advances `byte_offset`.
// On invalid byte sequence, advances `byte_offset` by 1 and returns `kReplacementChar` (0xFFFD).
[[nodiscard]] u32 utf8_decode_next(StringRef str, usize& byte_offset) noexcept;

// Encodes `codepoint` into `out` and returns the number of bytes written (1..4), or 0 if `out.size()` is too small.
// Invalid codepoints (> 0x10FFFF or surrogates 0xD800..0xDFFF) are encoded as `kReplacementChar` (3 bytes).
[[nodiscard]] usize utf8_encode(u32 codepoint, MutStringRef out) noexcept;

// Returns the number of Unicode codepoints in `str`.
[[nodiscard]] usize utf8_codepoint_count(StringRef str) noexcept;

// Returns true if `b` is a UTF-8 lead byte (i.e. not a continuation byte 10xxxxxx).
[[nodiscard]] constexpr bool utf8_is_lead_byte(u8 b) noexcept { return (b & 0xC0u) != 0x80u; }

// Returns the byte index of the previous UTF-8 codepoint boundary before `index` (clamped to [0, str.size()]).
[[nodiscard]] usize utf8_prev_boundary(StringRef str, usize index) noexcept;

// Returns the byte index of the next UTF-8 codepoint boundary after `index` (clamped to [0, str.size()]).
[[nodiscard]] usize utf8_next_boundary(StringRef str, usize index) noexcept;

// Returns the byte index of the previous word boundary before `index` (for Ctrl+Left / Ctrl+Backspace).
[[nodiscard]] usize utf8_prev_word_boundary(StringRef str, usize index) noexcept;

// Returns the byte index of the next word boundary after `index` (for Ctrl+Right / Ctrl+Delete).
[[nodiscard]] usize utf8_next_word_boundary(StringRef str, usize index) noexcept;

// Computes the `[start, end)` byte range of the word or token at `index` (for double-click selection).
[[nodiscard]] Utf8ByteRange utf8_word_bounds_at(StringRef str, usize index) noexcept;

// Unicode case folding for ASCII, Latin-1 Supplement, and Cyrillic codepoints.
[[nodiscard]] constexpr u32 utf8_to_lower(u32 cp) noexcept {
    if (cp >= 'A' && cp <= 'Z') return cp + ('a' - 'A');
    if (cp >= 0x00C0u && cp <= 0x00DEu && cp != 0x00D7u) return cp + 0x20u; // Latin-1 Supplement
    if (cp >= 0x0410u && cp <= 0x042Fu) return cp + 0x20u;                  // Cyrillic А..Я -> а..я
    if (cp >= 0x0400u && cp <= 0x040Fu) return cp + 0x50u;                  // Cyrillic Ё, Є, І, Ї, Ў, etc.
    return cp;
}

[[nodiscard]] constexpr u32 utf8_to_upper(u32 cp) noexcept {
    if (cp >= 'a' && cp <= 'z') return cp - ('a' - 'A');
    if (cp >= 0x00E0u && cp <= 0x00FEu && cp != 0x00F7u) return cp - 0x20u; // Latin-1 Supplement
    if (cp >= 0x0430u && cp <= 0x044Fu) return cp - 0x20u;                  // Cyrillic а..я -> А..Я
    if (cp >= 0x0450u && cp <= 0x045Fu) return cp - 0x50u;                  // Cyrillic ё, є, і, ї, ў, etc.
    return cp;
}

// Finds the `[start, end)` byte range of the first UTF-8 case-insensitive occurrence of `needle` inside `haystack`.
[[nodiscard]] Optional<Utf8ByteRange> utf8_find_case_insensitive_range(
    StringRef haystack, StringRef needle) noexcept;

// Returns the starting byte offset of the first UTF-8 case-insensitive occurrence of `needle` inside `haystack`,
// or `kInvalidIndex` (`npos`) if not found.
[[nodiscard]] usize utf8_find_case_insensitive(StringRef haystack, StringRef needle) noexcept;

} // namespace keel
