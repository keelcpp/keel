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

// Locale-independent ASCII case-insensitive string predicates and three-way ordering.
[[nodiscard]] constexpr bool ascii_equals_ignore_case(StringRef a, StringRef b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (usize i = 0u; i < a.size(); ++i) {
        if (to_ascii_lower(a[i]) != to_ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool ascii_starts_with_ignore_case(StringRef str, StringRef prefix) noexcept {
    return str.size() >= prefix.size() && ascii_equals_ignore_case(str.substr(0u, prefix.size()), prefix);
}

[[nodiscard]] constexpr bool ascii_ends_with_ignore_case(StringRef str, StringRef suffix) noexcept {
    return str.size() >= suffix.size() &&
           ascii_equals_ignore_case(str.substr(str.size() - suffix.size(), suffix.size()), suffix);
}

[[nodiscard]] constexpr i32 ascii_compare_ignore_case(StringRef a, StringRef b) noexcept {
    const usize n = (a.size() < b.size()) ? a.size() : b.size();
    for (usize i = 0u; i < n; ++i) {
        const u8 ca = as<u8>(to_ascii_lower(a[i]));
        const u8 cb = as<u8>(to_ascii_lower(b[i]));
        if (ca != cb) {
            return (ca < cb) ? -1 : 1;
        }
    }
    if (a.size() != b.size()) {
        return (a.size() < b.size()) ? -1 : 1;
    }
    return 0;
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

// Returns true if `b` / `c` is a UTF-8 continuation byte (10xxxxxx).
[[nodiscard]] constexpr bool utf8_is_cont_byte(u8 b) noexcept { return (b & 0xC0u) == 0x80u; }
[[nodiscard]] constexpr bool utf8_is_cont_byte(char c) noexcept { return utf8_is_cont_byte(as<u8>(c)); }

// Clamps `index` to `[0, str.size()]` and steps backward out of any UTF-8 continuation byte to a codepoint boundary.
[[nodiscard]] constexpr usize utf8_clamp_boundary(StringRef str, usize index) noexcept {
    usize p = (index < str.size()) ? index : str.size();
    while (p > 0u && p < str.size() && utf8_is_cont_byte(str[p])) {
        --p;
    }
    return p;
}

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

// Unicode case mapping for ASCII, Latin-1 Supplement, Latin Extended-A/B, Greek, and Cyrillic codepoints.
[[nodiscard]] constexpr u32 utf8_to_lower(u32 cp) noexcept {
    if (cp >= 'A' && cp <= 'Z') return cp + ('a' - 'A');
    if (cp < 0x00C0u) return cp;
    if (cp <= 0x00DEu) return (cp != 0x00D7u) ? (cp + 0x20u) : cp; // Latin-1 Supplement
    // Latin Extended-A (U+0100..U+017F)
    if (cp >= 0x0100u && cp <= 0x012Eu) return cp | 1u;
    if (cp == 0x0130u) return 'i'; // İ -> i
    if (cp >= 0x0132u && cp <= 0x0136u) return cp | 1u;
    if (cp >= 0x0139u && cp <= 0x0147u) return (cp & 1u) ? (cp + 1u) : cp;
    if (cp >= 0x014Au && cp <= 0x0176u) return cp | 1u;
    if (cp == 0x0178u) return 0x00FFu; // Ÿ -> ÿ
    if (cp >= 0x0179u && cp <= 0x017Du) return (cp & 1u) ? (cp + 1u) : cp;
    // Latin Extended-B alternating pairs (U+01CD..U+024F)
    if (cp >= 0x01CDu && cp <= 0x01DBu) return (cp & 1u) ? (cp + 1u) : cp;
    if (cp >= 0x01DEu && cp <= 0x01EEu) return cp | 1u;
    if (cp == 0x01F4u) return 0x01F5u;
    if (cp >= 0x01F8u && cp <= 0x021Eu) return cp | 1u;
    if (cp >= 0x0222u && cp <= 0x0232u) return cp | 1u;
    if (cp >= 0x0246u && cp <= 0x024Eu) return cp | 1u;
    // Greek and Coptic (U+0370..U+03FF)
    if (cp == 0x0386u) return 0x03ACu;
    if (cp >= 0x0388u && cp <= 0x038Au) return cp + 0x25u;
    if (cp == 0x038Cu) return 0x03CCu;
    if (cp >= 0x038Eu && cp <= 0x038Fu) return cp + 0x3Fu;
    if (cp >= 0x0391u && cp <= 0x03A1u) return cp + 0x20u;
    if (cp >= 0x03A3u && cp <= 0x03ABu) return cp + 0x20u;
    // Cyrillic (U+0400..U+04FF)
    if (cp >= 0x0400u && cp <= 0x040Fu) return cp + 0x50u;
    if (cp >= 0x0410u && cp <= 0x042Fu) return cp + 0x20u;
    if (cp >= 0x0460u && cp <= 0x0480u) return cp | 1u;
    if (cp >= 0x048Au && cp <= 0x04BEu) return cp | 1u;
    if (cp == 0x04C0u) return 0x04CFu;
    if (cp >= 0x04C1u && cp <= 0x04CDu) return (cp & 1u) ? (cp + 1u) : cp;
    if (cp >= 0x04D0u && cp <= 0x04FEu) return cp | 1u;
    return cp;
}

[[nodiscard]] constexpr u32 utf8_to_upper(u32 cp) noexcept {
    if (cp >= 'a' && cp <= 'z') return cp - ('a' - 'A');
    if (cp < 0x00E0u) return cp;
    if (cp <= 0x00FEu) return (cp != 0x00F7u) ? (cp - 0x20u) : cp; // Latin-1 Supplement
    if (cp == 0x00FFu) return 0x0178u;                             // ÿ -> Ÿ
    // Latin Extended-A (U+0100..U+017F)
    if (cp >= 0x0101u && cp <= 0x012Fu) return cp & ~1u;
    if (cp == 0x0131u) return 'I'; // ı -> I
    if (cp >= 0x0133u && cp <= 0x0137u) return cp & ~1u;
    if (cp >= 0x013Au && cp <= 0x0148u) return (cp & 1u) ? cp : (cp - 1u);
    if (cp >= 0x014Bu && cp <= 0x0177u) return cp & ~1u;
    if (cp >= 0x017Au && cp <= 0x017Eu) return (cp & 1u) ? cp : (cp - 1u);
    // Latin Extended-B alternating pairs (U+01CD..U+024F)
    if (cp >= 0x01CEu && cp <= 0x01DCu) return (cp & 1u) ? cp : (cp - 1u);
    if (cp >= 0x01DFu && cp <= 0x01EFu) return cp & ~1u;
    if (cp == 0x01F5u) return 0x01F4u;
    if (cp >= 0x01F9u && cp <= 0x021Fu) return cp & ~1u;
    if (cp >= 0x0223u && cp <= 0x0233u) return cp & ~1u;
    if (cp >= 0x0247u && cp <= 0x024Fu) return cp & ~1u;
    // Greek and Coptic (U+0370..U+03FF)
    if (cp == 0x03ACu) return 0x0386u;
    if (cp >= 0x03ADu && cp <= 0x03AFu) return cp - 0x25u;
    if (cp >= 0x03B1u && cp <= 0x03C1u) return cp - 0x20u;
    if (cp == 0x03C2u) return 0x03A3u; // ς -> Σ
    if (cp >= 0x03C3u && cp <= 0x03CBu) return cp - 0x20u;
    if (cp == 0x03CCu) return 0x038Cu;
    if (cp >= 0x03CDu && cp <= 0x03CEu) return cp - 0x3Fu;
    // Cyrillic (U+0400..U+04FF)
    if (cp >= 0x0430u && cp <= 0x044Fu) return cp - 0x20u;
    if (cp >= 0x0450u && cp <= 0x045Fu) return cp - 0x50u;
    if (cp >= 0x0461u && cp <= 0x0481u) return cp & ~1u;
    if (cp >= 0x048Bu && cp <= 0x04BFu) return cp & ~1u;
    if (cp >= 0x04C2u && cp <= 0x04CEu) return (cp & 1u) ? cp : (cp - 1u);
    if (cp == 0x04CFu) return 0x04C0u;
    if (cp >= 0x04D1u && cp <= 0x04FFu) return cp & ~1u;
    return cp;
}

// Finds the `[start, end)` byte range of the first UTF-8 case-insensitive occurrence of `needle` inside `haystack`
// starting at or after byte offset `from`.
[[nodiscard]] Optional<Utf8ByteRange> utf8_find_case_insensitive_range(
    StringRef haystack, StringRef needle, usize from = 0) noexcept;

// Returns the starting byte offset of the first UTF-8 case-insensitive occurrence of `needle` inside `haystack`
// starting at or after byte offset `from`, or `kInvalidIndex` (`npos`) if not found.
[[nodiscard]] usize utf8_find_case_insensitive(StringRef haystack, StringRef needle, usize from = 0) noexcept;

// Decoded UTF-8 codepoint together with its `[offset, offset + len)` byte span inside the source string.
struct Utf8CodepointSpan {
    usize offset = 0;
    usize len = 0;
    u32 codepoint = 0;

    [[nodiscard]] constexpr bool operator==(const Utf8CodepointSpan&) const noexcept = default;
};

// Zero-allocation lazy forward iterator over decoded UTF-8 codepoints (`u32`).
class Utf8CodepointIterator {
public:
    using value_type = u32;
    using difference_type = isize;
    using reference = u32;
    using pointer = ArrowProxy<u32>;

    constexpr Utf8CodepointIterator() noexcept = default;

    explicit Utf8CodepointIterator(StringRef str, usize pos = 0) noexcept : m_str(str), m_pos(pos) {
        advance();
    }

    [[nodiscard]] constexpr u32 operator*() const noexcept { return m_cp; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{m_cp}; }

    Utf8CodepointIterator& operator++() noexcept {
        advance();
        return *this;
    }

    Utf8CodepointIterator operator++(i32) noexcept {
        Utf8CodepointIterator tmp = *this;
        advance();
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const Utf8CodepointIterator& other) const noexcept {
        return m_cur_off == other.m_cur_off;
    }
    [[nodiscard]] constexpr bool operator!=(const Utf8CodepointIterator& other) const noexcept {
        return m_cur_off != other.m_cur_off;
    }

private:
    void advance() noexcept {
        if (m_pos >= m_str.size()) {
            m_cur_off = kInvalidIndex;
            m_cp = 0;
            return;
        }
        m_cur_off = m_pos;
        m_cp = utf8_decode_next(m_str, m_pos);
    }

    StringRef m_str{};
    usize m_pos = 0;
    usize m_cur_off = kInvalidIndex;
    u32 m_cp = 0;
};

class Utf8CodepointView {
public:
    using value_type = u32;
    using iterator = Utf8CodepointIterator;
    using const_iterator = Utf8CodepointIterator;

    explicit constexpr Utf8CodepointView(StringRef str) noexcept : m_str(str) {}

    [[nodiscard]] Utf8CodepointIterator begin() const noexcept { return Utf8CodepointIterator(m_str, 0); }
    [[nodiscard]] constexpr Utf8CodepointIterator end() const noexcept { return Utf8CodepointIterator(); }
    [[nodiscard]] Utf8CodepointIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] constexpr Utf8CodepointIterator cend() const noexcept { return end(); }

private:
    StringRef m_str{};
};

// Zero-allocation lazy forward iterator over `{offset, len, codepoint}` spans in a UTF-8 string.
class Utf8CodepointSpanIterator {
public:
    using value_type = Utf8CodepointSpan;
    using difference_type = isize;
    using reference = Utf8CodepointSpan;
    using pointer = ArrowProxy<Utf8CodepointSpan>;

    constexpr Utf8CodepointSpanIterator() noexcept = default;

    explicit Utf8CodepointSpanIterator(StringRef str, usize pos = 0) noexcept : m_str(str), m_pos(pos) {
        advance();
    }

    [[nodiscard]] constexpr Utf8CodepointSpan operator*() const noexcept { return m_cur; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{m_cur}; }

    Utf8CodepointSpanIterator& operator++() noexcept {
        advance();
        return *this;
    }

    Utf8CodepointSpanIterator operator++(i32) noexcept {
        Utf8CodepointSpanIterator tmp = *this;
        advance();
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const Utf8CodepointSpanIterator& other) const noexcept {
        return m_cur.offset == other.m_cur.offset;
    }
    [[nodiscard]] constexpr bool operator!=(const Utf8CodepointSpanIterator& other) const noexcept {
        return m_cur.offset != other.m_cur.offset;
    }

private:
    void advance() noexcept {
        if (m_pos >= m_str.size()) {
            m_cur = Utf8CodepointSpan{kInvalidIndex, 0, 0};
            return;
        }
        const usize start = m_pos;
        const u32 cp = utf8_decode_next(m_str, m_pos);
        m_cur = Utf8CodepointSpan{start, m_pos - start, cp};
    }

    StringRef m_str{};
    usize m_pos = 0;
    Utf8CodepointSpan m_cur{kInvalidIndex, 0, 0};
};

class Utf8CodepointSpanView {
public:
    using value_type = Utf8CodepointSpan;
    using iterator = Utf8CodepointSpanIterator;
    using const_iterator = Utf8CodepointSpanIterator;

    explicit constexpr Utf8CodepointSpanView(StringRef str) noexcept : m_str(str) {}

    [[nodiscard]] Utf8CodepointSpanIterator begin() const noexcept { return Utf8CodepointSpanIterator(m_str, 0); }
    [[nodiscard]] constexpr Utf8CodepointSpanIterator end() const noexcept { return Utf8CodepointSpanIterator(); }
    [[nodiscard]] Utf8CodepointSpanIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] constexpr Utf8CodepointSpanIterator cend() const noexcept { return end(); }

private:
    StringRef m_str{};
};

[[nodiscard]] constexpr Utf8CodepointView utf8_codepoints(StringRef str) noexcept { return Utf8CodepointView(str); }
[[nodiscard]] constexpr Utf8CodepointSpanView utf8_codepoint_spans(StringRef str) noexcept {
    return Utf8CodepointSpanView(str);
}

} // namespace keel
