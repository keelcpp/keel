#pragma once

#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

namespace detail {
[[nodiscard]] constexpr usize clamp_utf8_truncation(const char* s, usize total_len, usize max_bytes) noexcept {
    if (total_len <= max_bytes || max_bytes == 0) return keel::min(total_len, max_bytes);
    const u8 next_byte = as<u8>(s[max_bytes]);
    if ((next_byte & 0xC0u) != 0x80u) {
        return max_bytes;
    }
    for (usize back = 1; back <= 3 && back <= max_bytes; ++back) {
        const u8 c = as<u8>(s[max_bytes - back]);
        if ((c & 0xC0u) == 0x80u) {
            continue;
        }
        if (c >= 0xC2u && c <= 0xF4u) {
            const usize seq_len = (c < 0xE0u) ? 2u : ((c < 0xF0u) ? 3u : 4u);
            if (back < seq_len) {
                return max_bytes - back;
            }
        }
        break;
    }
    return max_bytes;
}
} // namespace detail

// Move-only UTF-8 string without SSO. Always null-terminated via c_str().
class String {
public:
    String() noexcept : m_alloc(default_allocator()) {}
    explicit String(Allocator* alloc) noexcept : m_alloc(alloc ? alloc : default_allocator()) {}

    explicit String(StringRef str, Allocator* alloc = nullptr)
        : m_alloc(alloc ? alloc : default_allocator()) {
        append(str);
    }

    explicit String(const char* cstr, Allocator* alloc = nullptr) : String(StringRef(cstr), alloc) {}

    [[nodiscard]] static String from(StringRef str, Allocator* alloc = nullptr) {
        return String(str, alloc);
    }

    [[nodiscard]] static String with_capacity(usize cap, Allocator* alloc = nullptr) {
        String s(alloc);
        s.reserve(cap);
        return s;
    }

    ~String() noexcept {
        if (m_data) {
            m_alloc->free_bytes(m_data, m_cap + 1, 1);
        }
    }

    String(const String&) = delete;
    String& operator=(const String&) = delete;

    String(String&& other) noexcept
        : m_data(other.m_data), m_size(other.m_size), m_cap(other.m_cap), m_alloc(other.m_alloc) {
        other.m_data = nullptr;
        other.m_size = 0;
        other.m_cap = 0;
    }

    String& operator=(String&& other) noexcept {
        if (this != &other) {
            if (m_data) m_alloc->free_bytes(m_data, m_cap + 1, 1);
            m_data = other.m_data;
            m_size = other.m_size;
            m_cap = other.m_cap;
            m_alloc = other.m_alloc;
            other.m_data = nullptr;
            other.m_size = 0;
            other.m_cap = 0;
        }
        return *this;
    }

    [[nodiscard]] String clone(Allocator* alloc = nullptr) const {
        return String::from(as_ref(), alloc ? alloc : m_alloc);
    }

    [[nodiscard]] operator StringRef() const noexcept KEEL_LIFETIMEBOUND { return StringRef(c_str(), m_size); }
    [[nodiscard]] StringRef as_ref() const noexcept KEEL_LIFETIMEBOUND { return StringRef(c_str(), m_size); }

    // Zero-header conversion to std::basic_string_view<char, ...>
    template <typename SV>
        requires(!IsSame<RemoveCvRef<SV>, String>) && (!IsSame<RemoveCvRef<SV>, StringRef>) &&
                IsTriviallyCopyable<SV> && requires(const char* d, usize n) {
                    typename SV::traits_type;
                    SV(d, n);
                }
    [[nodiscard]] operator SV() const noexcept KEEL_LIFETIMEBOUND {
        return SV(c_str(), m_size);
    }

    [[nodiscard]] const char* c_str() const noexcept KEEL_LIFETIMEBOUND { return m_data ? m_data : ""; }
    [[nodiscard]] char* data() noexcept KEEL_LIFETIMEBOUND { return m_data; }
    [[nodiscard]] const char* data() const noexcept KEEL_LIFETIMEBOUND { return c_str(); }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize length() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] char* begin() noexcept { return data(); }
    [[nodiscard]] const char* begin() const noexcept { return data(); }
    [[nodiscard]] char* end() noexcept { return data() + m_size; }
    [[nodiscard]] const char* end() const noexcept { return data() + m_size; }

    [[nodiscard]] char& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[i];
    }

    [[nodiscard]] char operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[i];
    }

    [[nodiscard]] char& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[0];
    }

    [[nodiscard]] char front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[0];
    }

    [[nodiscard]] char& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_size - 1];
    }

    [[nodiscard]] char back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_size - 1];
    }

    void reserve(usize min_cap) {
        if (min_cap <= m_cap) return;
        usize new_cap = (m_cap == 0) ? 15 : m_cap;
        while (new_cap < min_cap) {
            new_cap = new_cap * 2 + 1;
        }
        reallocate(new_cap);
    }

    void shrink_to_fit() {
        if (m_cap > m_size) {
            if (m_size == 0) {
                m_alloc->free_bytes(m_data, m_cap + 1, 1);
                m_data = nullptr;
                m_cap = 0;
            } else {
                reallocate(m_size);
            }
        }
    }

    void clear() noexcept {
        m_size = 0;
        if (m_data) m_data[0] = '\0';
    }

    void resize(usize new_size, char fill = '\0') {
        if (new_size > m_cap) {
            reserve(new_size);
        }
        if (new_size > m_size) {
            mem_set(m_data + m_size, as<u8>(fill), new_size - m_size);
        }
        m_size = new_size;
        if (m_data) m_data[m_size] = '\0';
    }

    void assign(StringRef str) {
        if (m_data && str.data() >= m_data && str.data() <= m_data + m_size) {
            const usize offset = as<usize>(str.data() - m_data);
            const usize n = str.size();
            if (n > 0 && offset > 0) {
                mem_move(m_data, m_data + offset, n);
            }
            m_size = n;
            m_data[m_size] = '\0';
            return;
        }
        clear();
        append(str);
    }

    void push_back(char c) {
        if (m_size == m_cap) [[unlikely]] {
            reserve(m_cap == 0 ? 15 : (m_cap * 2 + 1));
        }
        m_data[m_size++] = c;
        m_data[m_size] = '\0';
    }

    void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        m_data[m_size] = '\0';
    }

    void append(StringRef str) {
        const usize n = str.size();
        if (n == 0) return;
        const char* src = str.data();
        // Handle self-aliasing if str points inside m_data
        if (m_data && src >= m_data && src <= m_data + m_size) {
            const usize offset = as<usize>(src - m_data);
            reserve(m_size + n);
            mem_move(m_data + m_size, m_data + offset, n);
        } else {
            reserve(m_size + n);
            mem_copy(m_data + m_size, src, n);
        }
        m_size += n;
        m_data[m_size] = '\0';
    }

    void remove_at(usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        const usize tail = m_size - i - 1;
        if (tail > 0) {
            mem_move(m_data + i, m_data + i + 1, tail);
        }
        --m_size;
        m_data[m_size] = '\0';
    }

    void erase(usize i) noexcept { remove_at(i); }

    [[nodiscard]] StringRef substr(usize offset, usize count = StringRef::npos) const noexcept KEEL_LIFETIMEBOUND {
        return as_ref().substr(offset, count);
    }
    [[nodiscard]] bool starts_with(StringRef prefix) const noexcept { return as_ref().starts_with(prefix); }
    [[nodiscard]] bool starts_with(char c) const noexcept { return as_ref().starts_with(c); }
    [[nodiscard]] bool ends_with(StringRef suffix) const noexcept { return as_ref().ends_with(suffix); }
    [[nodiscard]] bool ends_with(char c) const noexcept { return as_ref().ends_with(c); }
    [[nodiscard]] bool contains(StringRef needle) const noexcept { return as_ref().contains(needle); }
    [[nodiscard]] bool contains(char c) const noexcept { return as_ref().contains(c); }
    [[nodiscard]] usize find(StringRef needle, usize from = 0) const noexcept { return as_ref().find(needle, from); }
    [[nodiscard]] usize find(char c, usize from = 0) const noexcept { return as_ref().find(c, from); }
    [[nodiscard]] usize rfind(StringRef needle) const noexcept { return as_ref().rfind(needle); }
    [[nodiscard]] usize rfind(char c) const noexcept { return as_ref().rfind(c); }
    [[nodiscard]] StringRef trim() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim(); }
    [[nodiscard]] StringRef trim_left() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_left(); }
    [[nodiscard]] StringRef trim_right() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_right(); }
    [[nodiscard]] bool equals_ignore_ascii_case(StringRef other) const noexcept {
        return as_ref().equals_ignore_ascii_case(other);
    }
    [[nodiscard]] bool starts_with_ignore_ascii_case(StringRef prefix) const noexcept {
        return as_ref().starts_with_ignore_ascii_case(prefix);
    }
    [[nodiscard]] bool ends_with_ignore_ascii_case(StringRef suffix) const noexcept {
        return as_ref().ends_with_ignore_ascii_case(suffix);
    }
    [[nodiscard]] usize find_ignore_ascii_case(StringRef needle, usize from = 0) const noexcept {
        return as_ref().find_ignore_ascii_case(needle, from);
    }
    [[nodiscard]] bool contains_ignore_ascii_case(StringRef needle) const noexcept {
        return as_ref().contains_ignore_ascii_case(needle);
    }
    [[nodiscard]] i32 compare_ignore_ascii_case(StringRef other) const noexcept {
        return as_ref().compare_ignore_ascii_case(other);
    }
    [[nodiscard]] bool is_one_of(std::initializer_list<StringRef> options) const noexcept {
        return as_ref().is_one_of(options);
    }
    [[nodiscard]] bool is_one_of(ArrayRef<StringRef> options) const noexcept {
        return as_ref().is_one_of(options);
    }
    [[nodiscard]] bool is_one_of_ignore_ascii_case(std::initializer_list<StringRef> options) const noexcept {
        return as_ref().is_one_of_ignore_ascii_case(options);
    }
    [[nodiscard]] bool is_one_of_ignore_ascii_case(ArrayRef<StringRef> options) const noexcept {
        return as_ref().is_one_of_ignore_ascii_case(options);
    }

    void to_ascii_lower_in_place() noexcept {
        for (usize i = 0; i < m_size; ++i) {
            m_data[i] = detail::to_ascii_lower(m_data[i]);
        }
    }

    void to_ascii_upper_in_place() noexcept {
        for (usize i = 0; i < m_size; ++i) {
            m_data[i] = detail::to_ascii_upper(m_data[i]);
        }
    }

    [[nodiscard]] friend bool operator==(const String& a, const String& b) noexcept {
        return a.as_ref() == b.as_ref();
    }
    [[nodiscard]] friend bool operator==(const String& a, StringRef b) noexcept { return a.as_ref() == b; }
    [[nodiscard]] friend bool operator==(StringRef a, const String& b) noexcept { return a == b.as_ref(); }
    [[nodiscard]] friend bool operator==(const String& a, const char* b) noexcept {
        return a.as_ref() == StringRef(b);
    }
    [[nodiscard]] friend bool operator!=(const String& a, const String& b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator!=(const String& a, StringRef b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator!=(const String& a, const char* b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator<(const String& a, const String& b) noexcept { return a.as_ref() < b.as_ref(); }
    [[nodiscard]] friend bool operator<=(const String& a, const String& b) noexcept { return a.as_ref() <= b.as_ref(); }
    [[nodiscard]] friend bool operator>(const String& a, const String& b) noexcept { return a.as_ref() > b.as_ref(); }
    [[nodiscard]] friend bool operator>=(const String& a, const String& b) noexcept { return a.as_ref() >= b.as_ref(); }

private:
    void reallocate(usize new_cap) {
        const usize old_bytes = (m_data != nullptr) ? (m_cap + 1) : 0;
        m_data = static_cast<char*>(m_alloc->realloc_bytes(m_data, old_bytes, new_cap + 1, 1));
        m_cap = new_cap;
        m_data[m_size] = '\0';
    }

    char* m_data = nullptr;
    usize m_size = 0;
    usize m_cap = 0;
    Allocator* m_alloc = nullptr;
};

template <> struct Hash<String> {
    [[nodiscard]] u64 operator()(const String& s) const noexcept { return Hash<StringRef>{}(s.as_ref()); }
    [[nodiscard]] u64 operator()(StringRef s) const noexcept { return Hash<StringRef>{}(s); }
    [[nodiscard]] u64 operator()(const char* s) const noexcept { return Hash<StringRef>{}(StringRef(s)); }
};

template <> struct Equal<String> {
    [[nodiscard]] bool operator()(const String& a, const String& b) const noexcept { return a.as_ref() == b.as_ref(); }
    [[nodiscard]] bool operator()(const String& a, StringRef b) const noexcept { return a.as_ref() == b; }
    [[nodiscard]] bool operator()(const String& a, const char* b) const noexcept {
        return a.as_ref() == StringRef(b);
    }
};

// Small-buffer optimized dynamic UTF-8 string: stores up to N - 1 chars (+ '\0') inline on the stack,
// and spills to Allocator when size >= N. Never stores a self-referential pointer (`m_heap == nullptr` when inline).
template <usize N = 64> class SmallString {
    static_assert(N > 1, "SmallString inline capacity N must be greater than 1");

public:
    SmallString() noexcept : m_heap(nullptr), m_size(0), m_cap(N - 1), m_alloc(default_allocator()) {
        m_inline[0] = '\0';
    }

    explicit SmallString(Allocator* alloc) noexcept
        : m_heap(nullptr), m_size(0), m_cap(N - 1), m_alloc(alloc ? alloc : default_allocator()) {
        m_inline[0] = '\0';
    }

    explicit SmallString(StringRef str, Allocator* alloc = nullptr)
        : m_heap(nullptr), m_size(0), m_cap(N - 1), m_alloc(alloc ? alloc : default_allocator()) {
        m_inline[0] = '\0';
        append(str);
    }

    explicit SmallString(const char* cstr, Allocator* alloc = nullptr) : SmallString(StringRef(cstr), alloc) {}

    [[nodiscard]] static SmallString from(StringRef str, Allocator* alloc = nullptr) {
        return SmallString(str, alloc);
    }

    [[nodiscard]] static SmallString with_capacity(usize cap, Allocator* alloc = nullptr) {
        SmallString s(alloc);
        s.reserve(cap);
        return s;
    }

    ~SmallString() noexcept {
        if (m_heap) {
            m_alloc->free_bytes(m_heap, m_cap + 1, 1);
        }
    }

    SmallString(const SmallString&) = delete;
    SmallString& operator=(const SmallString&) = delete;

    SmallString(SmallString&& other) noexcept : m_heap(nullptr), m_size(0), m_cap(N - 1), m_alloc(other.m_alloc) {
        move_from(other);
    }

    SmallString& operator=(SmallString&& other) noexcept {
        if (this != &other) {
            if (m_heap) {
                m_alloc->free_bytes(m_heap, m_cap + 1, 1);
                m_heap = nullptr;
                m_cap = N - 1;
            }
            m_alloc = other.m_alloc;
            move_from(other);
        }
        return *this;
    }

    [[nodiscard]] SmallString clone(Allocator* alloc = nullptr) const {
        return SmallString::from(as_ref(), alloc ? alloc : m_alloc);
    }

    [[nodiscard]] operator StringRef() const noexcept KEEL_LIFETIMEBOUND { return StringRef(c_str(), m_size); }
    [[nodiscard]] StringRef as_ref() const noexcept KEEL_LIFETIMEBOUND { return StringRef(c_str(), m_size); }

    // Zero-header conversion to std::basic_string_view<char, ...>
    template <typename SV>
        requires(!IsSame<RemoveCvRef<SV>, SmallString>) && (!IsSame<RemoveCvRef<SV>, StringRef>) &&
                IsTriviallyCopyable<SV> && requires(const char* d, usize n) {
                    typename SV::traits_type;
                    SV(d, n);
                }
    [[nodiscard]] operator SV() const noexcept KEEL_LIFETIMEBOUND {
        return SV(c_str(), m_size);
    }

    [[nodiscard]] const char* c_str() const noexcept KEEL_LIFETIMEBOUND { return m_heap ? m_heap : m_inline; }
    [[nodiscard]] char* data() noexcept KEEL_LIFETIMEBOUND { return m_heap ? m_heap : m_inline; }
    [[nodiscard]] const char* data() const noexcept KEEL_LIFETIMEBOUND { return m_heap ? m_heap : m_inline; }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize length() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] static constexpr usize inline_capacity() noexcept { return N - 1; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] bool is_inline() const noexcept { return m_heap == nullptr; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] char* begin() noexcept { return data(); }
    [[nodiscard]] const char* begin() const noexcept { return data(); }
    [[nodiscard]] char* end() noexcept { return data() + m_size; }
    [[nodiscard]] const char* end() const noexcept { return data() + m_size; }

    [[nodiscard]] char& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return data()[i];
    }

    [[nodiscard]] char operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return data()[i];
    }

    [[nodiscard]] char& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return data()[0];
    }

    [[nodiscard]] char front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return data()[0];
    }

    [[nodiscard]] char& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return data()[m_size - 1];
    }

    [[nodiscard]] char back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return data()[m_size - 1];
    }

    void reserve(usize min_cap) {
        if (min_cap <= m_cap) return;
        usize new_cap = m_cap;
        while (new_cap < min_cap) {
            new_cap = new_cap * 2 + 1;
        }
        reallocate(new_cap);
    }

    void shrink_to_fit() {
        if (is_inline()) return;
        if (m_size <= N - 1) {
            if (m_size > 0) {
                mem_copy(m_inline, m_heap, m_size);
            }
            m_inline[m_size] = '\0';
            m_alloc->free_bytes(m_heap, m_cap + 1, 1);
            m_heap = nullptr;
            m_cap = N - 1;
        } else if (m_cap > m_size) {
            reallocate(m_size);
        }
    }

    void clear() noexcept {
        m_size = 0;
        data()[0] = '\0';
    }

    void resize(usize new_size, char fill = '\0') {
        if (new_size > m_cap) {
            reserve(new_size);
        }
        char* cur = data();
        if (new_size > m_size) {
            mem_set(cur + m_size, as<u8>(fill), new_size - m_size);
        }
        m_size = new_size;
        cur[m_size] = '\0';
    }

    void assign(StringRef str) {
        const char* cur = data();
        if (str.data() >= cur && str.data() <= cur + m_size) {
            const usize offset = as<usize>(str.data() - cur);
            const usize n = str.size();
            if (n > 0 && offset > 0) {
                mem_move(data(), data() + offset, n);
            }
            m_size = n;
            data()[m_size] = '\0';
            return;
        }
        clear();
        append(str);
    }

    void push_back(char c) {
        if (m_size == m_cap) [[unlikely]] {
            reserve(m_cap * 2 + 1);
        }
        char* cur = data();
        cur[m_size++] = c;
        cur[m_size] = '\0';
    }

    void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        data()[m_size] = '\0';
    }

    void append(StringRef str) {
        const usize n = str.size();
        if (n == 0) return;
        const char* cur = data();
        const char* src = str.data();
        if (src >= cur && src <= cur + m_size) {
            const usize offset = as<usize>(src - cur);
            reserve(m_size + n);
            char* dst = data();
            mem_move(dst + m_size, dst + offset, n);
        } else {
            reserve(m_size + n);
            char* dst = data();
            mem_copy(dst + m_size, src, n);
        }
        m_size += n;
        data()[m_size] = '\0';
    }

    void remove_at(usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        char* cur = data();
        const usize tail = m_size - i - 1;
        if (tail > 0) {
            mem_move(cur + i, cur + i + 1, tail);
        }
        --m_size;
        cur[m_size] = '\0';
    }

    void erase(usize i) noexcept { remove_at(i); }

    [[nodiscard]] StringRef substr(usize offset, usize count = StringRef::npos) const noexcept KEEL_LIFETIMEBOUND {
        return as_ref().substr(offset, count);
    }
    [[nodiscard]] bool starts_with(StringRef prefix) const noexcept { return as_ref().starts_with(prefix); }
    [[nodiscard]] bool starts_with(char c) const noexcept { return as_ref().starts_with(c); }
    [[nodiscard]] bool ends_with(StringRef suffix) const noexcept { return as_ref().ends_with(suffix); }
    [[nodiscard]] bool ends_with(char c) const noexcept { return as_ref().ends_with(c); }
    [[nodiscard]] bool contains(StringRef needle) const noexcept { return as_ref().contains(needle); }
    [[nodiscard]] bool contains(char c) const noexcept { return as_ref().contains(c); }
    [[nodiscard]] usize find(StringRef needle, usize from = 0) const noexcept { return as_ref().find(needle, from); }
    [[nodiscard]] usize find(char c, usize from = 0) const noexcept { return as_ref().find(c, from); }
    [[nodiscard]] usize rfind(StringRef needle) const noexcept { return as_ref().rfind(needle); }
    [[nodiscard]] usize rfind(char c) const noexcept { return as_ref().rfind(c); }
    [[nodiscard]] StringRef trim() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim(); }
    [[nodiscard]] StringRef trim_left() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_left(); }
    [[nodiscard]] StringRef trim_right() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_right(); }
    [[nodiscard]] bool equals_ignore_ascii_case(StringRef other) const noexcept {
        return as_ref().equals_ignore_ascii_case(other);
    }
    [[nodiscard]] bool starts_with_ignore_ascii_case(StringRef prefix) const noexcept {
        return as_ref().starts_with_ignore_ascii_case(prefix);
    }
    [[nodiscard]] bool ends_with_ignore_ascii_case(StringRef suffix) const noexcept {
        return as_ref().ends_with_ignore_ascii_case(suffix);
    }
    [[nodiscard]] usize find_ignore_ascii_case(StringRef needle, usize from = 0) const noexcept {
        return as_ref().find_ignore_ascii_case(needle, from);
    }
    [[nodiscard]] bool contains_ignore_ascii_case(StringRef needle) const noexcept {
        return as_ref().contains_ignore_ascii_case(needle);
    }
    [[nodiscard]] i32 compare_ignore_ascii_case(StringRef other) const noexcept {
        return as_ref().compare_ignore_ascii_case(other);
    }
    [[nodiscard]] bool is_one_of(std::initializer_list<StringRef> options) const noexcept {
        return as_ref().is_one_of(options);
    }
    [[nodiscard]] bool is_one_of(ArrayRef<StringRef> options) const noexcept {
        return as_ref().is_one_of(options);
    }
    [[nodiscard]] bool is_one_of_ignore_ascii_case(std::initializer_list<StringRef> options) const noexcept {
        return as_ref().is_one_of_ignore_ascii_case(options);
    }
    [[nodiscard]] bool is_one_of_ignore_ascii_case(ArrayRef<StringRef> options) const noexcept {
        return as_ref().is_one_of_ignore_ascii_case(options);
    }

    void to_ascii_lower_in_place() noexcept {
        char* p = data();
        for (usize i = 0; i < m_size; ++i) {
            p[i] = detail::to_ascii_lower(p[i]);
        }
    }

    void to_ascii_upper_in_place() noexcept {
        char* p = data();
        for (usize i = 0; i < m_size; ++i) {
            p[i] = detail::to_ascii_upper(p[i]);
        }
    }

    [[nodiscard]] friend bool operator==(const SmallString& a, const SmallString& b) noexcept {
        return a.as_ref() == b.as_ref();
    }
    [[nodiscard]] friend bool operator==(const SmallString& a, StringRef b) noexcept { return a.as_ref() == b; }
    [[nodiscard]] friend bool operator==(StringRef a, const SmallString& b) noexcept { return a == b.as_ref(); }
    [[nodiscard]] friend bool operator==(const SmallString& a, const char* b) noexcept {
        return a.as_ref() == StringRef(b);
    }
    [[nodiscard]] friend bool operator!=(const SmallString& a, const SmallString& b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator!=(const SmallString& a, StringRef b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator!=(const SmallString& a, const char* b) noexcept { return !(a == b); }
    [[nodiscard]] friend bool operator<(const SmallString& a, const SmallString& b) noexcept {
        return a.as_ref() < b.as_ref();
    }
    [[nodiscard]] friend bool operator<=(const SmallString& a, const SmallString& b) noexcept {
        return a.as_ref() <= b.as_ref();
    }
    [[nodiscard]] friend bool operator>(const SmallString& a, const SmallString& b) noexcept {
        return a.as_ref() > b.as_ref();
    }
    [[nodiscard]] friend bool operator>=(const SmallString& a, const SmallString& b) noexcept {
        return a.as_ref() >= b.as_ref();
    }

private:
    void move_from(SmallString& other) noexcept {
        if (other.is_inline()) {
            m_heap = nullptr;
            m_cap = N - 1;
            m_size = other.m_size;
            if (m_size > 0) {
                mem_copy(m_inline, other.m_inline, m_size);
            }
            m_inline[m_size] = '\0';
            other.m_size = 0;
            other.m_inline[0] = '\0';
        } else {
            m_heap = other.m_heap;
            m_size = other.m_size;
            m_cap = other.m_cap;
            other.m_heap = nullptr;
            other.m_size = 0;
            other.m_cap = N - 1;
            other.m_inline[0] = '\0';
        }
    }

    void reallocate(usize new_cap) {
        if (m_heap) {
            m_heap = static_cast<char*>(m_alloc->realloc_bytes(m_heap, m_cap + 1, new_cap + 1, 1));
        } else {
            char* new_buf = static_cast<char*>(m_alloc->alloc_bytes(new_cap + 1, 1));
            if (m_size > 0) {
                mem_copy(new_buf, m_inline, m_size);
            }
            m_heap = new_buf;
        }
        m_cap = new_cap;
        m_heap[m_size] = '\0';
    }

    char* m_heap = nullptr;
    usize m_size = 0;
    usize m_cap = N - 1;
    Allocator* m_alloc = nullptr;
    char m_inline[N]{};
};

template <usize N> struct Hash<SmallString<N>> {
    [[nodiscard]] u64 operator()(const SmallString<N>& s) const noexcept { return Hash<StringRef>{}(s.as_ref()); }
    [[nodiscard]] u64 operator()(StringRef s) const noexcept { return Hash<StringRef>{}(s); }
    [[nodiscard]] u64 operator()(const char* s) const noexcept { return Hash<StringRef>{}(StringRef(s)); }
};

template <usize N> struct Equal<SmallString<N>> {
    [[nodiscard]] bool operator()(const SmallString<N>& a, const SmallString<N>& b) const noexcept {
        return a.as_ref() == b.as_ref();
    }
    [[nodiscard]] bool operator()(const SmallString<N>& a, StringRef b) const noexcept { return a.as_ref() == b; }
    [[nodiscard]] bool operator()(const SmallString<N>& a, const char* b) const noexcept { return a == b; }
};

// Pure stack-allocated fixed-capacity UTF-8 string (Rule of Zero, trivially copyable, zero heap allocations).
// Stores up to N - 1 bytes (+ '\0') directly inside `m_buf[N]`; truncating methods (`assign`/`append`) clamp safely
// at UTF-8 codepoint boundaries, while `try_assign`/`try_append`/`try_push_back` reject overflow explicitly.
template <usize N = 64> class FixedString {
    static_assert(N > 1, "FixedString buffer size N must be greater than 1");

public:
    constexpr FixedString() noexcept = default;

    constexpr FixedString(const char* cstr) noexcept { assign(StringRef(cstr)); }

    constexpr FixedString(const char* str, usize len) noexcept { assign(StringRef(str, len)); }

    constexpr FixedString(StringRef ref) noexcept { assign(ref); }

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, FixedString>) && (!IsSame<RemoveCvRef<R>, StringRef>) &&
                (!IsSame<RemoveCvRef<R>, const char*>) && (!IsSame<RemoveCvRef<R>, char*>) &&
                requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const char*>;
                    { r.size() };
                }
    constexpr FixedString(const R& range) noexcept {
        assign(StringRef(range.data(), as<usize>(range.size())));
    }

    [[nodiscard]] static constexpr FixedString from(StringRef ref) noexcept { return FixedString(ref); }

    constexpr FixedString& operator=(const char* cstr) noexcept {
        assign(StringRef(cstr));
        return *this;
    }

    constexpr FixedString& operator=(StringRef ref) noexcept {
        assign(ref);
        return *this;
    }

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, FixedString>) && (!IsSame<RemoveCvRef<R>, StringRef>) &&
                (!IsSame<RemoveCvRef<R>, const char*>) && (!IsSame<RemoveCvRef<R>, char*>) &&
                requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const char*>;
                    { r.size() };
                }
    constexpr FixedString& operator=(const R& range) noexcept {
        assign(StringRef(range.data(), as<usize>(range.size())));
        return *this;
    }

    constexpr void assign(StringRef ref) noexcept {
        const usize clamped = detail::clamp_utf8_truncation(ref.data(), ref.size(), N - 1);
        m_size = as<u32>(clamped);
        if (__builtin_is_constant_evaluated()) {
            for (u32 i = 0; i < m_size; ++i) {
                m_buf[i] = ref.data()[i];
            }
        } else if (m_size > 0) {
            mem_move(m_buf, ref.data(), as<usize>(m_size));
        }
        m_buf[m_size] = '\0';
    }

    constexpr void set(StringRef ref) noexcept { assign(ref); }

    [[nodiscard]] constexpr bool try_assign(StringRef ref) noexcept {
        if (ref.size() > N - 1) return false;
        assign(ref);
        return true;
    }

    constexpr void clear() noexcept {
        m_buf[0] = '\0';
        m_size = 0;
    }

    constexpr void push_back(char c) noexcept {
        if (as<usize>(m_size) < N - 1) {
            m_buf[m_size++] = c;
            m_buf[m_size] = '\0';
        }
    }

    [[nodiscard]] constexpr bool try_push_back(char c) noexcept {
        if (as<usize>(m_size) >= N - 1) return false;
        m_buf[m_size++] = c;
        m_buf[m_size] = '\0';
        return true;
    }

    constexpr void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        m_buf[m_size] = '\0';
    }

    constexpr void append(StringRef ref) noexcept {
        const usize avail = (N - 1) - as<usize>(m_size);
        const usize to_copy = detail::clamp_utf8_truncation(ref.data(), ref.size(), avail);
        if (to_copy == 0) return;
        if (__builtin_is_constant_evaluated()) {
            for (usize i = 0; i < to_copy; ++i) {
                m_buf[m_size + i] = ref.data()[i];
            }
        } else {
            mem_move(m_buf + m_size, ref.data(), to_copy);
        }
        m_size += as<u32>(to_copy);
        m_buf[m_size] = '\0';
    }

    [[nodiscard]] constexpr bool try_append(StringRef ref) noexcept {
        const usize avail = (N - 1) - as<usize>(m_size);
        if (ref.size() > avail) return false;
        append(ref);
        return true;
    }

    constexpr void resize(usize new_size, char fill = '\0') noexcept {
        const u32 target = as<u32>(keel::min<usize>(new_size, N - 1));
        if (target > m_size) {
            for (u32 i = m_size; i < target; ++i) {
                m_buf[i] = fill;
            }
        }
        m_size = target;
        m_buf[m_size] = '\0';
    }

    constexpr void remove_at(usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < as<usize>(m_size));
        const usize tail = as<usize>(m_size) - i - 1;
        if (__builtin_is_constant_evaluated()) {
            for (usize k = 0; k < tail; ++k) {
                m_buf[i + k] = m_buf[i + k + 1];
            }
        } else if (tail > 0) {
            mem_move(m_buf + i, m_buf + i + 1, tail);
        }
        --m_size;
        m_buf[m_size] = '\0';
    }

    constexpr void erase(usize i) noexcept { remove_at(i); }

    [[nodiscard]] constexpr char* inline_buffer() noexcept { return m_buf; }

    constexpr void set_inline_size(usize len) noexcept {
        const usize clamped = keel::min<usize>(len, N - 1);
        m_size = as<u32>(clamped);
        m_buf[m_size] = '\0';
    }

    [[nodiscard]] constexpr operator StringRef() const noexcept KEEL_LIFETIMEBOUND {
        return StringRef(m_buf, as<usize>(m_size));
    }

    [[nodiscard]] constexpr StringRef as_ref() const noexcept KEEL_LIFETIMEBOUND {
        return StringRef(m_buf, as<usize>(m_size));
    }

    // Zero-header conversion to std::basic_string_view<char, ...>
    template <typename SV>
        requires(!IsSame<RemoveCvRef<SV>, FixedString>) && (!IsSame<RemoveCvRef<SV>, StringRef>) &&
                IsTriviallyCopyable<SV> && requires(const char* d, usize n) {
                    typename SV::traits_type;
                    SV(d, n);
                }
    [[nodiscard]] constexpr operator SV() const noexcept KEEL_LIFETIMEBOUND {
        return SV(m_buf, as<usize>(m_size));
    }

    [[nodiscard]] constexpr const char* c_str() const noexcept KEEL_LIFETIMEBOUND { return m_buf; }
    [[nodiscard]] constexpr char* data() noexcept KEEL_LIFETIMEBOUND { return m_buf; }
    [[nodiscard]] constexpr const char* data() const noexcept KEEL_LIFETIMEBOUND { return m_buf; }
    [[nodiscard]] constexpr usize size() const noexcept { return as<usize>(m_size); }
    [[nodiscard]] constexpr usize length() const noexcept { return as<usize>(m_size); }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] constexpr bool full() const noexcept { return as<usize>(m_size) == N - 1; }
    [[nodiscard]] static constexpr usize capacity() noexcept { return N - 1; }
    [[nodiscard]] static constexpr usize max_size() noexcept { return N - 1; }
    [[nodiscard]] static constexpr usize buffer_size() noexcept { return N; }

    [[nodiscard]] constexpr char* begin() noexcept { return m_buf; }
    [[nodiscard]] constexpr const char* begin() const noexcept { return m_buf; }
    [[nodiscard]] constexpr char* end() noexcept { return m_buf + m_size; }
    [[nodiscard]] constexpr const char* end() const noexcept { return m_buf + m_size; }

    [[nodiscard]] constexpr char& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < as<usize>(m_size));
        return m_buf[i];
    }

    [[nodiscard]] constexpr char operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < as<usize>(m_size));
        return m_buf[i];
    }

    [[nodiscard]] constexpr char& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_buf[0];
    }

    [[nodiscard]] constexpr char front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_buf[0];
    }

    [[nodiscard]] constexpr char& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_buf[m_size - 1];
    }

    [[nodiscard]] constexpr char back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_buf[m_size - 1];
    }

    [[nodiscard]] constexpr StringRef substr(usize offset, usize count = StringRef::npos) const noexcept KEEL_LIFETIMEBOUND {
        return as_ref().substr(offset, count);
    }
    [[nodiscard]] constexpr bool starts_with(StringRef prefix) const noexcept { return as_ref().starts_with(prefix); }
    [[nodiscard]] constexpr bool starts_with(char c) const noexcept { return as_ref().starts_with(c); }
    [[nodiscard]] constexpr bool ends_with(StringRef suffix) const noexcept { return as_ref().ends_with(suffix); }
    [[nodiscard]] constexpr bool ends_with(char c) const noexcept { return as_ref().ends_with(c); }
    [[nodiscard]] constexpr bool contains(StringRef needle) const noexcept { return as_ref().contains(needle); }
    [[nodiscard]] constexpr bool contains(char c) const noexcept { return as_ref().contains(c); }
    [[nodiscard]] constexpr usize find(StringRef needle, usize from = 0) const noexcept {
        return as_ref().find(needle, from);
    }
    [[nodiscard]] constexpr usize find(char c, usize from = 0) const noexcept { return as_ref().find(c, from); }
    [[nodiscard]] constexpr usize rfind(StringRef needle) const noexcept { return as_ref().rfind(needle); }
    [[nodiscard]] constexpr usize rfind(char c) const noexcept { return as_ref().rfind(c); }
    [[nodiscard]] constexpr StringRef trim() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim(); }
    [[nodiscard]] constexpr StringRef trim_left() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_left(); }
    [[nodiscard]] constexpr StringRef trim_right() const noexcept KEEL_LIFETIMEBOUND { return as_ref().trim_right(); }

    [[nodiscard]] constexpr bool operator==(const FixedString& other) const noexcept {
        return as_ref() == other.as_ref();
    }
    [[nodiscard]] constexpr bool operator==(StringRef other) const noexcept { return as_ref() == other; }
    [[nodiscard]] constexpr bool operator==(const char* other) const noexcept {
        return other ? (as_ref() == StringRef(other)) : empty();
    }

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, FixedString>) && (!IsSame<RemoveCvRef<R>, StringRef>) &&
                (!IsSame<RemoveCvRef<R>, const char*>) && (!IsSame<RemoveCvRef<R>, char*>) &&
                requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const char*>;
                    { r.size() };
                }
    [[nodiscard]] constexpr bool operator==(const R& other) const noexcept {
        return as_ref() == StringRef(other.data(), as<usize>(other.size()));
    }

    [[nodiscard]] friend constexpr bool operator<(const FixedString& a, const FixedString& b) noexcept {
        return a.as_ref() < b.as_ref();
    }
    [[nodiscard]] friend constexpr bool operator<=(const FixedString& a, const FixedString& b) noexcept {
        return a.as_ref() <= b.as_ref();
    }
    [[nodiscard]] friend constexpr bool operator>(const FixedString& a, const FixedString& b) noexcept {
        return a.as_ref() > b.as_ref();
    }
    [[nodiscard]] friend constexpr bool operator>=(const FixedString& a, const FixedString& b) noexcept {
        return a.as_ref() >= b.as_ref();
    }

private:
    u32 m_size = 0;
    char m_buf[N]{};
};

static_assert(IsTriviallyCopyable<FixedString<64>>, "FixedString must remain trivially copyable (Rule of Zero)");

template <usize N> struct Hash<FixedString<N>> {
    [[nodiscard]] u64 operator()(const FixedString<N>& s) const noexcept { return Hash<StringRef>{}(s.as_ref()); }
    [[nodiscard]] u64 operator()(StringRef s) const noexcept { return Hash<StringRef>{}(s); }
    [[nodiscard]] u64 operator()(const char* s) const noexcept { return Hash<StringRef>{}(StringRef(s)); }
};

template <usize N> struct Equal<FixedString<N>> {
    [[nodiscard]] bool operator()(const FixedString<N>& a, const FixedString<N>& b) const noexcept {
        return a.as_ref() == b.as_ref();
    }
    [[nodiscard]] bool operator()(const FixedString<N>& a, StringRef b) const noexcept { return a.as_ref() == b; }
    [[nodiscard]] bool operator()(const FixedString<N>& a, const char* b) const noexcept { return a == b; }
};

class StringSink;

// Concept matching any mutable UTF-8 string storage (`String`, `SmallString<N>`, `FixedString<N>`, or `std::string`).
template <typename S>
concept WritableString =
    (!IsSame<RemoveCvRef<S>, StringSink>) && (!IsSame<RemoveCvRef<S>, StringRef>) && (!IsConst<RemoveReference<S>>) &&
    requires(S& s, const S& cs) {
        { cs.data() } -> detail::ConvertibleTo<const char*>;
        { cs.size() };
    } &&
    (requires(S& s, StringRef ref) { s.assign(ref); } ||
     requires(S& s, const char* d, usize n) { s.assign(d, n); });

// Non-owning mutable UTF-8 string view/writer binding `String&`, `SmallString<N>&`, `FixedString<N>&`,
// or external mutable strings (such as `std::string&`) with zero heap allocations.
class StringSink {
public:
    constexpr StringSink() noexcept = default;
    constexpr StringSink(decltype(nullptr)) noexcept {}

    template <WritableString S>
    explicit constexpr StringSink(S& str KEEL_LIFETIMEBOUND) noexcept
        : m_ctx(&str),
          m_view(+[](const void* p) noexcept -> StringRef {
              const auto& s = *static_cast<const S*>(p);
              return StringRef(s.data(), as<usize>(s.size()));
          }),
          m_assign(+[](void* p, StringRef ref) {
              auto& s = *static_cast<S*>(p);
              if constexpr (requires { s.assign(ref); }) {
                  s.assign(ref);
              } else {
                  const char* ptr = ref.data() ? ref.data() : "";
                  s.assign(ptr, ref.size());
              }
          }),
          m_max_size(resolve_max_size<RemoveCvRef<S>>()) {}

    [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_ctx != nullptr; }
    [[nodiscard]] constexpr bool valid() const noexcept { return m_ctx != nullptr; }

    [[nodiscard]] constexpr StringRef as_ref() const noexcept { return m_ctx ? m_view(m_ctx) : StringRef{}; }
    [[nodiscard]] constexpr const char* data() const noexcept { return as_ref().data(); }
    [[nodiscard]] constexpr usize size() const noexcept { return as_ref().size(); }
    [[nodiscard]] constexpr bool empty() const noexcept { return as_ref().empty(); }
    [[nodiscard]] constexpr usize max_size() const noexcept { return m_max_size; }

    void assign(StringRef ref) const {
        if (m_ctx) {
            m_assign(m_ctx, ref);
        }
    }

    void clear() const {
        if (m_ctx) {
            m_assign(m_ctx, StringRef("", 0));
        }
    }

private:
    template <typename S> [[nodiscard]] static constexpr usize resolve_max_size() noexcept {
        if constexpr (requires {
                          S::buffer_size();
                          S::max_size();
                      }) {
            return S::max_size();
        } else {
            return kInvalidIndex;
        }
    }

    void* m_ctx = nullptr;
    StringRef (*m_view)(const void*) noexcept = nullptr;
    void (*m_assign)(void*, StringRef) = nullptr;
    usize m_max_size = kInvalidIndex;
};

} // namespace keel
