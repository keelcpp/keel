#pragma once

#include "keel/arena.h"
#include "keel/number.h"
#include "keel/string.h"

namespace keel {

struct FormatArg {
    enum class Kind : u8 {
        Signed,
        Unsigned,
        Float,
        Double,
        Char,
        CString,
        StringRef,
        Pointer,
        Bool
    };

    Kind kind = Kind::Signed;
    union {
        i64 i_val;
        u64 u_val;
        f64 f_val;
        const char* cstr_val;
        const void* ptr_val;
    };
    usize str_len = 0;

    constexpr FormatArg(bool v) noexcept : kind(Kind::Bool), u_val(v ? 1 : 0) {}
    constexpr FormatArg(char v) noexcept : kind(Kind::Char), i_val(as<u8>(v)) {}
    constexpr FormatArg(signed char v) noexcept : kind(Kind::Signed), i_val(v) {} // keel-lint: ignore
    constexpr FormatArg(short v) noexcept : kind(Kind::Signed), i_val(v) {} // keel-lint: ignore
    constexpr FormatArg(int v) noexcept : kind(Kind::Signed), i_val(v) {} // keel-lint: ignore
    constexpr FormatArg(long v) noexcept : kind(Kind::Signed), i_val(v) {} // keel-lint: ignore
    constexpr FormatArg(long long v) noexcept : kind(Kind::Signed), i_val(v) {} // keel-lint: ignore

    constexpr FormatArg(unsigned char v) noexcept : kind(Kind::Unsigned), u_val(v) {} // keel-lint: ignore
    constexpr FormatArg(unsigned short v) noexcept : kind(Kind::Unsigned), u_val(v) {} // keel-lint: ignore
    constexpr FormatArg(unsigned int v) noexcept : kind(Kind::Unsigned), u_val(v) {} // keel-lint: ignore
    constexpr FormatArg(unsigned long v) noexcept : kind(Kind::Unsigned), u_val(v) {} // keel-lint: ignore
    constexpr FormatArg(unsigned long long v) noexcept : kind(Kind::Unsigned), u_val(v) {} // keel-lint: ignore

    constexpr FormatArg(float v) noexcept : kind(Kind::Float), f_val(as<f64>(v)) {} // keel-lint: ignore
    constexpr FormatArg(double v) noexcept : kind(Kind::Double), f_val(v) {} // keel-lint: ignore

    constexpr FormatArg(const char* s) noexcept : kind(Kind::CString), cstr_val(s ? s : "(null)") {}
    constexpr FormatArg(char* s) noexcept : kind(Kind::CString), cstr_val(s ? s : "(null)") {}
    constexpr FormatArg(StringRef s) noexcept : kind(Kind::StringRef), cstr_val(s.data()), str_len(s.size()) {}
    FormatArg(const String& s) noexcept : kind(Kind::StringRef), cstr_val(s.data()), str_len(s.size()) {}
    template <usize N>
    FormatArg(const SmallString<N>& s) noexcept
        : kind(Kind::StringRef), cstr_val(s.data()), str_len(s.size()) {}
    template <usize N>
    constexpr FormatArg(const FixedString<N>& s) noexcept
        : kind(Kind::StringRef), cstr_val(s.data()), str_len(s.size()) {}

    template <typename R>
        requires(!IsSame<RemoveCvRef<R>, FormatArg>) && (!IsSame<RemoveCvRef<R>, StringRef>) &&
                (!IsSame<RemoveCvRef<R>, String>) && (!IsSame<RemoveCvRef<R>, const char*>) &&
                (!IsSame<RemoveCvRef<R>, char*>) && requires(const R& r) {
                    { r.data() } -> detail::ConvertibleTo<const char*>;
                    { r.size() };
                }
    constexpr FormatArg(const R& range) noexcept
        : kind(Kind::StringRef), cstr_val(range.data()), str_len(as<usize>(range.size())) {}

    template <typename T>
        requires(!IsSame<RemoveCv<T>, char>)
    constexpr FormatArg(const T* p) noexcept : kind(Kind::Pointer), ptr_val(static_cast<const void*>(p)) {}
    constexpr FormatArg(decltype(nullptr)) noexcept : kind(Kind::Pointer), ptr_val(nullptr) {}
};

namespace detail {
struct FormatSink {
    void* ctx = nullptr;
    void (*append_fn)(void* ctx, const char* data, usize len) = nullptr;
    void (*push_char_fn)(void* ctx, char c) = nullptr;

    void append(StringRef sv) const {
        if (!sv.empty()) {
            append_fn(ctx, sv.data(), sv.size());
        }
    }

    void push_back(char c) const {
        push_char_fn(ctx, c);
    }
};

void vformat_sink(const FormatSink& sink, StringRef fmt, ArrayRef<FormatArg> args);
} // namespace detail

// Low-level type-erased printf/brace formatter (`%d`, `%u`, `%x`, `%X`, `%f`, `%.2f`, `%g`, `%s`, `%S`, `%c`, `%p`, `{}`).
// Note on `vformat_buf` / `format_buf` return types:
//   - `(char* buf, usize cap, ...)` writes directly into `buf[0..cap-1]` (UTF-8 boundary-safe, always
//     null-terminated when `cap > 0`, zero allocations / zero TLS scratch) and returns the written byte count `usize`.
//   - `(MutStringRef buf, ...)` wraps the `(char*, usize)` overload and returns `StringRef(buf.data(), len)`.
void vformat_into(String& out, StringRef fmt, ArrayRef<FormatArg> args);
[[nodiscard]] usize vformat_buf(char* buf, usize cap, StringRef fmt, ArrayRef<FormatArg> args) noexcept;
[[nodiscard]] inline StringRef vformat_buf(MutStringRef buf, StringRef fmt, ArrayRef<FormatArg> args) noexcept {
    const usize len = vformat_buf(buf.data(), buf.size(), fmt, args);
    return StringRef(buf.data(), len);
}
[[nodiscard]] StringRef vformat_arena(Arena& arena, StringRef fmt, ArrayRef<FormatArg> args);

template <typename... Args> void format_into(String& out, StringRef fmt, const Args&... args) {
    if constexpr (sizeof...(Args) == 0) {
        vformat_into(out, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vformat_into(out, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <typename... Args> [[nodiscard]] String format(StringRef fmt, const Args&... args) {
    String out;
    format_into(out, fmt, args...);
    return out;
}

template <typename... Args>
[[nodiscard]] String format_alloc(Allocator* alloc, StringRef fmt, const Args&... args) {
    String out(alloc);
    format_into(out, fmt, args...);
    return out;
}

template <typename... Args>
[[nodiscard]] usize format_buf(char* buf, usize cap, StringRef fmt, const Args&... args) noexcept {
    if constexpr (sizeof...(Args) == 0) {
        return vformat_buf(buf, cap, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        return vformat_buf(buf, cap, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <typename... Args>
[[nodiscard]] inline StringRef format_buf(MutStringRef buf, StringRef fmt, const Args&... args) noexcept {
    const usize len = format_buf(buf.data(), buf.size(), fmt, args...);
    return StringRef(buf.data(), len);
}

template <usize N, typename... Args>
void format_into(FixedString<N>& out, StringRef fmt, const Args&... args) noexcept {
    const usize cur = out.size();
    if (cur >= N - 1) return;
    const usize len = format_buf(out.inline_buffer() + cur, N - cur, fmt, args...);
    out.set_inline_size(cur + len);
}

template <usize N = 64, typename... Args>
[[nodiscard]] FixedString<N> format_fixed(StringRef fmt, const Args&... args) noexcept {
    FixedString<N> out;
    format_into(out, fmt, args...);
    return out;
}

template <typename... Args> [[nodiscard]] StringRef format_arena(Arena& arena, StringRef fmt, const Args&... args) {
    if constexpr (sizeof...(Args) == 0) {
        return vformat_arena(arena, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        return vformat_arena(arena, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <usize N>
void vformat_into(SmallString<N>& out, StringRef fmt, ArrayRef<FormatArg> args) {
    const detail::FormatSink sink{
        .ctx = &out,
        .append_fn = [](void* ctx, const char* data, usize len) {
            static_cast<SmallString<N>*>(ctx)->append(StringRef(data, len));
        },
        .push_char_fn = [](void* ctx, char c) {
            static_cast<SmallString<N>*>(ctx)->push_back(c);
        },
    };
    detail::vformat_sink(sink, fmt, args);
}

template <usize N, typename... Args>
void format_into(SmallString<N>& out, StringRef fmt, const Args&... args) {
    if constexpr (sizeof...(Args) == 0) {
        vformat_into(out, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vformat_into(out, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <usize N = 64, typename... Args>
[[nodiscard]] SmallString<N> format_small(StringRef fmt, const Args&... args) {
    SmallString<N> out;
    format_into(out, fmt, args...);
    return out;
}

void vprint(bool to_stderr, bool newline, StringRef fmt, ArrayRef<FormatArg> args) noexcept;

template <typename... Args> void print(StringRef fmt, const Args&... args) noexcept {
    if constexpr (sizeof...(Args) == 0) {
        vprint(false, false, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vprint(false, false, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <typename... Args> void println(StringRef fmt, const Args&... args) noexcept {
    if constexpr (sizeof...(Args) == 0) {
        vprint(false, true, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vprint(false, true, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <typename... Args> void eprint(StringRef fmt, const Args&... args) noexcept {
    if constexpr (sizeof...(Args) == 0) {
        vprint(true, false, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vprint(true, false, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

template <typename... Args> void eprintln(StringRef fmt, const Args&... args) noexcept {
    if constexpr (sizeof...(Args) == 0) {
        vprint(true, true, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        vprint(true, true, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

} // namespace keel
