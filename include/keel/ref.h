#pragma once

#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/hash.h"

namespace keel {

namespace detail {
template <typename From, typename To>
concept ConvertibleTo = requires(From (*f)()) { static_cast<To>(f()); };

template <typename>
inline constexpr bool kIsStridedMdRef = false;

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
} // namespace detail

struct StringSplit;
template <typename T> class ArrayRef;

class StringRef {
public:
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

    [[nodiscard]] constexpr StringRef substr(usize offset, usize count = npos) const noexcept {
        KEEL_BOUNDS_ASSERT(offset <= m_size);
        const usize rem = m_size - offset;
        const usize len = (count > rem) ? rem : count;
        return StringRef(m_data + offset, len);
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
        for (usize i = from; i < m_size; ++i) {
            if (m_data[i] == c) return i;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize find(StringRef needle, usize from = 0) const noexcept {
        if (from > m_size) return kInvalidIndex;
        if (needle.m_size == 0) return from;
        if (needle.m_size > m_size - from) return kInvalidIndex;
        const usize limit = m_size - needle.m_size;
        const char first = needle.m_data[0];
        for (usize i = from; i <= limit; ++i) {
            if (m_data[i] == first && detail::char_cmp(m_data + i, needle.m_data, needle.m_size) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind(char c) const noexcept {
        for (usize i = m_size; i > 0; --i) {
            if (m_data[i - 1] == c) return i - 1;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] constexpr usize rfind(StringRef needle) const noexcept {
        if (needle.m_size == 0) return m_size;
        if (needle.m_size > m_size) return kInvalidIndex;
        for (usize i = m_size - needle.m_size + 1; i > 0; --i) {
            const usize pos = i - 1;
            if (detail::char_cmp(m_data + pos, needle.m_data, needle.m_size) == 0) {
                return pos;
            }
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

    [[nodiscard]] constexpr StringSplit split_once(char delim) const noexcept;
    [[nodiscard]] constexpr StringSplit split_once(StringRef delim) const noexcept;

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

template <> struct Hash<StringRef> {
    [[nodiscard]] u64 operator()(StringRef s) const noexcept {
        return hash_bytes(s.data(), s.size());
    }
};

template <typename T> class ArrayRef {
public:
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

template <typename T> class MutArrayRef {
public:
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

    [[nodiscard]] constexpr T* data() const noexcept { return m_data; }
    [[nodiscard]] constexpr usize size() const noexcept { return m_size; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_size == 0; }

    [[nodiscard]] constexpr T* begin() const noexcept { return m_data; }
    [[nodiscard]] constexpr T* end() const noexcept { return m_data + m_size; }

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

private:
    T* m_data = nullptr;
    usize m_size = 0;
};

using MutStringRef = MutArrayRef<char>;
using ByteRef = ArrayRef<u8>;
using MutByteRef = MutArrayRef<u8>;

} // namespace keel
