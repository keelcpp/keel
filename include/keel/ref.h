#pragma once

#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/hash.h"
#include "keel/iter.h"
#include "keel/memory.h"

namespace keel {

namespace detail {
template <typename From, typename To>
concept ConvertibleTo = requires(From (*f)()) { static_cast<To>(f()); };

#if !defined(__clang__) && !defined(__GNUC__)
usize rt_cstr_len(const char* s) noexcept;
i32 rt_char_cmp(const char* a, const char* b, usize n) noexcept;
#endif

[[nodiscard]] constexpr usize cstr_len(const char* s) noexcept {
    if (!s) return 0;
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_strlen(s);
#else
    if (!__builtin_is_constant_evaluated()) {
        return rt_cstr_len(s);
    }
    usize n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    return n;
#endif
}

[[nodiscard]] constexpr i32 char_cmp(const char* a, const char* b, usize n) noexcept {
    if (n == 0) return 0;
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_memcmp(a, b, n));
#else
    if (!__builtin_is_constant_evaluated()) {
        return rt_char_cmp(a, b, n);
    }
    for (usize i = 0; i < n; ++i) {
        const u8 ca = as<u8>(a[i]);
        const u8 cb = as<u8>(b[i]);
        if (ca != cb) return (ca < cb) ? -1 : 1;
    }
    return 0;
#endif
}

[[nodiscard]] constexpr bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

[[nodiscard]] constexpr char to_ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? as<char>(c + ('a' - 'A')) : c;
}

[[nodiscard]] constexpr char to_ascii_upper(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? as<char>(c - ('a' - 'A')) : c;
}

// 256-bit stack lookup bitmap for O(N + |set|) character-set queries (`find_first_of`, `split_any`, `trim_chars`).
struct ByteSet256 {
    u64 words[4]{};

    constexpr ByteSet256() noexcept = default;
    constexpr ByteSet256(const char* chars, usize len) noexcept {
        for (usize i = 0; i < len; ++i) {
            const u8 b = as<u8>(chars[i]);
            words[b >> 6u] |= (u64{1u} << (b & 63u));
        }
    }

    [[nodiscard]] constexpr bool test(char c) const noexcept {
        const u8 b = as<u8>(c);
        return ((words[b >> 6u] >> (b & 63u)) & 1u) != 0u;
    }
};

} // namespace detail

struct StringSplit;
class StringSplitView;
class StringSplitAnyView;
class StringLinesView;
template <typename T> class KEEL_LIFETIME_POINTER ArrayRef;
template <typename T> class KEEL_LIFETIME_POINTER MutArrayRef;

class KEEL_LIFETIME_POINTER StringRef {
public:
    using ValueType = char;
    using Iterator = const char*;
    using ConstIterator = const char*;
    using value_type = char;
    using pointer = const char*;
    using const_pointer = const char*;
    using reference = char;
    using const_reference = char;
    using iterator = const char*;
    using const_iterator = const char*;
    using reverse_iterator = ReverseIterator<const char*>;
    using const_reverse_iterator = ReverseIterator<const char*>;
    using size_type = usize;
    using difference_type = isize;

    static constexpr usize npos = kInvalidIndex;
    static constexpr usize kMaxSize = kInvalidIndex;

    constexpr StringRef() noexcept = default;
    constexpr StringRef(decltype(nullptr)) noexcept : m_data(nullptr), m_size(0) {}
    constexpr StringRef(const char* cstr) noexcept : m_data(cstr), m_size(detail::cstr_len(cstr)) {}
    constexpr StringRef(const char* data, usize size) noexcept : m_data(data), m_size(size) {}

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, StringRef>) && (!IsSame<RemoveCvRef<R>, const char*>) &&
                (!IsSame<RemoveCvRef<R>, char*>) && (!detail::kIsStridedMdRef<RemoveCvRef<R>>) &&
                requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const char*>;
                    { r.size() };
                }
    constexpr StringRef(const R& range) noexcept
        : m_data(range.data()), m_size(as<usize>(range.size())) {}

    // Zero-header conversion to std::basic_string_view<char, ...>
    template <typename SV>
        requires(!IsSame<RemoveCvRef<SV>, StringRef>) && IsTriviallyCopyable<SV> &&
                requires(const char* d, usize n) {
                    typename SV::traits_type;
                    SV(d, n);
                }
    [[nodiscard]] constexpr operator SV() const noexcept {
        return SV(m_data, m_size);
    }

    [[nodiscard]] constexpr const char* data() const noexcept { return m_data; }
    [[nodiscard]] constexpr usize size() const noexcept { return m_size; }
    [[nodiscard]] constexpr usize length() const noexcept { return m_size; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_size == 0; }

    [[nodiscard]] constexpr const char* begin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const char* end() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr const char* cbegin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const char* cend() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr reverse_iterator rbegin() const noexcept { return reverse_iterator(end()); }
    [[nodiscard]] constexpr reverse_iterator rend() const noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    [[nodiscard]] constexpr char operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[i];
    }

    [[nodiscard]] constexpr char front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[0];
    }

    [[nodiscard]] constexpr char back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_size - 1];
    }

    constexpr void remove_prefix(usize n) noexcept {
        KEEL_BOUNDS_ASSERT(n <= m_size);
        m_data += n;
        m_size -= n;
    }

    constexpr void remove_suffix(usize n) noexcept {
        KEEL_BOUNDS_ASSERT(n <= m_size);
        m_size -= n;
    }

    constexpr bool consume_prefix(StringRef prefix) noexcept {
        if (!starts_with(prefix)) return false;
        remove_prefix(prefix.m_size);
        return true;
    }

    constexpr bool consume_prefix(char c) noexcept {
        if (!starts_with(c)) return false;
        remove_prefix(1);
        return true;
    }

    constexpr bool consume_suffix(StringRef suffix) noexcept {
        if (!ends_with(suffix)) return false;
        remove_suffix(suffix.m_size);
        return true;
    }

    constexpr bool consume_suffix(char c) noexcept {
        if (!ends_with(c)) return false;
        remove_suffix(1);
        return true;
    }

    [[nodiscard]] constexpr StringRef substr(usize offset, usize count = npos) const noexcept {
        KEEL_BOUNDS_ASSERT(offset <= m_size);
        const usize rem = m_size - offset;
        const usize len = (count > rem) ? rem : count;
        return StringRef(m_data + offset, len);
    }

    [[nodiscard]] constexpr StringRef slice(usize offset, usize count = npos) const noexcept {
        return substr(offset, count);
    }

    [[nodiscard]] constexpr bool starts_with(StringRef prefix) const noexcept {
        return m_size >= prefix.m_size && detail::char_cmp(m_data, prefix.m_data, prefix.m_size) == 0;
    }

    [[nodiscard]] constexpr bool starts_with(char c) const noexcept { return m_size > 0 && m_data[0] == c; }

    [[nodiscard]] constexpr bool ends_with(StringRef suffix) const noexcept {
        return m_size >= suffix.m_size &&
               detail::char_cmp(m_data + (m_size - suffix.m_size), suffix.m_data, suffix.m_size) == 0;
    }

    [[nodiscard]] constexpr bool ends_with(char c) const noexcept { return m_size > 0 && m_data[m_size - 1] == c; }

    [[nodiscard]] constexpr usize find(char c, usize from = 0) const noexcept {
        if (from >= m_size) return kInvalidIndex;
        if (!__builtin_is_constant_evaluated()) {
            const void* p = mem_chr(m_data + from, as<u8>(c), m_size - from);
            return p ? as<usize>(static_cast<const char*>(p) - m_data) : kInvalidIndex;
        }
        for (usize i = from; i < m_size; ++i) {
            if (m_data[i] == c) return i;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find(StringRef needle, usize from = 0) const noexcept {
        if (from > m_size) return kInvalidIndex;
        if (needle.m_size == 0) return from;
        if (needle.m_size > m_size - from) return kInvalidIndex;
        if (!__builtin_is_constant_evaluated()) {
            const usize off = mem_find(m_data + from, m_size - from, needle.m_data, needle.m_size);
            return (off == kInvalidIndex) ? kInvalidIndex : (from + off);
        }
        const usize limit = m_size - needle.m_size;
        const char first = needle.m_data[0];
        for (usize i = from; i <= limit; ++i) {
            if (m_data[i] == first && detail::char_cmp(m_data + i, needle.m_data, needle.m_size) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind(char c, usize from = npos) const noexcept {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        if (!__builtin_is_constant_evaluated()) {
            const void* p = mem_rchr(m_data, as<u8>(c), search_len);
            return p ? as<usize>(static_cast<const char*>(p) - m_data) : kInvalidIndex;
        }
        for (usize i = search_len; i > 0; --i) {
            if (m_data[i - 1] == c) return i - 1;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind(StringRef needle, usize from = npos) const noexcept {
        if (needle.m_size > m_size) return kInvalidIndex;
        const usize max_start = keel::min<usize>(from, m_size - needle.m_size);
        if (needle.m_size == 0) return max_start;
        if (!__builtin_is_constant_evaluated()) {
            return mem_rfind(m_data, max_start + needle.m_size, needle.m_data, needle.m_size);
        }
        for (usize i = max_start + 1; i > 0; --i) {
            const usize pos = i - 1;
            if (detail::char_cmp(m_data + pos, needle.m_data, needle.m_size) == 0) {
                return pos;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_first_of(char c, usize from = 0) const noexcept { return find(c, from); }

    [[nodiscard]] constexpr usize find_first_of(StringRef chars, usize from = 0) const noexcept {
        if (from >= m_size || chars.m_size == 0) return kInvalidIndex;
        if (chars.m_size == 1) return find(chars.m_data[0], from);
        const detail::ByteSet256 set(chars.m_data, chars.m_size);
        for (usize i = from; i < m_size; ++i) {
            if (set.test(m_data[i])) return i;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_first_not_of(char c, usize from = 0) const noexcept {
        for (usize i = from; i < m_size; ++i) {
            if (m_data[i] != c) return i;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_first_not_of(StringRef chars, usize from = 0) const noexcept {
        if (from >= m_size) return kInvalidIndex;
        if (chars.m_size == 0) return from;
        if (chars.m_size == 1) return find_first_not_of(chars.m_data[0], from);
        const detail::ByteSet256 set(chars.m_data, chars.m_size);
        for (usize i = from; i < m_size; ++i) {
            if (!set.test(m_data[i])) return i;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_last_of(char c, usize from = npos) const noexcept { return rfind(c, from); }

    [[nodiscard]] constexpr usize find_last_of(StringRef chars, usize from = npos) const noexcept {
        if (m_size == 0 || chars.m_size == 0) return kInvalidIndex;
        if (chars.m_size == 1) return rfind(chars.m_data[0], from);
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        const detail::ByteSet256 set(chars.m_data, chars.m_size);
        for (usize i = search_len; i > 0; --i) {
            if (set.test(m_data[i - 1])) return i - 1;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_last_not_of(char c, usize from = npos) const noexcept {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if (m_data[i - 1] != c) return i - 1;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find_last_not_of(StringRef chars, usize from = npos) const noexcept {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        if (chars.m_size == 0) return search_len - 1;
        if (chars.m_size == 1) return find_last_not_of(chars.m_data[0], from);
        const detail::ByteSet256 set(chars.m_data, chars.m_size);
        for (usize i = search_len; i > 0; --i) {
            if (!set.test(m_data[i - 1])) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize find_if(Pred&& pred, usize from = 0) const {
        for (usize i = from; i < m_size; ++i) {
            if (pred(m_data[i])) return i;
        }
        return kInvalidIndex;
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize rfind_if(Pred&& pred, usize from = npos) const {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if (pred(m_data[i - 1])) return i - 1;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr bool contains(char c) const noexcept { return find(c) != kInvalidIndex; }
    [[nodiscard]] constexpr bool contains(StringRef needle) const noexcept { return find(needle) != kInvalidIndex; }

    [[nodiscard]] constexpr StringRef trim_left() const noexcept {
        usize i = 0;
        while (i < m_size && detail::is_ascii_space(m_data[i])) ++i;
        return substr(i);
    }

    [[nodiscard]] constexpr StringRef trim_right() const noexcept {
        usize n = m_size;
        while (n > 0 && detail::is_ascii_space(m_data[n - 1])) --n;
        return substr(0, n);
    }

    [[nodiscard]] constexpr StringRef trim() const noexcept { return trim_left().trim_right(); }

    [[nodiscard]] constexpr StringRef trim_left_chars(StringRef chars) const noexcept {
        const usize pos = find_first_not_of(chars);
        return (pos == kInvalidIndex) ? StringRef(m_data + m_size, 0) : substr(pos);
    }

    [[nodiscard]] constexpr StringRef trim_right_chars(StringRef chars) const noexcept {
        const usize pos = find_last_not_of(chars);
        return (pos == kInvalidIndex) ? StringRef(m_data, 0) : substr(0, pos + 1);
    }

    [[nodiscard]] constexpr StringRef trim_chars(StringRef chars) const noexcept {
        return trim_left_chars(chars).trim_right_chars(chars);
    }

    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_left_if(Pred&& pred) const {
        usize i = 0;
        while (i < m_size && pred(m_data[i])) ++i;
        return substr(i);
    }

    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_right_if(Pred&& pred) const {
        usize n = m_size;
        while (n > 0 && pred(m_data[n - 1])) --n;
        return substr(0, n);
    }

    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_if(Pred&& pred) const {
        usize lo = 0;
        while (lo < m_size && pred(m_data[lo])) ++lo;
        usize hi = m_size;
        while (hi > lo && pred(m_data[hi - 1])) --hi;
        return substr(lo, hi - lo);
    }

    [[nodiscard]] constexpr StringSplit split_once(char delim) const noexcept;
    [[nodiscard]] constexpr StringSplit split_once(StringRef delim) const noexcept;
    [[nodiscard]] constexpr StringSplit rsplit_once(char delim) const noexcept;
    [[nodiscard]] constexpr StringSplit rsplit_once(StringRef delim) const noexcept;
    [[nodiscard]] constexpr StringSplitView split(char delim) const noexcept;
    [[nodiscard]] constexpr StringSplitView split(StringRef delim) const noexcept;
    [[nodiscard]] constexpr StringSplitAnyView split_any(StringRef delims, bool skip_empty = true) const noexcept;
    [[nodiscard]] constexpr StringLinesView lines() const noexcept;

    [[nodiscard]] constexpr bool equals_ignore_ascii_case(StringRef other) const noexcept {
        if (m_size != other.m_size) return false;
        for (usize i = 0; i < m_size; ++i) {
            if (detail::to_ascii_lower(m_data[i]) != detail::to_ascii_lower(other.m_data[i])) return false;
        }
        return true;
    }

    [[nodiscard]] constexpr bool starts_with_ignore_ascii_case(StringRef prefix) const noexcept {
        return m_size >= prefix.m_size && substr(0, prefix.m_size).equals_ignore_ascii_case(prefix);
    }

    [[nodiscard]] constexpr bool ends_with_ignore_ascii_case(StringRef suffix) const noexcept {
        return m_size >= suffix.m_size && substr(m_size - suffix.m_size, suffix.m_size).equals_ignore_ascii_case(suffix);
    }

    [[nodiscard]] constexpr usize find_ignore_ascii_case(StringRef needle, usize from = 0) const noexcept {
        if (from > m_size) return kInvalidIndex;
        if (needle.m_size == 0) return from;
        if (needle.m_size > m_size - from) return kInvalidIndex;
        const usize limit = m_size - needle.m_size;
        const char first = detail::to_ascii_lower(needle.m_data[0]);
        for (usize i = from; i <= limit; ++i) {
            if (detail::to_ascii_lower(m_data[i]) == first &&
                substr(i, needle.m_size).equals_ignore_ascii_case(needle)) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind_ignore_ascii_case(StringRef needle, usize from = npos) const noexcept {
        if (needle.m_size > m_size) return kInvalidIndex;
        const usize max_start = keel::min<usize>(from, m_size - needle.m_size);
        if (needle.m_size == 0) return max_start;
        const char first = detail::to_ascii_lower(needle.m_data[0]);
        for (usize i = max_start + 1; i > 0; --i) {
            const usize pos = i - 1;
            if (detail::to_ascii_lower(m_data[pos]) == first &&
                substr(pos, needle.m_size).equals_ignore_ascii_case(needle)) {
                return pos;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr bool contains_ignore_ascii_case(StringRef needle) const noexcept {
        return find_ignore_ascii_case(needle) != kInvalidIndex;
    }

    [[nodiscard]] constexpr i32 compare_ignore_ascii_case(StringRef other) const noexcept {
        const usize common = keel::min(m_size, other.m_size);
        for (usize i = 0; i < common; ++i) {
            const u8 ca = as<u8>(detail::to_ascii_lower(m_data[i]));
            const u8 cb = as<u8>(detail::to_ascii_lower(other.m_data[i]));
            if (ca != cb) return (ca < cb) ? -1 : 1;
        }
        return (m_size < other.m_size) ? -1 : ((m_size > other.m_size) ? 1 : 0);
    }

    [[nodiscard]] constexpr bool is_one_of(std::initializer_list<StringRef> options) const noexcept {
        for (StringRef opt : options) {
            if (*this == opt) return true;
        }
        return false;
    }

    [[nodiscard]] constexpr bool is_one_of(ArrayRef<StringRef> options) const noexcept;

    [[nodiscard]] constexpr bool is_one_of_ignore_ascii_case(std::initializer_list<StringRef> options) const noexcept {
        for (StringRef opt : options) {
            if (equals_ignore_ascii_case(opt)) return true;
        }
        return false;
    }

    [[nodiscard]] constexpr bool is_one_of_ignore_ascii_case(ArrayRef<StringRef> options) const noexcept;

    [[nodiscard]] constexpr i32 compare(StringRef other) const noexcept {
        const usize common = keel::min(m_size, other.m_size);
        const i32 cmp = detail::char_cmp(m_data, other.m_data, common);
        if (cmp != 0) return cmp;
        return (m_size < other.m_size) ? -1 : ((m_size > other.m_size) ? 1 : 0);
    }

    [[nodiscard]] friend constexpr bool operator==(StringRef a, StringRef b) noexcept {
        return a.m_size == b.m_size && detail::char_cmp(a.m_data, b.m_data, a.m_size) == 0;
    }

    [[nodiscard]] friend constexpr bool operator!=(StringRef a, StringRef b) noexcept { return !(a == b); }
    [[nodiscard]] friend constexpr bool operator<(StringRef a, StringRef b) noexcept { return a.compare(b) < 0; }
    [[nodiscard]] friend constexpr bool operator<=(StringRef a, StringRef b) noexcept { return a.compare(b) <= 0; }
    [[nodiscard]] friend constexpr bool operator>(StringRef a, StringRef b) noexcept { return a.compare(b) > 0; }
    [[nodiscard]] friend constexpr bool operator>=(StringRef a, StringRef b) noexcept { return a.compare(b) >= 0; }

private:
    const char* m_data = nullptr;
    usize m_size = 0;
};

struct StringSplit {
    StringRef first{};
    StringRef second{};
    bool found = false;
};

constexpr StringSplit StringRef::split_once(char delim) const noexcept {
    const usize pos = find(delim);
    if (pos == kInvalidIndex) return {*this, StringRef{}, false};
    return {substr(0, pos), substr(pos + 1), true};
}

constexpr StringSplit StringRef::split_once(StringRef delim) const noexcept {
    const usize pos = find(delim);
    if (pos == kInvalidIndex) return {*this, StringRef{}, false};
    return {substr(0, pos), substr(pos + delim.size()), true};
}

// Splits at the rightmost occurrence of `delim`; if not found, `first` is empty and `second` is `*this`.
constexpr StringSplit StringRef::rsplit_once(char delim) const noexcept {
    const usize pos = rfind(delim);
    if (pos == kInvalidIndex) return {StringRef{}, *this, false};
    return {substr(0, pos), substr(pos + 1), true};
}

constexpr StringSplit StringRef::rsplit_once(StringRef delim) const noexcept {
    const usize pos = rfind(delim);
    if (pos == kInvalidIndex) return {StringRef{}, *this, false};
    return {substr(0, pos), substr(pos + delim.size()), true};
}

// Zero-allocation lazy string splitter preserving empty segments between adjacent delimiters.
class StringSplitIterator {
public:
    using value_type = StringRef;
    using difference_type = isize;
    using reference = StringRef;
    using pointer = ArrowProxy<StringRef>;

    constexpr StringSplitIterator() noexcept = default;

    constexpr StringSplitIterator(StringRef str, char delim) noexcept
        : m_rest(str), m_has_next(true), m_done(false), m_is_char(true), m_ch(delim) {
        advance();
    }

    constexpr StringSplitIterator(StringRef str, StringRef delim) noexcept
        : m_rest(str), m_delim(delim), m_has_next(true), m_done(false), m_is_char(false) {
        advance();
    }

    [[nodiscard]] constexpr StringRef operator*() const noexcept { return m_cur; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{m_cur}; }

    constexpr StringSplitIterator& operator++() noexcept {
        advance();
        return *this;
    }

    constexpr StringSplitIterator operator++(i32) noexcept {
        StringSplitIterator tmp = *this;
        advance();
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const StringSplitIterator& other) const noexcept {
        if (m_done != other.m_done) return false;
        if (m_done) return true;
        return m_rest.data() == other.m_rest.data() && m_rest.size() == other.m_rest.size() &&
               m_cur.data() == other.m_cur.data() && m_cur.size() == other.m_cur.size() &&
               m_has_next == other.m_has_next;
    }

    [[nodiscard]] constexpr bool operator!=(const StringSplitIterator& other) const noexcept {
        return !(*this == other);
    }

private:
    constexpr void advance() noexcept {
        if (!m_has_next) {
            m_done = true;
            m_cur = StringRef{};
            return;
        }
        if (!m_is_char && m_delim.empty()) {
            m_cur = m_rest;
            m_rest = StringRef{};
            m_has_next = false;
            return;
        }
        const usize pos = m_is_char ? m_rest.find(m_ch) : m_rest.find(m_delim);
        if (pos == kInvalidIndex) {
            m_cur = m_rest;
            m_rest = StringRef{};
            m_has_next = false;
        } else {
            const usize step = m_is_char ? 1u : m_delim.size();
            m_cur = m_rest.substr(0, pos);
            m_rest = m_rest.substr(pos + step);
        }
    }

    StringRef m_rest{};
    StringRef m_delim{};
    StringRef m_cur{};
    bool m_has_next = false;
    bool m_done = true;
    bool m_is_char = false;
    char m_ch = '\0';
};

class StringSplitView {
public:
    using value_type = StringRef;
    using iterator = StringSplitIterator;
    using const_iterator = StringSplitIterator;

    constexpr StringSplitView(StringRef str, char delim) noexcept
        : m_str(str), m_is_char(true), m_ch(delim) {}
    constexpr StringSplitView(StringRef str, StringRef delim) noexcept
        : m_str(str), m_delim(delim), m_is_char(false) {}

    [[nodiscard]] constexpr StringSplitIterator begin() const noexcept {
        return m_is_char ? StringSplitIterator(m_str, m_ch) : StringSplitIterator(m_str, m_delim);
    }
    [[nodiscard]] constexpr StringSplitIterator end() const noexcept { return StringSplitIterator(); }
    [[nodiscard]] constexpr StringSplitIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] constexpr StringSplitIterator cend() const noexcept { return end(); }

private:
    StringRef m_str{};
    StringRef m_delim{};
    bool m_is_char = false;
    char m_ch = '\0';
};

// Zero-allocation lazy tokenizer over any character from `delims` (O(N + |delims|) via ByteSet256).
class StringSplitAnyIterator {
public:
    using value_type = StringRef;
    using difference_type = isize;
    using reference = StringRef;
    using pointer = ArrowProxy<StringRef>;

    constexpr StringSplitAnyIterator() noexcept = default;

    constexpr StringSplitAnyIterator(StringRef str, const detail::ByteSet256& set, bool skip_empty) noexcept
        : m_rest(str), m_set(set), m_skip_empty(skip_empty), m_has_next(true), m_done(false) {
        advance();
    }

    [[nodiscard]] constexpr StringRef operator*() const noexcept { return m_cur; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{m_cur}; }

    constexpr StringSplitAnyIterator& operator++() noexcept {
        advance();
        return *this;
    }

    constexpr StringSplitAnyIterator operator++(i32) noexcept {
        StringSplitAnyIterator tmp = *this;
        advance();
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const StringSplitAnyIterator& other) const noexcept {
        if (m_done != other.m_done) return false;
        if (m_done) return true;
        return m_rest.data() == other.m_rest.data() && m_rest.size() == other.m_rest.size() &&
               m_cur.data() == other.m_cur.data() && m_cur.size() == other.m_cur.size() &&
               m_has_next == other.m_has_next;
    }

    [[nodiscard]] constexpr bool operator!=(const StringSplitAnyIterator& other) const noexcept {
        return !(*this == other);
    }

private:
    constexpr void advance() noexcept {
        if (m_skip_empty) {
            usize i = 0;
            while (i < m_rest.size() && m_set.test(m_rest[i])) ++i;
            if (i >= m_rest.size()) {
                m_done = true;
                m_has_next = false;
                m_cur = StringRef{};
                return;
            }
            usize j = i + 1;
            while (j < m_rest.size() && !m_set.test(m_rest[j])) ++j;
            m_cur = m_rest.substr(i, j - i);
            m_rest = m_rest.substr(j);
            return;
        }

        if (!m_has_next) {
            m_done = true;
            m_cur = StringRef{};
            return;
        }
        usize j = 0;
        while (j < m_rest.size() && !m_set.test(m_rest[j])) ++j;
        if (j >= m_rest.size()) {
            m_cur = m_rest;
            m_rest = StringRef{};
            m_has_next = false;
        } else {
            m_cur = m_rest.substr(0, j);
            m_rest = m_rest.substr(j + 1);
        }
    }

    StringRef m_rest{};
    StringRef m_cur{};
    detail::ByteSet256 m_set{};
    bool m_skip_empty = true;
    bool m_has_next = false;
    bool m_done = true;
};

class StringSplitAnyView {
public:
    using value_type = StringRef;
    using iterator = StringSplitAnyIterator;
    using const_iterator = StringSplitAnyIterator;

    constexpr StringSplitAnyView(StringRef str, StringRef delims, bool skip_empty) noexcept
        : m_str(str), m_set(delims.data(), delims.size()), m_skip_empty(skip_empty) {}

    [[nodiscard]] constexpr StringSplitAnyIterator begin() const noexcept {
        return StringSplitAnyIterator(m_str, m_set, m_skip_empty);
    }
    [[nodiscard]] constexpr StringSplitAnyIterator end() const noexcept { return StringSplitAnyIterator(); }
    [[nodiscard]] constexpr StringSplitAnyIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] constexpr StringSplitAnyIterator cend() const noexcept { return end(); }

private:
    StringRef m_str{};
    detail::ByteSet256 m_set{};
    bool m_skip_empty = true;
};

// Zero-allocation lazy line iterator handling both `\n` and `\r\n` without trailing empty ghost line.
class StringLinesIterator {
public:
    using value_type = StringRef;
    using difference_type = isize;
    using reference = StringRef;
    using pointer = ArrowProxy<StringRef>;

    constexpr StringLinesIterator() noexcept = default;

    explicit constexpr StringLinesIterator(StringRef str) noexcept
        : m_rest(str), m_done(str.empty()) {
        if (!m_done) advance();
    }

    [[nodiscard]] constexpr StringRef operator*() const noexcept { return m_cur; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{m_cur}; }

    constexpr StringLinesIterator& operator++() noexcept {
        if (m_rest.empty()) {
            m_done = true;
            m_cur = StringRef{};
        } else {
            advance();
        }
        return *this;
    }

    constexpr StringLinesIterator operator++(i32) noexcept {
        StringLinesIterator tmp = *this;
        ++(*this);
        return tmp;
    }

    [[nodiscard]] constexpr bool operator==(const StringLinesIterator& other) const noexcept {
        if (m_done != other.m_done) return false;
        if (m_done) return true;
        return m_rest.data() == other.m_rest.data() && m_rest.size() == other.m_rest.size() &&
               m_cur.data() == other.m_cur.data() && m_cur.size() == other.m_cur.size();
    }

    [[nodiscard]] constexpr bool operator!=(const StringLinesIterator& other) const noexcept {
        return !(*this == other);
    }

private:
    constexpr void advance() noexcept {
        const usize nl = m_rest.find('\n');
        if (nl == kInvalidIndex) {
            m_cur = m_rest;
            if (m_cur.ends_with('\r')) m_cur.remove_suffix(1);
            m_rest = StringRef{};
        } else {
            m_cur = m_rest.substr(0, nl);
            if (m_cur.ends_with('\r')) m_cur.remove_suffix(1);
            m_rest = m_rest.substr(nl + 1);
        }
    }

    StringRef m_rest{};
    StringRef m_cur{};
    bool m_done = true;
};

class StringLinesView {
public:
    using value_type = StringRef;
    using iterator = StringLinesIterator;
    using const_iterator = StringLinesIterator;

    explicit constexpr StringLinesView(StringRef str) noexcept : m_str(str) {}

    [[nodiscard]] constexpr StringLinesIterator begin() const noexcept { return StringLinesIterator(m_str); }
    [[nodiscard]] constexpr StringLinesIterator end() const noexcept { return StringLinesIterator(); }
    [[nodiscard]] constexpr StringLinesIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] constexpr StringLinesIterator cend() const noexcept { return end(); }

private:
    StringRef m_str{};
};

constexpr StringSplitView StringRef::split(char delim) const noexcept { return StringSplitView(*this, delim); }
constexpr StringSplitView StringRef::split(StringRef delim) const noexcept { return StringSplitView(*this, delim); }
constexpr StringSplitAnyView StringRef::split_any(StringRef delims, bool skip_empty) const noexcept {
    return StringSplitAnyView(*this, delims, skip_empty);
}
constexpr StringLinesView StringRef::lines() const noexcept { return StringLinesView(*this); }

[[nodiscard]] constexpr u64 fnv1a64(StringRef s, u64 hash = kFnv1aOffsetBasis) noexcept {
    return fnv1a64_chars(s.data(), s.size(), hash);
}

template <typename H>
constexpr void keel_hash(H& h, StringRef s) noexcept {
    h.add_int(s.size());
    h.add_chars(s.data(), s.size());
}

template <> struct Hash<StringRef> {
    [[nodiscard]] u64 operator()(StringRef s) const noexcept {
        return hash_bytes(s.data(), s.size());
    }
};

template <typename T> class KEEL_LIFETIME_POINTER ArrayRef {
public:
    using ValueType = T;
    using Iterator = const T*;
    using ConstIterator = const T*;
    using value_type = T;
    using pointer = const T*;
    using const_pointer = const T*;
    using reference = const T&;
    using const_reference = const T&;
    using iterator = const T*;
    using const_iterator = const T*;
    using reverse_iterator = ReverseIterator<const T*>;
    using const_reverse_iterator = ReverseIterator<const T*>;
    using size_type = usize;
    using difference_type = isize;

    static constexpr usize npos = kInvalidIndex;

    constexpr ArrayRef() noexcept = default;
    constexpr ArrayRef(decltype(nullptr)) noexcept : m_data(nullptr), m_size(0) {}
    constexpr ArrayRef(const T* data, usize size) noexcept : m_data(data), m_size(size) {}
    constexpr ArrayRef(std::initializer_list<T> list KEEL_LIFETIMEBOUND) noexcept
        : m_data(list.begin()), m_size(list.size()) {}

    template <usize N> constexpr ArrayRef(const T (&arr)[N]) noexcept : m_data(arr), m_size(N) {}

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, ArrayRef<T>>) && (!detail::kIsStridedMdRef<RemoveCvRef<R>>) &&
                requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const T*>;
                    { r.size() };
                }
    constexpr ArrayRef(const R& range) noexcept
        : m_data(range.data()), m_size(as<usize>(range.size())) {}

    [[nodiscard]] constexpr const T* data() const noexcept { return m_data; }
    [[nodiscard]] constexpr usize size() const noexcept { return m_size; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_size == 0; }

    [[nodiscard]] constexpr const T* begin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const T* end() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr const T* cbegin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const T* cend() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr reverse_iterator rbegin() const noexcept { return reverse_iterator(end()); }
    [[nodiscard]] constexpr reverse_iterator rend() const noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    [[nodiscard]] constexpr const T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[i];
    }

    [[nodiscard]] constexpr const T& front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[0];
    }

    [[nodiscard]] constexpr const T& back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_size - 1];
    }

    [[nodiscard]] constexpr ArrayRef<T> slice(usize offset, usize count = StringRef::kMaxSize) const noexcept {
        KEEL_BOUNDS_ASSERT(offset <= m_size);
        const usize rem = m_size - offset;
        const usize len = (count > rem) ? rem : count;
        return ArrayRef<T>(m_data + offset, len);
    }

    [[nodiscard]] constexpr ArrayRef<T> first(usize count) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return ArrayRef<T>(m_data, count);
    }

    [[nodiscard]] constexpr ArrayRef<T> last(usize count) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return ArrayRef<T>(m_data + (m_size - count), count);
    }

    [[nodiscard]] constexpr ArrayRef<T> drop_front(usize count = 1) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return ArrayRef<T>(m_data + count, m_size - count);
    }

    [[nodiscard]] constexpr ArrayRef<T> drop_back(usize count = 1) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return ArrayRef<T>(m_data, m_size - count);
    }

    template <typename V>
    [[nodiscard]] constexpr usize find(const V& val, usize from = 0) const
        noexcept(noexcept(m_data[0] == val))
    {
        if (from >= m_size) return kInvalidIndex;
        if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T> && IsSame<RemoveCv<T>, RemoveCvRef<V>>) {
            if (!__builtin_is_constant_evaluated()) {
                u8 target_byte = 0;
                mem_copy(&target_byte, &val, 1);
                const void* p = mem_chr(m_data + from, target_byte, m_size - from);
                return p ? as<usize>(static_cast<const T*>(p) - m_data) : kInvalidIndex;
            }
        }
        for (usize i = from; i < m_size; ++i) {
            if (m_data[i] == val) return i;
        }
        return kInvalidIndex;
    }

    template <typename V>
    [[nodiscard]] constexpr usize rfind(const V& val, usize from = kInvalidIndex) const
        noexcept(noexcept(m_data[0] == val))
    {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T> && IsSame<RemoveCv<T>, RemoveCvRef<V>>) {
            if (!__builtin_is_constant_evaluated()) {
                u8 target_byte = 0;
                mem_copy(&target_byte, &val, 1);
                const void* p = mem_rchr(m_data, target_byte, search_len);
                return p ? as<usize>(static_cast<const T*>(p) - m_data) : kInvalidIndex;
            }
        }
        for (usize i = search_len; i > 0; --i) {
            if (m_data[i - 1] == val) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize find_if(Pred&& pred, usize from = 0) const {
        for (usize i = from; i < m_size; ++i) {
            if (pred(m_data[i])) return i;
        }
        return kInvalidIndex;
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize rfind_if(Pred&& pred, usize from = kInvalidIndex) const {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if (pred(m_data[i - 1])) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename V>
    [[nodiscard]] constexpr const T* find_ptr(const V& val, usize from = 0) const
        noexcept(noexcept(m_data[0] == val))
    {
        const usize idx = find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }

    template <typename Pred>
    [[nodiscard]] constexpr const T* find_if_ptr(Pred&& pred, usize from = 0) const {
        const usize idx = find_if(keel::forward<Pred>(pred), from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }

    template <typename V>
    [[nodiscard]] constexpr bool contains(const V& val) const noexcept(noexcept(m_data[0] == val)) {
        return find(val) != kInvalidIndex;
    }

    [[nodiscard]] constexpr bool starts_with(ArrayRef<T> prefix) const noexcept(noexcept(m_data[0] == prefix.m_data[0])) {
        return m_size >= prefix.m_size && first(prefix.m_size) == prefix;
    }

    [[nodiscard]] constexpr bool ends_with(ArrayRef<T> suffix) const noexcept(noexcept(m_data[0] == suffix.m_data[0])) {
        return m_size >= suffix.m_size && last(suffix.m_size) == suffix;
    }

    [[nodiscard]] constexpr usize find_slice(ArrayRef<T> needle, usize from = 0) const
        noexcept(noexcept(m_data[0] == needle.m_data[0]))
    {
        if (from > m_size) return kInvalidIndex;
        if (needle.m_size == 0) return from;
        if (needle.m_size > m_size - from) return kInvalidIndex;

        if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                const usize off = mem_find(m_data + from, m_size - from, needle.m_data, needle.m_size);
                return (off == kInvalidIndex) ? kInvalidIndex : (from + off);
            }
        } else if constexpr (IsBytewiseEqualityComparable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                const usize limit = m_size - needle.m_size;
                const T n_first = needle.m_data[0];
                const T n_last = needle.m_data[needle.m_size - 1];
                const usize byte_len = needle.m_size * sizeof(T);
                for (usize i = from; i <= limit; ++i) {
                    if (m_data[i] == n_first && m_data[i + needle.m_size - 1] == n_last &&
                        mem_eq(m_data + i, needle.m_data, byte_len)) {
                        return i;
                    }
                }
                return kInvalidIndex;
            }
        }

        const usize limit = m_size - needle.m_size;
        const T& n_first = needle.m_data[0];
        for (usize i = from; i <= limit; ++i) {
            if (m_data[i] == n_first) {
                bool ok = true;
                for (usize k = 1; k < needle.m_size; ++k) {
                    if (!(m_data[i + k] == needle.m_data[k])) {
                        ok = false;
                        break;
                    }
                }
                if (ok) return i;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind_slice(ArrayRef<T> needle, usize from = kInvalidIndex) const
        noexcept(noexcept(m_data[0] == needle.m_data[0]))
    {
        if (needle.m_size > m_size) return kInvalidIndex;
        const usize max_start = keel::min<usize>(from, m_size - needle.m_size);
        if (needle.m_size == 0) return max_start;

        if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                return mem_rfind(m_data, max_start + needle.m_size, needle.m_data, needle.m_size);
            }
        } else if constexpr (IsBytewiseEqualityComparable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                const T n_first = needle.m_data[0];
                const T n_last = needle.m_data[needle.m_size - 1];
                const usize byte_len = needle.m_size * sizeof(T);
                for (usize i = max_start + 1; i > 0; --i) {
                    const usize pos = i - 1;
                    if (m_data[pos] == n_first && m_data[pos + needle.m_size - 1] == n_last &&
                        mem_eq(m_data + pos, needle.m_data, byte_len)) {
                        return pos;
                    }
                }
                return kInvalidIndex;
            }
        }

        const T& n_first = needle.m_data[0];
        for (usize i = max_start + 1; i > 0; --i) {
            const usize pos = i - 1;
            if (m_data[pos] == n_first) {
                bool ok = true;
                for (usize k = 1; k < needle.m_size; ++k) {
                    if (!(m_data[pos + k] == needle.m_data[k])) {
                        ok = false;
                        break;
                    }
                }
                if (ok) return pos;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize size_bytes() const noexcept { return m_size * sizeof(T); }

    [[nodiscard]] ArrayRef<u8> as_bytes() const noexcept
        requires IsTriviallyCopyable<T>
    {
        return ArrayRef<u8>(reinterpret_cast<const u8*>(m_data), m_size * sizeof(T));
    }

    [[nodiscard]] friend constexpr bool operator==(ArrayRef a, ArrayRef b) noexcept
        requires requires(const T& x) {
            { x == x } -> detail::ConvertibleTo<bool>;
        }
    {
        if (a.m_size != b.m_size) return false;
        if constexpr (IsBytewiseEqualityComparable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                return mem_eq(a.m_data, b.m_data, a.m_size * sizeof(T));
            }
        }
        for (usize i = 0; i < a.m_size; ++i) {
            if (!(a.m_data[i] == b.m_data[i])) return false;
        }
        return true;
    }

    [[nodiscard]] friend constexpr bool operator!=(ArrayRef a, ArrayRef b) noexcept
        requires requires(const T& x) {
            { x == x } -> detail::ConvertibleTo<bool>;
        }
    {
        return !(a == b);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, ArrayRef a) noexcept
        requires Hashable<T, H>
    {
        h.add_int(a.size());
        if constexpr (IsSame<RemoveCv<T>, char>) {
            h.add_chars(a.m_data, a.m_size);
        } else if constexpr ((IsIntegral<RemoveCv<T>> && !IsSame<RemoveCv<T>, bool>) || IsEnum<RemoveCv<T>>) {
            if (is_constant_evaluated()) {
                for (usize i = 0; i < a.m_size; ++i) {
                    h.add(a.m_data[i]);
                }
            } else {
                h.add_bytes(a.m_data, a.m_size * sizeof(T));
            }
        } else {
            for (usize i = 0; i < a.m_size; ++i) {
                h.add(a.m_data[i]);
            }
        }
    }

private:
    const T* m_data = nullptr;
    usize m_size = 0;
};

constexpr bool StringRef::is_one_of(ArrayRef<StringRef> options) const noexcept {
    for (usize i = 0; i < options.size(); ++i) {
        if (*this == options[i]) return true;
    }
    return false;
}

constexpr bool StringRef::is_one_of_ignore_ascii_case(ArrayRef<StringRef> options) const noexcept {
    for (usize i = 0; i < options.size(); ++i) {
        if (equals_ignore_ascii_case(options[i])) return true;
    }
    return false;
}

namespace detail {

// Zero-overhead CRTP mixin sharing all read-only StringRef search, split, trim, and iterator operations
// across `String`, `SmallString<N>`, and `FixedString<N>` (preserves EBO and trivial copyability).
template <typename Derived> class StringReadMixin {
private:
    [[nodiscard]] constexpr const Derived& self() const noexcept { return static_cast<const Derived&>(*this); }
    [[nodiscard]] constexpr Derived& self_mut() noexcept { return static_cast<Derived&>(*this); }

public:
    using ValueType = char;
    using Iterator = char*;
    using ConstIterator = const char*;
    using value_type = char;
    using pointer = char*;
    using const_pointer = const char*;
    using reference = char&;
    using const_reference = char;
    using iterator = char*;
    using const_iterator = const char*;
    using reverse_iterator = ReverseIterator<char*>;
    using const_reverse_iterator = ReverseIterator<const char*>;
    using size_type = usize;
    using difference_type = isize;

    static constexpr usize npos = StringRef::npos;

    [[nodiscard]] constexpr const char* cbegin() const noexcept KEEL_LIFETIMEBOUND { return self().begin(); }
    [[nodiscard]] constexpr const char* cend() const noexcept KEEL_LIFETIMEBOUND { return self().end(); }
    [[nodiscard]] constexpr reverse_iterator rbegin() noexcept KEEL_LIFETIMEBOUND {
        return reverse_iterator(self_mut().end());
    }
    [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().end());
    }
    [[nodiscard]] constexpr reverse_iterator rend() noexcept KEEL_LIFETIMEBOUND {
        return reverse_iterator(self_mut().begin());
    }
    [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().begin());
    }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().end());
    }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().begin());
    }

    [[nodiscard]] constexpr StringRef substr(usize offset, usize count = StringRef::npos) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().substr(offset, count);
    }
    [[nodiscard]] constexpr StringRef slice(usize offset, usize count = StringRef::npos) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().substr(offset, count);
    }

    [[nodiscard]] constexpr bool starts_with(StringRef prefix) const noexcept { return self().as_ref().starts_with(prefix); }
    [[nodiscard]] constexpr bool starts_with(char c) const noexcept { return self().as_ref().starts_with(c); }
    [[nodiscard]] constexpr bool ends_with(StringRef suffix) const noexcept { return self().as_ref().ends_with(suffix); }
    [[nodiscard]] constexpr bool ends_with(char c) const noexcept { return self().as_ref().ends_with(c); }
    [[nodiscard]] constexpr bool contains(StringRef needle) const noexcept { return self().as_ref().contains(needle); }
    [[nodiscard]] constexpr bool contains(char c) const noexcept { return self().as_ref().contains(c); }

    [[nodiscard]] constexpr usize find(StringRef needle, usize from = 0) const noexcept {
        return self().as_ref().find(needle, from);
    }
    [[nodiscard]] constexpr usize find(char c, usize from = 0) const noexcept { return self().as_ref().find(c, from); }
    [[nodiscard]] constexpr usize rfind(StringRef needle, usize from = StringRef::npos) const noexcept {
        return self().as_ref().rfind(needle, from);
    }
    [[nodiscard]] constexpr usize rfind(char c, usize from = StringRef::npos) const noexcept {
        return self().as_ref().rfind(c, from);
    }

    [[nodiscard]] constexpr usize find_first_of(StringRef chars, usize from = 0) const noexcept {
        return self().as_ref().find_first_of(chars, from);
    }
    [[nodiscard]] constexpr usize find_first_of(char c, usize from = 0) const noexcept {
        return self().as_ref().find_first_of(c, from);
    }
    [[nodiscard]] constexpr usize find_first_not_of(StringRef chars, usize from = 0) const noexcept {
        return self().as_ref().find_first_not_of(chars, from);
    }
    [[nodiscard]] constexpr usize find_first_not_of(char c, usize from = 0) const noexcept {
        return self().as_ref().find_first_not_of(c, from);
    }
    [[nodiscard]] constexpr usize find_last_of(StringRef chars, usize from = StringRef::npos) const noexcept {
        return self().as_ref().find_last_of(chars, from);
    }
    [[nodiscard]] constexpr usize find_last_of(char c, usize from = StringRef::npos) const noexcept {
        return self().as_ref().find_last_of(c, from);
    }
    [[nodiscard]] constexpr usize find_last_not_of(StringRef chars, usize from = StringRef::npos) const noexcept {
        return self().as_ref().find_last_not_of(chars, from);
    }
    [[nodiscard]] constexpr usize find_last_not_of(char c, usize from = StringRef::npos) const noexcept {
        return self().as_ref().find_last_not_of(c, from);
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize find_if(Pred&& pred, usize from = 0) const {
        return self().as_ref().find_if(keel::forward<Pred>(pred), from);
    }
    template <typename Pred>
    [[nodiscard]] constexpr usize rfind_if(Pred&& pred, usize from = StringRef::npos) const {
        return self().as_ref().rfind_if(keel::forward<Pred>(pred), from);
    }

    [[nodiscard]] constexpr StringRef trim() const noexcept KEEL_LIFETIMEBOUND { return self().as_ref().trim(); }
    [[nodiscard]] constexpr StringRef trim_left() const noexcept KEEL_LIFETIMEBOUND { return self().as_ref().trim_left(); }
    [[nodiscard]] constexpr StringRef trim_right() const noexcept KEEL_LIFETIMEBOUND { return self().as_ref().trim_right(); }
    [[nodiscard]] constexpr StringRef trim_chars(StringRef chars) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_chars(chars);
    }
    [[nodiscard]] constexpr StringRef trim_left_chars(StringRef chars) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_left_chars(chars);
    }
    [[nodiscard]] constexpr StringRef trim_right_chars(StringRef chars) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_right_chars(chars);
    }
    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_if(Pred&& pred) const KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_if(keel::forward<Pred>(pred));
    }
    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_left_if(Pred&& pred) const KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_left_if(keel::forward<Pred>(pred));
    }
    template <typename Pred>
    [[nodiscard]] constexpr StringRef trim_right_if(Pred&& pred) const KEEL_LIFETIMEBOUND {
        return self().as_ref().trim_right_if(keel::forward<Pred>(pred));
    }

    [[nodiscard]] constexpr StringSplit split_once(char delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().split_once(delim);
    }
    [[nodiscard]] constexpr StringSplit split_once(StringRef delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().split_once(delim);
    }
    [[nodiscard]] constexpr StringSplit rsplit_once(char delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().rsplit_once(delim);
    }
    [[nodiscard]] constexpr StringSplit rsplit_once(StringRef delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().rsplit_once(delim);
    }
    [[nodiscard]] constexpr StringSplitView split(char delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().split(delim);
    }
    [[nodiscard]] constexpr StringSplitView split(StringRef delim) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().split(delim);
    }
    [[nodiscard]] constexpr StringSplitAnyView split_any(StringRef delims, bool skip_empty = true) const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().split_any(delims, skip_empty);
    }
    [[nodiscard]] constexpr StringLinesView lines() const noexcept KEEL_LIFETIMEBOUND {
        return self().as_ref().lines();
    }

    [[nodiscard]] constexpr bool equals_ignore_ascii_case(StringRef other) const noexcept {
        return self().as_ref().equals_ignore_ascii_case(other);
    }
    [[nodiscard]] constexpr bool starts_with_ignore_ascii_case(StringRef prefix) const noexcept {
        return self().as_ref().starts_with_ignore_ascii_case(prefix);
    }
    [[nodiscard]] constexpr bool ends_with_ignore_ascii_case(StringRef suffix) const noexcept {
        return self().as_ref().ends_with_ignore_ascii_case(suffix);
    }
    [[nodiscard]] constexpr usize find_ignore_ascii_case(StringRef needle, usize from = 0) const noexcept {
        return self().as_ref().find_ignore_ascii_case(needle, from);
    }
    [[nodiscard]] constexpr usize rfind_ignore_ascii_case(StringRef needle, usize from = StringRef::npos) const noexcept {
        return self().as_ref().rfind_ignore_ascii_case(needle, from);
    }
    [[nodiscard]] constexpr bool contains_ignore_ascii_case(StringRef needle) const noexcept {
        return self().as_ref().contains_ignore_ascii_case(needle);
    }
    [[nodiscard]] constexpr i32 compare_ignore_ascii_case(StringRef other) const noexcept {
        return self().as_ref().compare_ignore_ascii_case(other);
    }
    [[nodiscard]] constexpr i32 compare(StringRef other) const noexcept {
        return self().as_ref().compare(other);
    }
    [[nodiscard]] constexpr bool is_one_of(std::initializer_list<StringRef> options) const noexcept {
        return self().as_ref().is_one_of(options);
    }
    [[nodiscard]] constexpr bool is_one_of(ArrayRef<StringRef> options) const noexcept {
        return self().as_ref().is_one_of(options);
    }
    [[nodiscard]] constexpr bool is_one_of_ignore_ascii_case(std::initializer_list<StringRef> options) const noexcept {
        return self().as_ref().is_one_of_ignore_ascii_case(options);
    }
    [[nodiscard]] constexpr bool is_one_of_ignore_ascii_case(ArrayRef<StringRef> options) const noexcept {
        return self().as_ref().is_one_of_ignore_ascii_case(options);
    }
};

// Zero-overhead CRTP mixin sharing search, slice-matching, pointer-lookup, and reverse-iterator methods
// across `Array<T>`, `SmallArray<T, N>`, `FixedArray<T, N>`, and `ArenaArray<T>`.
template <typename Derived, typename T> class SpanReadMixin {
private:
    [[nodiscard]] constexpr const Derived& self() const noexcept { return static_cast<const Derived&>(*this); }
    [[nodiscard]] constexpr Derived& self_mut() noexcept { return static_cast<Derived&>(*this); }
    [[nodiscard]] constexpr ArrayRef<T> view() const noexcept { return ArrayRef<T>(self().data(), self().size()); }

public:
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

    [[nodiscard]] constexpr const T* cbegin() const noexcept KEEL_LIFETIMEBOUND { return self().data(); }
    [[nodiscard]] constexpr const T* cend() const noexcept KEEL_LIFETIMEBOUND { return self().data() + self().size(); }
    [[nodiscard]] constexpr reverse_iterator rbegin() noexcept KEEL_LIFETIMEBOUND {
        return reverse_iterator(self_mut().data() + self_mut().size());
    }
    [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().data() + self().size());
    }
    [[nodiscard]] constexpr reverse_iterator rend() noexcept KEEL_LIFETIMEBOUND {
        return reverse_iterator(self_mut().data());
    }
    [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().data());
    }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().data() + self().size());
    }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept KEEL_LIFETIMEBOUND {
        return const_reverse_iterator(self().data());
    }

    template <typename V>
    [[nodiscard]] constexpr usize find(const V& val, usize from = 0) const {
        return view().find(val, from);
    }

    template <typename V>
    [[nodiscard]] constexpr usize rfind(const V& val, usize from = kInvalidIndex) const {
        return view().rfind(val, from);
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize find_if(Pred&& pred, usize from = 0) const {
        return view().find_if(keel::forward<Pred>(pred), from);
    }

    template <typename Pred>
    [[nodiscard]] constexpr usize rfind_if(Pred&& pred, usize from = kInvalidIndex) const {
        return view().rfind_if(keel::forward<Pred>(pred), from);
    }

    template <typename V>
    [[nodiscard]] constexpr T* find_ptr(const V& val, usize from = 0) KEEL_LIFETIMEBOUND {
        const usize idx = view().find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (self_mut().data() + idx);
    }

    template <typename V>
    [[nodiscard]] constexpr const T* find_ptr(const V& val, usize from = 0) const KEEL_LIFETIMEBOUND {
        const usize idx = view().find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (self().data() + idx);
    }

    template <typename Pred>
    [[nodiscard]] constexpr T* find_if_ptr(Pred&& pred, usize from = 0) KEEL_LIFETIMEBOUND {
        const usize idx = view().find_if(keel::forward<Pred>(pred), from);
        return (idx == kInvalidIndex) ? nullptr : (self_mut().data() + idx);
    }

    template <typename Pred>
    [[nodiscard]] constexpr const T* find_if_ptr(Pred&& pred, usize from = 0) const KEEL_LIFETIMEBOUND {
        const usize idx = view().find_if(keel::forward<Pred>(pred), from);
        return (idx == kInvalidIndex) ? nullptr : (self().data() + idx);
    }

    template <typename V>
    [[nodiscard]] constexpr bool contains(const V& val) const {
        return view().contains(val);
    }

    [[nodiscard]] constexpr bool starts_with(ArrayRef<T> prefix) const { return view().starts_with(prefix); }
    [[nodiscard]] constexpr bool ends_with(ArrayRef<T> suffix) const { return view().ends_with(suffix); }

    [[nodiscard]] constexpr usize find_slice(ArrayRef<T> needle, usize from = 0) const {
        return view().find_slice(needle, from);
    }

    [[nodiscard]] constexpr usize rfind_slice(ArrayRef<T> needle, usize from = kInvalidIndex) const {
        return view().rfind_slice(needle, from);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Derived& c) noexcept
        requires Hashable<T, H>
    {
        keel_hash(h, ArrayRef<T>(c.data(), c.size()));
    }
};

} // namespace detail

template <typename T> class KEEL_LIFETIME_POINTER MutArrayRef {
public:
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

    constexpr MutArrayRef() noexcept = default;
    constexpr MutArrayRef(decltype(nullptr)) noexcept : m_data(nullptr), m_size(0) {}
    constexpr MutArrayRef(T* data, usize size) noexcept : m_data(data), m_size(size) {}

    template <usize N> constexpr MutArrayRef(T (&arr)[N]) noexcept : m_data(arr), m_size(N) {}

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, MutArrayRef<T>>) && (!detail::kIsStridedMdRef<RemoveCvRef<R>>) &&
                requires(R& r) {
                    { r.data() } -> detail::ConvertibleTo<T*>;
                    { r.size() };
                }
    constexpr MutArrayRef(R& range) noexcept
        : m_data(range.data()), m_size(as<usize>(range.size())) {}

    [[nodiscard]] constexpr operator ArrayRef<T>() const noexcept { return ArrayRef<T>(m_data, m_size); }
    [[nodiscard]] constexpr ArrayRef<T> as_ref() const noexcept { return ArrayRef<T>(m_data, m_size); }

    [[nodiscard]] constexpr T* data() const noexcept { return m_data; }
    [[nodiscard]] constexpr usize size() const noexcept { return m_size; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_size == 0; }

    [[nodiscard]] constexpr T* begin() const noexcept { return m_data; }
    [[nodiscard]] constexpr T* end() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr const T* cbegin() const noexcept { return m_data; }
    [[nodiscard]] constexpr const T* cend() const noexcept { return m_data + m_size; }
    [[nodiscard]] constexpr reverse_iterator rbegin() const noexcept { return reverse_iterator(end()); }
    [[nodiscard]] constexpr reverse_iterator rend() const noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    [[nodiscard]] constexpr T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[i];
    }

    [[nodiscard]] constexpr T& front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[0];
    }

    [[nodiscard]] constexpr T& back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_size - 1];
    }

    [[nodiscard]] constexpr MutArrayRef<T> slice(usize offset, usize count = StringRef::kMaxSize) const noexcept {
        KEEL_BOUNDS_ASSERT(offset <= m_size);
        const usize rem = m_size - offset;
        const usize len = (count > rem) ? rem : count;
        return MutArrayRef<T>(m_data + offset, len);
    }

    [[nodiscard]] constexpr MutArrayRef<T> first(usize count) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return MutArrayRef<T>(m_data, count);
    }

    [[nodiscard]] constexpr MutArrayRef<T> last(usize count) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return MutArrayRef<T>(m_data + (m_size - count), count);
    }

    [[nodiscard]] constexpr MutArrayRef<T> drop_front(usize count = 1) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return MutArrayRef<T>(m_data + count, m_size - count);
    }

    [[nodiscard]] constexpr MutArrayRef<T> drop_back(usize count = 1) const noexcept {
        KEEL_BOUNDS_ASSERT(count <= m_size);
        return MutArrayRef<T>(m_data, m_size - count);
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
    [[nodiscard]] constexpr T* find_ptr(const V& val, usize from = 0) const {
        const usize idx = as_ref().find(val, from);
        return (idx == kInvalidIndex) ? nullptr : (m_data + idx);
    }
    template <typename Pred>
    [[nodiscard]] constexpr T* find_if_ptr(Pred&& pred, usize from = 0) const {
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

    [[nodiscard]] constexpr usize size_bytes() const noexcept { return m_size * sizeof(T); }

    [[nodiscard]] ArrayRef<u8> as_bytes() const noexcept
        requires IsTriviallyCopyable<T>
    {
        return ArrayRef<u8>(reinterpret_cast<const u8*>(m_data), m_size * sizeof(T));
    }

    [[nodiscard]] MutArrayRef<u8> as_mut_bytes() const noexcept
        requires(IsTriviallyCopyable<T> && !IsConst<T>)
    {
        return MutArrayRef<u8>(reinterpret_cast<u8*>(m_data), m_size * sizeof(T));
    }

    [[nodiscard]] friend constexpr bool operator==(MutArrayRef a, MutArrayRef b) noexcept
        requires requires(const T& x) {
            { x == x } -> detail::ConvertibleTo<bool>;
        }
    {
        return a.as_ref() == b.as_ref();
    }

    [[nodiscard]] friend constexpr bool operator==(MutArrayRef a, ArrayRef<T> b) noexcept
        requires requires(const T& x) {
            { x == x } -> detail::ConvertibleTo<bool>;
        }
    {
        return a.as_ref() == b;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, MutArrayRef a) noexcept
        requires Hashable<T, H>
    {
        keel_hash(h, a.as_ref());
    }

private:
    T* m_data = nullptr;
    usize m_size = 0;
};

using MutStringRef = MutArrayRef<char>;
using ByteRef = ArrayRef<u8>;
using MutByteRef = MutArrayRef<u8>;

} // namespace keel
