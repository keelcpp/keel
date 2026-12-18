#include "keel/format.h"
#include "keel/io.h"
#include "keel/math.h"

namespace keel {

namespace {

i64 arg_as_i64(const FormatArg& arg) noexcept {
    switch (arg.kind) {
    case FormatArg::Kind::Signed:
    case FormatArg::Kind::Char:
        return arg.i_val;
    case FormatArg::Kind::Unsigned:
    case FormatArg::Kind::Bool:
        return as<i64>(arg.u_val);
    case FormatArg::Kind::Float:
    case FormatArg::Kind::Double:
        return round_i64(arg.f_val);
    default:
        return 0;
    }
}

u64 arg_as_u64(const FormatArg& arg) noexcept {
    switch (arg.kind) {
    case FormatArg::Kind::Unsigned:
    case FormatArg::Kind::Bool:
        return arg.u_val;
    case FormatArg::Kind::Signed:
    case FormatArg::Kind::Char:
        return as<u64>(arg.i_val);
    case FormatArg::Kind::Float:
    case FormatArg::Kind::Double:
        return as<u64>(round_i64(arg.f_val));
    default:
        return 0;
    }
}

void append_aligned_text(const detail::FormatSink& out, StringRef text, i32 width, char align, char fill) {
    const usize total_len = text.size();
    const usize pad_count =
        (width > 0 && as<usize>(width) > total_len) ? (as<usize>(width) - total_len) : 0;
    if (pad_count == 0) {
        out.append(text);
        return;
    }
    const char eff_align = (align == '\0') ? '<' : align;
    const char eff_fill = (fill == '\0') ? ' ' : fill;
    if (eff_align == '>') {
        for (usize p = 0; p < pad_count; ++p) out.push_back(eff_fill);
        out.append(text);
    } else if (eff_align == '^') {
        const usize left_pad = pad_count / 2;
        const usize right_pad = pad_count - left_pad;
        for (usize p = 0; p < left_pad; ++p) out.push_back(eff_fill);
        out.append(text);
        for (usize p = 0; p < right_pad; ++p) out.push_back(eff_fill);
    } else {
        out.append(text);
        for (usize p = 0; p < pad_count; ++p) out.push_back(eff_fill);
    }
}

void append_padded_num(
    const detail::FormatSink& out,
    const char* num_buf,
    usize n,
    i32 width,
    bool zero_pad,
    bool plus_sign,
    char align = '\0',
    char fill = ' '
) {
    if (n == 0) return;
    const bool is_neg = (num_buf[0] == '-');
    const bool has_sign = is_neg || plus_sign;
    const char sign_ch = is_neg ? '-' : '+';
    const char* digits = is_neg ? (num_buf + 1) : num_buf;
    const usize digit_len = is_neg ? (n - 1) : n;
    const usize total_len = digit_len + (has_sign ? 1u : 0u);
    const usize pad_count =
        (width > 0 && as<usize>(width) > total_len) ? (as<usize>(width) - total_len) : 0;

    if (zero_pad && align == '\0') {
        if (has_sign) out.push_back(sign_ch);
        for (usize p = 0; p < pad_count; ++p) out.push_back('0');
        out.append(StringRef(digits, digit_len));
        return;
    }

    const char eff_align = (align == '\0') ? '>' : align;
    const char eff_fill = (fill == '\0') ? ' ' : fill;
    if (eff_align == '<') {
        if (has_sign) out.push_back(sign_ch);
        out.append(StringRef(digits, digit_len));
        for (usize p = 0; p < pad_count; ++p) out.push_back(eff_fill);
    } else if (eff_align == '^') {
        const usize left_pad = pad_count / 2;
        const usize right_pad = pad_count - left_pad;
        for (usize p = 0; p < left_pad; ++p) out.push_back(eff_fill);
        if (has_sign) out.push_back(sign_ch);
        out.append(StringRef(digits, digit_len));
        for (usize p = 0; p < right_pad; ++p) out.push_back(eff_fill);
    } else {
        for (usize p = 0; p < pad_count; ++p) out.push_back(eff_fill);
        if (has_sign) out.push_back(sign_ch);
        out.append(StringRef(digits, digit_len));
    }
}

struct CustomMeasureState {
    usize limit = Limits<usize>::kMax;
    usize total_len = 0;
    u8 last_bytes[4]{};
    usize ring_count = 0;
    u8 overflow_byte = 0;
    bool overflowed = false;

    void push_byte(u8 b) noexcept {
        if (total_len < limit) {
            last_bytes[total_len & 3u] = b;
            ++total_len;
            if (ring_count < 4u) ++ring_count;
        } else if (!overflowed) {
            overflowed = true;
            overflow_byte = b;
        }
    }

    void append_bytes(const char* data, usize n) noexcept {
        for (usize i = 0; i < n; ++i) {
            push_byte(as<u8>(data[i]));
        }
    }

    [[nodiscard]] usize clamped_len() const noexcept {
        if (!overflowed || total_len == 0u || (overflow_byte & 0xC0u) != 0x80u) {
            return total_len;
        }
        for (usize back = 1u; back <= 3u && back <= ring_count; ++back) {
            const u8 c = last_bytes[(total_len - back) & 3u];
            if ((c & 0xC0u) == 0x80u) {
                continue;
            }
            if (c >= 0xC2u && c <= 0xF4u) {
                const usize seq_len = (c < 0xE0u) ? 2u : ((c < 0xF0u) ? 3u : 4u);
                if (back < seq_len) {
                    return total_len - back;
                }
            }
            break;
        }
        return total_len;
    }
};

void format_custom_arg_into(
    const FormatWriter& out,
    i32 width,
    i32 precision,
    char align,
    char fill,
    void (*fn)(const FormatWriter&, const void*),
    const void* obj
) {
    if (!fn || !obj) return;
    if (width <= 0 && precision < 0) {
        fn(out, obj);
        return;
    }

    CustomMeasureState measure{};
    measure.limit = (precision >= 0) ? as<usize>(precision) : Limits<usize>::kMax;
    const FormatWriter measure_writer{
        .ctx = &measure,
        .append_fn = [](void* ctx, const char* data, usize len) {
            static_cast<CustomMeasureState*>(ctx)->append_bytes(data, len);
        },
        .push_char_fn = [](void* ctx, char c) {
            static_cast<CustomMeasureState*>(ctx)->push_byte(as<u8>(c));
        },
    };
    fn(measure_writer, obj);
    const usize emit_len = measure.clamped_len();

    const usize pad_count =
        (width > 0 && as<usize>(width) > emit_len) ? (as<usize>(width) - emit_len) : 0u;
    const char eff_align = (align == '\0') ? '<' : align;
    const char eff_fill = (fill == '\0') ? ' ' : fill;

    usize left_pad = 0u;
    usize right_pad = 0u;
    if (pad_count > 0u) {
        if (eff_align == '>') {
            left_pad = pad_count;
        } else if (eff_align == '^') {
            left_pad = pad_count / 2u;
            right_pad = pad_count - left_pad;
        } else {
            right_pad = pad_count;
        }
    }

    for (usize p = 0u; p < left_pad; ++p) out.put(eff_fill);

    if (precision < 0) {
        fn(out, obj);
    } else {
        struct EmitCtx {
            const FormatWriter* target = nullptr;
            usize limit = 0;
            usize emitted = 0;
        };
        EmitCtx emit_ctx{&out, emit_len, 0u};
        const FormatWriter fwd{
            .ctx = &emit_ctx,
            .append_fn = [](void* ctx, const char* data, usize len) {
                auto* ec = static_cast<EmitCtx*>(ctx);
                if (ec->emitted >= ec->limit || len == 0u) return;
                const usize avail = ec->limit - ec->emitted;
                const usize n = (len < avail) ? len : avail;
                ec->target->append_fn(ec->target->ctx, data, n);
                ec->emitted += n;
            },
            .push_char_fn = [](void* ctx, char c) {
                auto* ec = static_cast<EmitCtx*>(ctx);
                if (ec->emitted >= ec->limit) return;
                ec->target->push_char_fn(ec->target->ctx, c);
                ++ec->emitted;
            },
        };
        fn(fwd, obj);
    }

    for (usize p = 0u; p < right_pad; ++p) out.put(eff_fill);
}

void format_arg_into(
    const detail::FormatSink& out,
    char spec,
    i32 width,
    bool zero_pad,
    bool plus_sign,
    i32 precision,
    const FormatArg& arg,
    char align = '\0',
    char fill = ' '
) {
    char num_buf[64];
    switch (spec) {
    case 'S':
    case 's': {
        if (arg.kind == FormatArg::Kind::Custom) {
            format_custom_arg_into(out, width, precision, align, fill, arg.custom_fn, arg.ptr_val);
            break;
        }
        StringRef sv{};
        if (arg.kind == FormatArg::Kind::StringRef) {
            sv = StringRef(arg.cstr_val, arg.str_len);
        } else if (arg.kind == FormatArg::Kind::CString) {
            if (precision >= 0) {
                usize len = 0;
                const usize max_len = as<usize>(precision);
                while (len < max_len && arg.cstr_val[len] != '\0') ++len;
                sv = StringRef(arg.cstr_val, len);
            } else {
                sv = StringRef(arg.cstr_val);
            }
        } else if (arg.kind == FormatArg::Kind::Bool) {
            sv = arg.u_val ? StringRef("true") : StringRef("false");
        }
        if (precision >= 0 && as<usize>(precision) < sv.size()) {
            sv = sv.substr(0, as<usize>(precision));
        }
        append_aligned_text(out, sv, width, align, fill);
        break;
    }
    case 'c': {
        char ch = '\0';
        bool has_ch = false;
        if (arg.kind == FormatArg::Kind::Char || arg.kind == FormatArg::Kind::Signed) {
            ch = as<char>(arg.i_val);
            has_ch = true;
        } else if (arg.kind == FormatArg::Kind::Unsigned) {
            ch = as<char>(arg.u_val);
            has_ch = true;
        }
        if (has_ch) {
            append_aligned_text(out, StringRef(&ch, 1), width, align, fill);
        }
        break;
    }
    case 'd':
    case 'i': {
        const i64 v = arg_as_i64(arg);
        const usize n = format_i64(v, 10, false, num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        break;
    }
    case 'u': {
        const u64 v = arg_as_u64(arg);
        const usize n = format_u64(v, 10, false, num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        break;
    }
    case 'o': {
        const u64 v = arg_as_u64(arg);
        const usize n = format_u64(v, 8, false, num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, false, align, fill);
        break;
    }
    case 'x':
    case 'X': {
        const u64 v = arg_as_u64(arg);
        const usize n = format_u64(v, 16, spec == 'X', num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, false, align, fill);
        break;
    }
    case 'p': {
        out.append("0x");
        const u64 v = (arg.kind == FormatArg::Kind::Pointer)
                          ? as<u64>(reinterpret_cast<usize>(arg.ptr_val))
                          : arg.u_val;
        const usize n = format_u64(v, 16, false, num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, false, align, fill);
        break;
    }
    case 'f':
    case 'F': {
        const f64 v = (arg.kind == FormatArg::Kind::Signed)
                          ? as<f64>(arg.i_val)
                          : ((arg.kind == FormatArg::Kind::Unsigned) ? as<f64>(arg.u_val) : arg.f_val);
        const usize n = format_f64_fixed(v, precision >= 0 ? precision : 6, num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        break;
    }
    case 'g':
    case 'G': {
        const f64 v = (arg.kind == FormatArg::Kind::Signed)
                          ? as<f64>(arg.i_val)
                          : ((arg.kind == FormatArg::Kind::Unsigned) ? as<f64>(arg.u_val) : arg.f_val);
        const usize n = format_f64_general(v, precision, spec == 'G', num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        break;
    }
    case 'e':
    case 'E': {
        const f64 v = (arg.kind == FormatArg::Kind::Signed)
                          ? as<f64>(arg.i_val)
                          : ((arg.kind == FormatArg::Kind::Unsigned) ? as<f64>(arg.u_val) : arg.f_val);
        const usize n = format_f64_scientific(v, precision, spec == 'E', num_buf, sizeof(num_buf));
        append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        break;
    }
    default: {
        if (arg.kind == FormatArg::Kind::Float) {
            const usize n = (precision >= 0) ? format_f64_fixed(arg.f_val, precision, num_buf, sizeof(num_buf))
                                             : format_f32(as<f32>(arg.f_val), num_buf, sizeof(num_buf));
            append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        } else if (arg.kind == FormatArg::Kind::Double) {
            const usize n = (precision >= 0) ? format_f64_fixed(arg.f_val, precision, num_buf, sizeof(num_buf))
                                             : format_f64(arg.f_val, num_buf, sizeof(num_buf));
            append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        } else if (arg.kind == FormatArg::Kind::Signed) {
            const usize n = format_i64(arg.i_val, 10, false, num_buf, sizeof(num_buf));
            append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        } else if (arg.kind == FormatArg::Kind::Unsigned) {
            const usize n = format_u64(arg.u_val, 10, false, num_buf, sizeof(num_buf));
            append_padded_num(out, num_buf, n, width, zero_pad, plus_sign, align, fill);
        } else if (arg.kind == FormatArg::Kind::Bool) {
            append_aligned_text(out, arg.u_val ? StringRef("true") : StringRef("false"), width, align, fill);
        } else if (arg.kind == FormatArg::Kind::Char) {
            const char ch = as<char>(arg.i_val);
            append_aligned_text(out, StringRef(&ch, 1), width, align, fill);
        } else if (arg.kind == FormatArg::Kind::StringRef) {
            StringRef sv(arg.cstr_val, arg.str_len);
            if (precision >= 0 && as<usize>(precision) < sv.size()) {
                sv = sv.substr(0, as<usize>(precision));
            }
            append_aligned_text(out, sv, width, align, fill);
        } else if (arg.kind == FormatArg::Kind::CString) {
            StringRef sv(arg.cstr_val);
            if (precision >= 0 && as<usize>(precision) < sv.size()) {
                sv = sv.substr(0, as<usize>(precision));
            }
            append_aligned_text(out, sv, width, align, fill);
        } else if (arg.kind == FormatArg::Kind::Custom) {
            format_custom_arg_into(out, width, precision, align, fill, arg.custom_fn, arg.ptr_val);
        } else if (arg.kind == FormatArg::Kind::Pointer) {
            out.append("0x");
            const usize n =
                format_u64(as<u64>(reinterpret_cast<usize>(arg.ptr_val)), 16, false, num_buf, sizeof(num_buf));
            append_padded_num(out, num_buf, n, width, zero_pad, false, align, fill);
        }
        break;
    }
    }
}

bool is_printf_spec(char c) noexcept {
    switch (c) {
    case 'd':
    case 'i':
    case 'u':
    case 'o':
    case 'x':
    case 'X':
    case 'f':
    case 'F':
    case 'g':
    case 'G':
    case 'e':
    case 'E':
    case 's':
    case 'S':
    case 'c':
    case 'p':
        return true;
    default:
        return false;
    }
}

struct BraceSpec {
    bool has_explicit_index = false;
    usize explicit_index = 0;
    char spec = '\0';
    char align = '\0';
    char fill = ' ';
    i32 width = 0;
    bool zero_pad = false;
    bool plus_sign = false;
    i32 precision = -1;
};

bool parse_brace_placeholder(StringRef fmt, usize open_pos, usize& out_close_pos, BraceSpec& out_spec) noexcept {
    const usize len = fmt.size();
    usize close_pos = open_pos + 1;
    while (close_pos < len && fmt[close_pos] != '}' && fmt[close_pos] != '{') {
        ++close_pos;
    }
    if (close_pos >= len || fmt[close_pos] != '}') return false;

    BraceSpec bs{};
    usize p = open_pos + 1;
    if (p < close_pos && fmt[p] >= '0' && fmt[p] <= '9') {
        bs.has_explicit_index = true;
        while (p < close_pos && fmt[p] >= '0' && fmt[p] <= '9') {
            bs.explicit_index = bs.explicit_index * 10 + as<usize>(fmt[p] - '0');
            ++p;
        }
    }

    if (p < close_pos) {
        if (fmt[p] != ':') return false;
        ++p;
        // Optional [fill]align (`<`, `>`, `^`)
        if (p + 1 < close_pos && (fmt[p + 1] == '<' || fmt[p + 1] == '>' || fmt[p + 1] == '^')) {
            bs.fill = fmt[p];
            bs.align = fmt[p + 1];
            p += 2;
        } else if (p < close_pos && (fmt[p] == '<' || fmt[p] == '>' || fmt[p] == '^')) {
            bs.align = fmt[p++];
        }
        // Optional sign / flags
        while (p < close_pos && (fmt[p] == '-' || fmt[p] == '+' || fmt[p] == ' ' || fmt[p] == '#')) {
            if (fmt[p] == '+') bs.plus_sign = true;
            if (fmt[p] == '-' && bs.align == '\0') bs.align = '<';
            ++p;
        }
        if (p < close_pos && fmt[p] == '0') {
            bs.zero_pad = true;
            ++p;
        }
        while (p < close_pos && fmt[p] >= '0' && fmt[p] <= '9') {
            bs.width = bs.width * 10 + (fmt[p] - '0');
            ++p;
        }
        if (p < close_pos && fmt[p] == '.') {
            ++p;
            bs.precision = 0;
            while (p < close_pos && fmt[p] >= '0' && fmt[p] <= '9') {
                bs.precision = bs.precision * 10 + (fmt[p] - '0');
                ++p;
            }
        }
        if (p < close_pos) {
            if (!is_printf_spec(fmt[p])) return false;
            bs.spec = fmt[p++];
        }
        if (p != close_pos) return false;
    }

    out_close_pos = close_pos;
    out_spec = bs;
    return true;
}

bool has_brace_placeholder(StringRef fmt) noexcept {
    const usize len = fmt.size();
    for (usize i = 0; i < len; ++i) {
        if (fmt[i] == '{') {
            if (i + 1 < len && fmt[i + 1] == '{') {
                ++i;
                continue;
            }
            usize close_pos = 0;
            BraceSpec bs{};
            if (parse_brace_placeholder(fmt, i, close_pos, bs)) {
                return true;
            }
        }
    }
    return false;
}

struct FixedBufSinkState {
    char* buf = nullptr;
    usize max_bytes = 0;
    usize len = 0;
    u8 first_overflow_byte = 0;
    bool overflowed = false;

    void push_char(char c) noexcept {
        if (len < max_bytes) {
            buf[len++] = c;
        } else if (!overflowed) {
            overflowed = true;
            first_overflow_byte = as<u8>(c);
        }
    }

    void append_bytes(const char* data, usize n) noexcept {
        if (n == 0) return;
        if (len < max_bytes) {
            const usize avail = max_bytes - len;
            const usize to_copy = (n < avail) ? n : avail;
            mem_copy(buf + len, data, to_copy);
            len += to_copy;
            if (n > to_copy && !overflowed) {
                overflowed = true;
                first_overflow_byte = as<u8>(data[to_copy]);
            }
        } else if (!overflowed) {
            overflowed = true;
            first_overflow_byte = as<u8>(data[0]);
        }
    }

    usize finalize() noexcept {
        if (overflowed && len > 0 && (first_overflow_byte & 0xC0u) == 0x80u) {
            for (usize back = 1; back <= 3 && back <= len; ++back) {
                const u8 c = as<u8>(buf[len - back]);
                if ((c & 0xC0u) == 0x80u) {
                    continue;
                }
                if (c >= 0xC2u && c <= 0xF4u) {
                    const usize seq_len = (c < 0xE0u) ? 2u : ((c < 0xF0u) ? 3u : 4u);
                    if (back < seq_len) {
                        len -= back;
                    }
                }
                break;
            }
        }
        buf[len] = '\0';
        return len;
    }
};

} // namespace

namespace detail {

usize format_custom_buf(
    char* buf,
    usize cap,
    void (*fn)(const FormatWriter&, const void*),
    const void* ctx,
    bool* out_overflowed
) noexcept {
    if (out_overflowed) *out_overflowed = false;
    if (!buf || cap == 0u) {
        if (out_overflowed) *out_overflowed = true;
        return 0u;
    }
    FixedBufSinkState state{
        .buf = buf,
        .max_bytes = cap - 1u,
        .len = 0u,
        .first_overflow_byte = 0u,
        .overflowed = false,
    };
    const FormatWriter writer{
        .ctx = &state,
        .append_fn = [](void* c, const char* data, usize len) {
            static_cast<FixedBufSinkState*>(c)->append_bytes(data, len);
        },
        .push_char_fn = [](void* c, char ch) {
            static_cast<FixedBufSinkState*>(c)->push_char(ch);
        },
    };
    if (fn && ctx) {
        fn(writer, ctx);
    }
    if (out_overflowed) *out_overflowed = state.overflowed;
    return state.finalize();
}

StringRef format_custom_arena(
    Arena& arena,
    void (*fn)(const FormatWriter&, const void*),
    const void* ctx
) {
    Arena* conflict = &arena;
    ArenaTemp scratch = get_scratch(&conflict, 1);
    SmallString<128> tmp(scratch.allocator());
    const FormatWriter writer{
        .ctx = &tmp,
        .append_fn = [](void* c, const char* data, usize len) {
            static_cast<SmallString<128>*>(c)->append(StringRef(data, len));
        },
        .push_char_fn = [](void* c, char ch) {
            static_cast<SmallString<128>*>(c)->push_back(ch);
        },
    };
    if (fn && ctx) {
        fn(writer, ctx);
    }
    return arena.alloc_string(tmp.as_ref());
}

void vformat_sink(const FormatSink& out, StringRef fmt, ArrayRef<FormatArg> args) {
    usize arg_idx = 0;
    const usize len = fmt.size();
    const bool brace_mode = has_brace_placeholder(fmt);
    for (usize i = 0; i < len; ++i) {
        const char ch = fmt[i];
        if (ch == '}') {
            if (brace_mode && i + 1 < len && fmt[i + 1] == '}') {
                out.push_back('}');
                ++i;
            } else {
                out.push_back('}');
            }
            continue;
        }

        if (ch == '{') {
            if (brace_mode && i + 1 < len && fmt[i + 1] == '{') {
                out.push_back('{');
                ++i;
                continue;
            }
            usize close_pos = 0;
            BraceSpec bs{};
            if (parse_brace_placeholder(fmt, i, close_pos, bs)) {
                const usize target_idx = bs.has_explicit_index ? bs.explicit_index : arg_idx++;
                if (target_idx < args.size()) {
                    format_arg_into(
                        out, bs.spec, bs.width, bs.zero_pad, bs.plus_sign, bs.precision, args[target_idx], bs.align, bs.fill
                    );
                }
                i = close_pos;
                continue;
            }
        }

        if (ch != '%' || brace_mode) {
            out.push_back(ch);
            continue;
        }
        if (i + 1 < len && fmt[i + 1] == '%') {
            out.push_back('%');
            ++i;
            continue;
        }

        usize p = i + 1;
        bool zero_pad = false;
        bool plus_sign = false;
        bool left_align = false;
        while (p < len && (fmt[p] == '-' || fmt[p] == '+' || fmt[p] == ' ' || fmt[p] == '#' || fmt[p] == '0')) {
            if (fmt[p] == '0') zero_pad = true;
            if (fmt[p] == '+') plus_sign = true;
            if (fmt[p] == '-') left_align = true;
            ++p;
        }

        i32 width = 0;
        bool has_dyn_width = false;
        if (p < len && fmt[p] == '*') {
            has_dyn_width = true;
            ++p;
        } else {
            while (p < len && fmt[p] >= '0' && fmt[p] <= '9') {
                width = width * 10 + (fmt[p] - '0');
                ++p;
            }
        }

        i32 precision = -1;
        bool has_dyn_prec = false;
        if (p < len && fmt[p] == '.') {
            ++p;
            if (p < len && fmt[p] == '*') {
                has_dyn_prec = true;
                ++p;
            } else {
                precision = 0;
                while (p < len && fmt[p] >= '0' && fmt[p] <= '9') {
                    precision = precision * 10 + (fmt[p] - '0');
                    ++p;
                }
            }
        }

        // Skip optional length modifiers (`l`, `ll`, `z`, `h`, `hh`)
        while (p < len && (fmt[p] == 'l' || fmt[p] == 'z' || fmt[p] == 'h')) {
            ++p;
        }

        if (p < len && is_printf_spec(fmt[p])) {
            const char spec = fmt[p];
            if (has_dyn_width && arg_idx < args.size()) {
                const FormatArg& wa = args[arg_idx++];
                const i64 wv = (wa.kind == FormatArg::Kind::Unsigned) ? as<i64>(wa.u_val) : wa.i_val;
                if (wv < 0) {
                    left_align = true;
                    width = as<i32>(-wv);
                } else {
                    width = as<i32>(wv);
                }
            }
            if (has_dyn_prec && arg_idx < args.size()) {
                const FormatArg& pa = args[arg_idx++];
                const i64 pv = (pa.kind == FormatArg::Kind::Unsigned) ? as<i64>(pa.u_val) : pa.i_val;
                precision = (pv >= 0) ? as<i32>(pv) : -1;
            }
            if (arg_idx < args.size()) {
                const char align = left_align ? '<' : ((spec == 's' || spec == 'S' || spec == 'c') ? '>' : '\0');
                format_arg_into(out, spec, width, zero_pad, plus_sign, precision, args[arg_idx++], align, ' ');
            }
            i = p;
        } else {
            out.push_back('%');
        }
    }
}

} // namespace detail

void vformat_into(String& out, StringRef fmt, ArrayRef<FormatArg> args) {
    const detail::FormatSink sink{
        .ctx = &out,
        .append_fn = [](void* ctx, const char* data, usize len) {
            static_cast<String*>(ctx)->append(StringRef(data, len));
        },
        .push_char_fn = [](void* ctx, char c) {
            static_cast<String*>(ctx)->push_back(c);
        },
    };
    detail::vformat_sink(sink, fmt, args);
}

usize vformat_buf(char* buf, usize cap, StringRef fmt, ArrayRef<FormatArg> args) noexcept {
    if (!buf || cap == 0) return 0;
    if (cap == 1) {
        buf[0] = '\0';
        return 0;
    }
    FixedBufSinkState state{
        .buf = buf,
        .max_bytes = cap - 1,
        .len = 0,
        .first_overflow_byte = 0,
        .overflowed = false,
    };
    const detail::FormatSink sink{
        .ctx = &state,
        .append_fn = [](void* ctx, const char* data, usize len) {
            static_cast<FixedBufSinkState*>(ctx)->append_bytes(data, len);
        },
        .push_char_fn = [](void* ctx, char c) {
            static_cast<FixedBufSinkState*>(ctx)->push_char(c);
        },
    };
    detail::vformat_sink(sink, fmt, args);
    return state.finalize();
}

StringRef vformat_arena(Arena& arena, StringRef fmt, ArrayRef<FormatArg> args) {
    Arena* conflict = &arena;
    ArenaTemp scratch = get_scratch(&conflict, 1);
    String out(scratch.allocator());
    vformat_into(out, fmt, args);
    return arena.alloc_string(out.as_ref());
}

void vprint(bool to_stderr, bool newline, StringRef fmt, ArrayRef<FormatArg> args) noexcept {
    ArenaTemp scratch = get_scratch();
    String out(scratch.allocator());
    vformat_into(out, fmt, args);
    if (newline) {
        out.push_back('\n');
    }
    if (to_stderr) {
        stderr_write(out.as_ref());
    } else {
        stdout_write(out.as_ref());
    }
}

} // namespace keel
