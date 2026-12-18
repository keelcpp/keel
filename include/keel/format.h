#pragma once

#include "keel/arena.h"
#include "keel/number.h"
#include "keel/optional.h"
#include "keel/sink.h"
#include "keel/string.h"

namespace keel {

struct FormatArg;
class FormatWriter;

namespace detail {

template <typename T>
inline constexpr bool IsFormatCharArray = false;
template <usize N>
inline constexpr bool IsFormatCharArray<char[N]> = true;
template <usize N>
inline constexpr bool IsFormatCharArray<const char[N]> = true;

template <typename T>
concept IsFormatCharRange =
    (!IsPointer<T>) && (!IsArray<T>) && (!IsSame<T, FormatArg>) && (!IsSame<T, FormatWriter>) &&
    requires(const T& r) {
        { r.data() } -> ConvertibleTo<const char*>;
        { r.size() };
        requires IsIntegral<RemoveCvRef<decltype(r.size())>>;
    };

template <typename T>
concept HasAdlKeelFormat = requires(const FormatWriter& w, const T& v) {
    keel_format(w, v);
};

template <typename T>
concept HasMemberKeelFormat = requires(const FormatWriter& w, const T& v) {
    v.keel_format(w);
};

// Only accept noexcept trivially-copyable inline return types (e.g. `StringRef`, `FixedString<N>`),
// never heap-allocating `String` returns, so `to_fixed_string` and `format_buf` stay strictly zero-alloc.
template <typename T>
concept HasNoexceptInlineToString = requires(const T& v) {
    { v.to_string() } noexcept;
    requires IsTriviallyCopyable<RemoveCvRef<decltype(v.to_string())>>;
    requires requires(const RemoveCvRef<decltype(v.to_string())>& s) {
        { s.data() } -> ConvertibleTo<const char*>;
        { s.size() };
    };
};

template <typename T>
concept HasCustomFormat = HasAdlKeelFormat<T> || HasMemberKeelFormat<T> || HasNoexceptInlineToString<T>;

} // namespace detail

// Lightweight non-owning streaming text writer passed to ADL `keel_format(out, val)`
// and `FormatTraits<T>::write(out, val)` (0 virtual calls, 0 heap allocations).
class FormatWriter {
public:
    void* ctx = nullptr;
    void (*append_fn)(void* ctx, const char* data, usize len) = nullptr;
    void (*push_char_fn)(void* ctx, char c) = nullptr;

    void write(StringRef sv) const {
        if (!sv.empty()) {
            append_fn(ctx, sv.data(), sv.size());
        }
    }

    void append(StringRef sv) const { write(sv); }

    void write_cstr(const char* s) const {
        write(s ? StringRef(s) : StringRef("(null)"));
    }

    void put(char c) const {
        push_char_fn(ctx, c);
    }

    void push_back(char c) const { put(c); }

    void write_bool(bool v) const {
        write(v ? StringRef("true") : StringRef("false"));
    }

    void write_i64(i64 v, i32 base = 10, bool uppercase = false) const {
        char buf[68];
        const usize n = format_i64(v, base, uppercase, buf, sizeof(buf));
        write(StringRef(buf, n));
    }

    void write_u64(u64 v, i32 base = 10, bool uppercase = false) const {
        char buf[68];
        const usize n = format_u64(v, base, uppercase, buf, sizeof(buf));
        write(StringRef(buf, n));
    }

    void write_f64(f64 v) const {
        char buf[32];
        const usize n = format_f64(v, buf, sizeof(buf));
        write(StringRef(buf, n));
    }

    void write_f32(f32 v) const {
        char buf[32];
        const usize n = format_f32(v, buf, sizeof(buf));
        write(StringRef(buf, n));
    }

    void write_signed_f64(f64 v) const {
        char buf[32];
        const usize n = format_f64(v, buf, sizeof(buf));
        if (n > 0u && buf[0] != '-') {
            put('+');
        }
        write(StringRef(buf, n));
    }

    void write_signed_f32(f32 v) const {
        char buf[32];
        const usize n = format_f32(v, buf, sizeof(buf));
        if (n > 0u && buf[0] != '-') {
            put('+');
        }
        write(StringRef(buf, n));
    }

    template <typename T>
    void write_value(const T& val) const;

    template <typename... Args>
    void format(StringRef fmt, const Args&... args) const;
};

namespace detail {
using FormatSink = FormatWriter;
} // namespace detail

namespace detail {

template <typename T>
inline constexpr bool IsFormatSupported =
    IsSame<T, bool> || IsSame<T, char> || IsNumericInt<T> || IsFloatingPoint<T> ||
    IsSame<T, const char*> || IsSame<T, char*> || IsFormatCharArray<T> ||
    IsSame<T, StringRef> || IsFormatCharRange<T> || IsSame<T, decltype(nullptr)> ||
    IsPointer<T> || HasCustomFormat<T> || IsEnum<T>;

} // namespace detail

// Open customization point for formatting values directly into any `FormatWriter`.
template <typename T>
struct FormatTraits {
    static constexpr bool kIsPrimary = true;

    static void write(const FormatWriter& out, const T& val)
        requires(detail::IsFormatSupported<T>)
    {
        if constexpr (IsSame<T, bool>) {
            out.write_bool(val);
        } else if constexpr (IsSame<T, char>) {
            out.put(val);
        } else if constexpr (detail::IsNumericInt<T>) {
            if constexpr (IsSigned<T>) {
                out.write_i64(as<i64>(val));
            } else {
                out.write_u64(as<u64>(val));
            }
        } else if constexpr (IsSame<T, f32>) {
            out.write_f32(val);
        } else if constexpr (IsFloatingPoint<T>) {
            out.write_f64(as<f64>(val));
        } else if constexpr (IsSame<T, const char*> || IsSame<T, char*> || detail::IsFormatCharArray<T>) {
            out.write_cstr(val);
        } else if constexpr (IsSame<T, StringRef>) {
            out.write(val);
        } else if constexpr (detail::IsFormatCharRange<T>) {
            out.write(StringRef(val.data(), as<usize>(val.size())));
        } else if constexpr (IsSame<T, decltype(nullptr)>) {
            out.write("0x0");
        } else if constexpr (IsPointer<T>) {
            out.write("0x");
            out.write_u64(as<u64>(reinterpret_cast<usize>(static_cast<const void*>(val))), 16, false);
        } else if constexpr (detail::HasAdlKeelFormat<T>) {
            keel_format(out, val);
        } else if constexpr (detail::HasMemberKeelFormat<T>) {
            val.keel_format(out);
        } else if constexpr (detail::HasNoexceptInlineToString<T>) {
            const auto s = val.to_string();
            out.write(StringRef(s.data(), as<usize>(s.size())));
        } else {
            using U = UnderlyingType<T>;
            FormatTraits<U>::write(out, to_underlying(val));
        }
    }
};

template <typename T>
concept Formattable = requires(const FormatWriter& w, const RemoveCvRef<T>& v) {
    FormatTraits<RemoveCvRef<T>>::write(w, v);
};

template <typename T>
inline void FormatWriter::write_value(const T& val) const {
    static_assert(Formattable<T>, "Type is not Formattable (define keel_format(out, val) or FormatTraits<T>)");
    FormatTraits<RemoveCvRef<T>>::write(*this, val);
}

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
        Bool,
        Custom
    };

    Kind kind = Kind::Signed;
    union {
        i64 i_val;
        u64 u_val;
        f64 f_val;
        const char* cstr_val;
        const void* ptr_val;
    };
    union {
        usize str_len = 0;
        void (*custom_fn)(const FormatWriter&, const void*);
    };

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
    constexpr FormatArg(long double v) noexcept : kind(Kind::Double), f_val(as<f64>(v)) {} // keel-lint: ignore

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
                (!IsSame<RemoveCvRef<R>, char*>) && detail::IsFormatCharRange<RemoveCvRef<R>>
    constexpr FormatArg(const R& range) noexcept
        : kind(Kind::StringRef), cstr_val(range.data()), str_len(as<usize>(range.size())) {}

    template <typename T>
        requires(!IsSame<RemoveCv<T>, char>)
    constexpr FormatArg(const T* p) noexcept : kind(Kind::Pointer), ptr_val(static_cast<const void*>(p)) {}
    constexpr FormatArg(decltype(nullptr)) noexcept : kind(Kind::Pointer), ptr_val(nullptr) {}

    template <typename E>
        requires(IsEnum<RemoveCvRef<E>> && !detail::HasCustomFormat<RemoveCvRef<E>>)
    constexpr FormatArg(E e) noexcept : FormatArg(to_underlying(e)) {}

    template <typename T>
        requires(!IsSame<RemoveCvRef<T>, FormatArg>) && (!IsArithmetic<RemoveCvRef<T>>) &&
                (!IsPointer<RemoveCvRef<T>>) && (!IsArray<RemoveCvRef<T>>) &&
                (!IsSame<RemoveCvRef<T>, decltype(nullptr)>) &&
                (!detail::IsFormatCharRange<RemoveCvRef<T>>) && detail::HasCustomFormat<RemoveCvRef<T>>
    constexpr FormatArg(const T& val KEEL_LIFETIMEBOUND) noexcept
        : kind(Kind::Custom),
          ptr_val(static_cast<const void*>(&val)),
          custom_fn(+[](const FormatWriter& w, const void* p) {
              FormatTraits<RemoveCvRef<T>>::write(w, *static_cast<const RemoveCvRef<T>*>(p));
          }) {}
};

static_assert(sizeof(void*) < 8u || sizeof(FormatArg) == 24u, "FormatArg must remain compact (24 bytes on 64-bit)");

namespace detail {
void vformat_sink(const FormatSink& sink, StringRef fmt, ArrayRef<FormatArg> args);
[[nodiscard]] usize format_custom_buf(
    char* buf,
    usize cap,
    void (*fn)(const FormatWriter&, const void*),
    const void* ctx,
    bool* out_overflowed = nullptr
) noexcept;
[[nodiscard]] StringRef format_custom_arena(
    Arena& arena,
    void (*fn)(const FormatWriter&, const void*),
    const void* ctx
);
} // namespace detail

template <typename... Args>
inline void FormatWriter::format(StringRef fmt, const Args&... args) const {
    if constexpr (sizeof...(Args) == 0) {
        detail::vformat_sink(*this, fmt, ArrayRef<FormatArg>{});
    } else {
        const FormatArg arg_array[] = {FormatArg(args)...};
        detail::vformat_sink(*this, fmt, ArrayRef<FormatArg>(arg_array, sizeof...(Args)));
    }
}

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

// ============================================================================
// Direct single-value conversion APIs (no format-string parsing overhead)
// ============================================================================

template <Formattable T>
inline void append_value(const FormatWriter& out, const T& val) {
    FormatTraits<RemoveCvRef<T>>::write(out, val);
}

namespace detail {

template <typename U>
concept UsesPrimaryFormatTraits = requires { FormatTraits<U>::kIsPrimary; };

[[nodiscard]] constexpr usize copy_sv_to_buf(
    char* buf,
    usize cap,
    StringRef sv,
    bool* out_overflowed = nullptr
) noexcept {
    if (!buf || cap == 0u) {
        if (out_overflowed) *out_overflowed = true;
        return 0u;
    }
    const usize avail = cap - 1u;
    const bool ovf = sv.size() > avail;
    if (out_overflowed) *out_overflowed = ovf;
    const usize to_copy = ovf ? clamp_utf8_truncation(sv.data(), sv.size(), avail) : sv.size();
    if (__builtin_is_constant_evaluated()) {
        for (usize i = 0u; i < to_copy; ++i) {
            buf[i] = sv.data()[i];
        }
    } else if (to_copy > 0u) {
        mem_copy(buf, sv.data(), to_copy);
    }
    buf[to_copy] = '\0';
    return to_copy;
}

template <typename OutStr, typename U>
inline void append_value_dynamic(OutStr& out, const U& val) {
    if constexpr (UsesPrimaryFormatTraits<U>) {
        if constexpr (IsSame<U, bool>) {
            out.append(val ? StringRef("true") : StringRef("false"));
        } else if constexpr (IsSame<U, char>) {
            out.push_back(val);
        } else if constexpr (IsNumericInt<U>) {
            char tmp[24];
            const usize n = IsSigned<U> ? format_i64(as<i64>(val), 10, false, tmp, sizeof(tmp))
                                        : format_u64(as<u64>(val), 10, false, tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
        } else if constexpr (IsSame<U, f32>) {
            char tmp[32];
            const usize n = format_f32(val, tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
        } else if constexpr (IsFloatingPoint<U>) {
            char tmp[32];
            const usize n = format_f64(as<f64>(val), tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
        } else if constexpr (IsSame<U, const char*> || IsSame<U, char*>) {
            out.append(val ? StringRef(val) : StringRef("(null)"));
        } else if constexpr (IsFormatCharArray<U>) {
            out.append(StringRef(val));
        } else if constexpr (IsSame<U, StringRef>) {
            out.append(val);
        } else if constexpr (IsFormatCharRange<U>) {
            out.append(StringRef(val.data(), as<usize>(val.size())));
        } else if constexpr (IsSame<U, decltype(nullptr)>) {
            out.append("0x0");
        } else if constexpr (IsPointer<U>) {
            char tmp[24];
            tmp[0] = '0';
            tmp[1] = 'x';
            const usize n = 2u + format_u64(as<u64>(reinterpret_cast<usize>(static_cast<const void*>(val))),
                                            16, false, tmp + 2, sizeof(tmp) - 2u);
            out.append(StringRef(tmp, n));
        } else if constexpr (HasAdlKeelFormat<U> || HasMemberKeelFormat<U>) {
            const FormatWriter w{
                .ctx = &out,
                .append_fn = [](void* ctx, const char* data, usize len) {
                    static_cast<OutStr*>(ctx)->append(StringRef(data, len));
                },
                .push_char_fn = [](void* ctx, char c) {
                    static_cast<OutStr*>(ctx)->push_back(c);
                },
            };
            FormatTraits<U>::write(w, val);
        } else if constexpr (HasNoexceptInlineToString<U>) {
            const auto s = val.to_string();
            out.append(StringRef(s.data(), as<usize>(s.size())));
        } else {
            append_value_dynamic(out, to_underlying(val));
        }
    } else {
        const FormatWriter w{
            .ctx = &out,
            .append_fn = [](void* ctx, const char* data, usize len) {
                static_cast<OutStr*>(ctx)->append(StringRef(data, len));
            },
            .push_char_fn = [](void* ctx, char c) {
                static_cast<OutStr*>(ctx)->push_back(c);
            },
        };
        FormatTraits<U>::write(w, val);
    }
}

template <typename U>
[[nodiscard]] constexpr usize to_string_buf_impl(
    char* buf,
    usize cap,
    const U& val,
    bool* out_overflowed
) noexcept {
    if constexpr (UsesPrimaryFormatTraits<U>) {
        if constexpr (IsSame<U, bool>) {
            return copy_sv_to_buf(buf, cap, val ? StringRef("true") : StringRef("false"), out_overflowed);
        } else if constexpr (IsSame<U, char>) {
            return copy_sv_to_buf(buf, cap, StringRef(&val, 1u), out_overflowed);
        } else if constexpr (IsNumericInt<U>) {
            char tmp[24];
            const usize n = IsSigned<U> ? format_i64(as<i64>(val), 10, false, tmp, sizeof(tmp))
                                        : format_u64(as<u64>(val), 10, false, tmp, sizeof(tmp));
            return copy_sv_to_buf(buf, cap, StringRef(tmp, n), out_overflowed);
        } else if constexpr (IsSame<U, f32>) {
            char tmp[32];
            const usize n = format_f32(val, tmp, sizeof(tmp));
            return copy_sv_to_buf(buf, cap, StringRef(tmp, n), out_overflowed);
        } else if constexpr (IsFloatingPoint<U>) {
            char tmp[32];
            const usize n = format_f64(as<f64>(val), tmp, sizeof(tmp));
            return copy_sv_to_buf(buf, cap, StringRef(tmp, n), out_overflowed);
        } else if constexpr (IsSame<U, const char*> || IsSame<U, char*>) {
            return copy_sv_to_buf(buf, cap, val ? StringRef(val) : StringRef("(null)"), out_overflowed);
        } else if constexpr (IsFormatCharArray<U>) {
            return copy_sv_to_buf(buf, cap, StringRef(val), out_overflowed);
        } else if constexpr (IsSame<U, StringRef>) {
            return copy_sv_to_buf(buf, cap, val, out_overflowed);
        } else if constexpr (IsFormatCharRange<U>) {
            return copy_sv_to_buf(buf, cap, StringRef(val.data(), as<usize>(val.size())), out_overflowed);
        } else if constexpr (IsSame<U, decltype(nullptr)>) {
            return copy_sv_to_buf(buf, cap, StringRef("0x0"), out_overflowed);
        } else if constexpr (IsPointer<U>) {
            char tmp[24];
            tmp[0] = '0';
            tmp[1] = 'x';
            const usize n = 2u + format_u64(as<u64>(reinterpret_cast<usize>(static_cast<const void*>(val))),
                                            16, false, tmp + 2, sizeof(tmp) - 2u);
            return copy_sv_to_buf(buf, cap, StringRef(tmp, n), out_overflowed);
        } else if constexpr (HasAdlKeelFormat<U> || HasMemberKeelFormat<U>) {
            const auto fn = +[](const FormatWriter& w, const void* p) {
                FormatTraits<U>::write(w, *static_cast<const U*>(p));
            };
            return format_custom_buf(buf, cap, fn, &val, out_overflowed);
        } else if constexpr (HasNoexceptInlineToString<U>) {
            const auto s = val.to_string();
            return copy_sv_to_buf(buf, cap, StringRef(s.data(), as<usize>(s.size())), out_overflowed);
        } else {
            return to_string_buf_impl(buf, cap, to_underlying(val), out_overflowed);
        }
    } else {
        const auto fn = +[](const FormatWriter& w, const void* p) {
            FormatTraits<U>::write(w, *static_cast<const U*>(p));
        };
        return format_custom_buf(buf, cap, fn, &val, out_overflowed);
    }
}

template <usize N, typename U>
constexpr void append_value_fixed(FixedString<N>& out, const U& val) noexcept {
    if constexpr (UsesPrimaryFormatTraits<U>) {
        if constexpr (IsSame<U, bool>) {
            out.append(val ? StringRef("true") : StringRef("false"));
            return;
        } else if constexpr (IsSame<U, char>) {
            out.push_back(val);
            return;
        } else if constexpr (IsNumericInt<U>) {
            char tmp[24];
            const usize n = IsSigned<U> ? format_i64(as<i64>(val), 10, false, tmp, sizeof(tmp))
                                        : format_u64(as<u64>(val), 10, false, tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
            return;
        } else if constexpr (IsSame<U, f32>) {
            char tmp[32];
            const usize n = format_f32(val, tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
            return;
        } else if constexpr (IsFloatingPoint<U>) {
            char tmp[32];
            const usize n = format_f64(as<f64>(val), tmp, sizeof(tmp));
            out.append(StringRef(tmp, n));
            return;
        } else if constexpr (IsSame<U, const char*> || IsSame<U, char*>) {
            out.append(val ? StringRef(val) : StringRef("(null)"));
            return;
        } else if constexpr (IsFormatCharArray<U>) {
            out.append(StringRef(val));
            return;
        } else if constexpr (IsSame<U, StringRef>) {
            out.append(val);
            return;
        } else if constexpr (IsFormatCharRange<U>) {
            out.append(StringRef(val.data(), as<usize>(val.size())));
            return;
        } else if constexpr (IsSame<U, decltype(nullptr)>) {
            out.append("0x0");
            return;
        } else if constexpr (IsPointer<U>) {
            char tmp[24];
            tmp[0] = '0';
            tmp[1] = 'x';
            const usize n = 2u + format_u64(as<u64>(reinterpret_cast<usize>(static_cast<const void*>(val))),
                                            16, false, tmp + 2, sizeof(tmp) - 2u);
            out.append(StringRef(tmp, n));
            return;
        } else if constexpr (HasAdlKeelFormat<U> || HasMemberKeelFormat<U>) {
            const usize cur = out.size();
            if (cur >= N - 1u) return;
            const auto fn = +[](const FormatWriter& w, const void* p) {
                FormatTraits<U>::write(w, *static_cast<const U*>(p));
            };
            const usize len = format_custom_buf(out.inline_buffer() + cur, N - cur, fn, &val, nullptr);
            out.set_inline_size(cur + len);
            return;
        } else if constexpr (HasNoexceptInlineToString<U>) {
            const auto s = val.to_string();
            out.append(StringRef(s.data(), as<usize>(s.size())));
            return;
        } else {
            append_value_fixed(out, to_underlying(val));
            return;
        }
    } else {
        const usize cur = out.size();
        if (cur >= N - 1u) return;
        const auto fn = +[](const FormatWriter& w, const void* p) {
            FormatTraits<U>::write(w, *static_cast<const U*>(p));
        };
        const usize len = format_custom_buf(out.inline_buffer() + cur, N - cur, fn, &val, nullptr);
        out.set_inline_size(cur + len);
    }
}

template <usize N, typename U>
[[nodiscard]] constexpr bool try_append_value_fixed(FixedString<N>& out, const U& val) noexcept {
    if constexpr (UsesPrimaryFormatTraits<U>) {
        if constexpr (IsSame<U, bool>) {
            return out.try_append(val ? StringRef("true") : StringRef("false"));
        } else if constexpr (IsSame<U, char>) {
            return out.try_append(StringRef(&val, 1u));
        } else if constexpr (IsNumericInt<U>) {
            char tmp[24];
            const usize n = IsSigned<U> ? format_i64(as<i64>(val), 10, false, tmp, sizeof(tmp))
                                        : format_u64(as<u64>(val), 10, false, tmp, sizeof(tmp));
            return out.try_append(StringRef(tmp, n));
        } else if constexpr (IsSame<U, f32>) {
            char tmp[32];
            const usize n = format_f32(val, tmp, sizeof(tmp));
            return out.try_append(StringRef(tmp, n));
        } else if constexpr (IsFloatingPoint<U>) {
            char tmp[32];
            const usize n = format_f64(as<f64>(val), tmp, sizeof(tmp));
            return out.try_append(StringRef(tmp, n));
        } else if constexpr (IsSame<U, const char*> || IsSame<U, char*>) {
            return out.try_append(val ? StringRef(val) : StringRef("(null)"));
        } else if constexpr (IsFormatCharArray<U>) {
            return out.try_append(StringRef(val));
        } else if constexpr (IsSame<U, StringRef>) {
            return out.try_append(val);
        } else if constexpr (IsFormatCharRange<U>) {
            return out.try_append(StringRef(val.data(), as<usize>(val.size())));
        } else if constexpr (IsSame<U, decltype(nullptr)>) {
            return out.try_append("0x0");
        } else if constexpr (IsPointer<U>) {
            char tmp[24];
            tmp[0] = '0';
            tmp[1] = 'x';
            const usize n = 2u + format_u64(as<u64>(reinterpret_cast<usize>(static_cast<const void*>(val))),
                                            16, false, tmp + 2, sizeof(tmp) - 2u);
            return out.try_append(StringRef(tmp, n));
        } else if constexpr (HasAdlKeelFormat<U> || HasMemberKeelFormat<U>) {
            const auto fn = +[](const FormatWriter& w, const void* p) {
                FormatTraits<U>::write(w, *static_cast<const U*>(p));
            };
            const usize cur = out.size();
            if (cur >= N - 1u) {
                char dummy = '\0';
                bool overflowed = false;
                keel::discard(format_custom_buf(&dummy, 1u, fn, &val, &overflowed));
                return !overflowed;
            }
            bool overflowed = false;
            const usize len = format_custom_buf(out.inline_buffer() + cur, N - cur, fn, &val, &overflowed);
            if (overflowed) {
                out.set_inline_size(cur);
                return false;
            }
            out.set_inline_size(cur + len);
            return true;
        } else if constexpr (HasNoexceptInlineToString<U>) {
            const auto s = val.to_string();
            return out.try_append(StringRef(s.data(), as<usize>(s.size())));
        } else {
            return try_append_value_fixed(out, to_underlying(val));
        }
    } else {
        const auto fn = +[](const FormatWriter& w, const void* p) {
            FormatTraits<U>::write(w, *static_cast<const U*>(p));
        };
        const usize cur = out.size();
        if (cur >= N - 1u) {
            char dummy = '\0';
            bool overflowed = false;
            keel::discard(format_custom_buf(&dummy, 1u, fn, &val, &overflowed));
            return !overflowed;
        }
        bool overflowed = false;
        const usize len = format_custom_buf(out.inline_buffer() + cur, N - cur, fn, &val, &overflowed);
        if (overflowed) {
            out.set_inline_size(cur);
            return false;
        }
        out.set_inline_size(cur + len);
        return true;
    }
}

} // namespace detail

template <Formattable T>
inline void append_value(String& out, const T& val) {
    detail::append_value_dynamic(out, val);
}

template <usize N, Formattable T>
inline void append_value(SmallString<N>& out, const T& val) {
    detail::append_value_dynamic(out, val);
}

template <usize N, Formattable T>
constexpr void append_value(FixedString<N>& out, const T& val) noexcept {
    detail::append_value_fixed(out, val);
}

template <usize N, Formattable T>
[[nodiscard]] constexpr bool try_append_value(FixedString<N>& out, const T& val) noexcept {
    return detail::try_append_value_fixed(out, val);
}

template <Formattable T>
[[nodiscard]] constexpr usize to_string_buf(char* buf, usize cap, const T& val) noexcept {
    return detail::to_string_buf_impl<RemoveCvRef<T>>(buf, cap, val, nullptr);
}

template <Formattable T>
[[nodiscard]] constexpr StringRef to_string_buf(MutStringRef buf, const T& val) noexcept {
    const usize len = to_string_buf(buf.data(), buf.size(), val);
    return StringRef(buf.data(), len);
}

template <usize N = 64, Formattable T>
[[nodiscard]] constexpr FixedString<N> to_fixed_string(const T& val) noexcept {
    FixedString<N> out;
    append_value(out, val);
    return out;
}

template <usize N = 64, Formattable T>
[[nodiscard]] constexpr Optional<FixedString<N>> try_to_fixed_string(const T& val) noexcept {
    FixedString<N> out;
    if (!try_append_value(out, val)) {
        return kNullOpt;
    }
    return out;
}

template <usize N = 64, Formattable T>
[[nodiscard]] inline SmallString<N> to_small_string(const T& val, Allocator* alloc = nullptr) {
    SmallString<N> out(alloc);
    append_value(out, val);
    return out;
}

template <Formattable T>
[[nodiscard]] inline String to_string(const T& val, Allocator* alloc = nullptr) {
    String out(alloc);
    append_value(out, val);
    return out;
}

template <Formattable T>
[[nodiscard]] inline StringRef to_string_arena(Arena& arena, const T& val) {
    const auto fn = +[](const FormatWriter& w, const void* p) {
        FormatTraits<RemoveCvRef<T>>::write(w, *static_cast<const RemoveCvRef<T>*>(p));
    };
    return detail::format_custom_arena(arena, fn, &val);
}

template <Formattable T>
[[nodiscard]] inline bool try_to_string_sink(StringSink out, const T& val) {
    using U = RemoveCvRef<T>;
    if (!out.valid()) return false;
    if constexpr (detail::UsesPrimaryFormatTraits<U> &&
                  (IsSame<U, StringRef> || detail::IsFormatCharRange<U>)) {
        return out.try_assign(StringRef(val.data(), as<usize>(val.size())));
    } else {
        char stack_buf[128];
        bool overflowed = false;
        const usize len = detail::to_string_buf_impl<U>(stack_buf, sizeof(stack_buf), val, &overflowed);
        if (!overflowed) {
            return out.try_assign(StringRef(stack_buf, len));
        }
        if (out.max_size() != kInvalidIndex && out.max_size() <= sizeof(stack_buf) - 1u) {
            return false;
        }
        ArenaTemp scratch = get_scratch();
        String tmp(scratch.allocator());
        append_value(tmp, val);
        return out.try_assign(tmp.as_ref());
    }
}

template <Formattable T>
inline void to_string_sink(StringSink out, const T& val) {
    using U = RemoveCvRef<T>;
    if (!out.valid()) return;
    if constexpr (detail::UsesPrimaryFormatTraits<U> &&
                  (IsSame<U, StringRef> || detail::IsFormatCharRange<U>)) {
        out.assign(StringRef(val.data(), as<usize>(val.size())));
        return;
    } else {
        char stack_buf[128];
        bool overflowed = false;
        const usize len = detail::to_string_buf_impl<U>(stack_buf, sizeof(stack_buf), val, &overflowed);
        if (!overflowed || (out.max_size() != kInvalidIndex && out.max_size() <= sizeof(stack_buf) - 1u)) {
            out.assign(StringRef(stack_buf, len));
            return;
        }
        ArenaTemp scratch = get_scratch();
        String tmp(scratch.allocator());
        append_value(tmp, val);
        out.assign(tmp.as_ref());
    }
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
