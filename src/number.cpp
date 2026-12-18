#include "keel/number.h"
#include "keel/bits.h"
#include "keel/complex.h"
#include "keel/math.h"
#include "keel/memory.h"

namespace keel {

namespace {

constexpr i32 char_to_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    return -1;
}

struct U128 {
    u64 hi = 0;
    u64 lo = 0;
};

constexpr U128 mul64x64(u64 a, u64 b) noexcept {
#if defined(__SIZEOF_INT128__)
    __uint128_t p = as<__uint128_t>(a) * as<__uint128_t>(b);
    return U128{as<u64>(p >> 64), as<u64>(p)};
#else
    const u64 a_lo = a & 0xFFFFFFFFULL;
    const u64 a_hi = a >> 32;
    const u64 b_lo = b & 0xFFFFFFFFULL;
    const u64 b_hi = b >> 32;
    const u64 p0 = a_lo * b_lo;
    const u64 p1 = a_lo * b_hi;
    const u64 p2 = a_hi * b_lo;
    const u64 p3 = a_hi * b_hi;
    const u64 cy = ((p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL)) >> 32;
    const u64 lo = p0 + (p1 << 32) + (p2 << 32);
    const u64 hi = p3 + (p1 >> 32) + (p2 >> 32) + cy;
    return U128{hi, lo};
#endif
}

// Normalized 128-bit floating point: value = (sig.hi * 2^64 + sig.lo) * 2^(exp2 - 127), with MSB of sig.hi == 1.
struct Fp128 {
    u64 hi = 0;
    u64 lo = 0;
    i32 exp2 = 0;
};

constexpr Fp128 fp128_mul(Fp128 a, Fp128 b) noexcept {
    const U128 hh = mul64x64(a.hi, b.hi);
    const U128 hl = mul64x64(a.hi, b.lo);
    const U128 lh = mul64x64(a.lo, b.hi);

    u64 mid = (hl.lo >> 63) + (lh.lo >> 63);
    u64 lo = hh.lo + hl.hi;
    u64 carry = (lo < hh.lo) ? 1ULL : 0ULL;
    lo += lh.hi;
    if (lo < lh.hi) ++carry;
    lo += mid;
    if (lo < mid) ++carry;
    u64 hi = hh.hi + carry;
    i32 exp2 = a.exp2 + b.exp2;

    if ((hi & (1ULL << 63)) == 0) {
        hi = (hi << 1) | (lo >> 63);
        lo <<= 1;
        --exp2;
    }
    return Fp128{hi, lo, exp2 + 1};
}

// Computes normalized 128-bit approximation of 10^exp10 for exp10 in [-348, 348].
Fp128 compute_pow10(i32 exp10) noexcept {
    static constexpr Fp128 kOne = {0x8000000000000000ULL, 0ULL, 0};
    static constexpr Fp128 kTen = {0xA000000000000000ULL, 0ULL, 3};          // 10 = 1.25 * 2^3
    static constexpr Fp128 kTenth = {0xCCCCCCCCCCCCCCCCULL, 0xCCCCCCCCCCCCCCCDULL, -4}; // 0.1 = 0.8 * 2^-3

    if (exp10 == 0) return kOne;
    Fp128 base = (exp10 > 0) ? kTen : kTenth;
    u32 e = as<u32>(exp10 > 0 ? exp10 : -exp10);
    Fp128 result = kOne;
    while (e > 0) {
        if ((e & 1u) != 0) {
            result = fp128_mul(result, base);
        }
        base = fp128_mul(base, base);
        e >>= 1u;
    }
    return result;
}

constexpr f64 kExactPow10[] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
};

u64 f64_to_bits(f64 v) noexcept { return bit_cast<u64>(v); }

f64 bits_to_f64(u64 bits) noexcept { return bit_cast<f64>(bits); }

u32 f32_to_bits(f32 v) noexcept { return bit_cast<u32>(v); }

f64 mantissa_exp10_to_f64(u64 mantissa, i32 exp10, bool negative, bool truncated) noexcept {
    if (mantissa == 0) {
        return negative ? -0.0 : 0.0;
    }

    // Clinger fast path when both mantissa and 10^|exp10| are exact in IEEE-754 double (53 bits)
    if (!truncated && (mantissa >> 53) == 0) {
        if (exp10 >= 0 && exp10 <= 22) {
            const f64 v = as<f64>(mantissa) * kExactPow10[exp10];
            return negative ? -v : v;
        }
        if (exp10 < 0 && -exp10 <= 22) {
            const f64 v = as<f64>(mantissa) / kExactPow10[-exp10];
            return negative ? -v : v;
        }
    }

    if (exp10 > 309) {
        return negative ? -kInf : kInf;
    }
    if (exp10 < -345) {
        return negative ? -0.0 : 0.0;
    }

    // Normalize 64-bit mantissa so MSB is bit 63
    const i32 lz = countl_zero(mantissa);
    const u64 norm_m = mantissa << lz;
    const Fp128 m_fp{norm_m, truncated ? 1ULL : 0ULL, 63 - lz};
    const Fp128 p10 = compute_pow10(exp10);
    const Fp128 prod = fp128_mul(m_fp, p10);

    // prod has MSB at bit 63 of prod.hi, representing 1.xxx * 2^prod.exp2
    i32 ieee_exp = prod.exp2 + 1023;
    if (ieee_exp >= 2047) {
        return negative ? -kInf : kInf;
    }

    u64 sig53 = 0;
    if (ieee_exp <= 0) {
        // Subnormal or underflow
        const i32 shift = 1 - ieee_exp + 11;
        if (shift >= 64) {
            return negative ? -0.0 : 0.0;
        }
        const u64 shifted = prod.hi >> shift;
        const u64 rem_mask = (1ULL << shift) - 1ULL;
        const u64 half = 1ULL << (shift - 1);
        const u64 rem = prod.hi & rem_mask;
        sig53 = shifted;
        if (rem > half || (rem == half && (prod.lo != 0 || (sig53 & 1ULL) != 0))) {
            ++sig53;
        }
        if (sig53 >= (1ULL << 52)) {
            ieee_exp = 1;
            sig53 &= ((1ULL << 52) - 1ULL);
        } else {
            ieee_exp = 0;
        }
    } else {
        // Normal number: extract top 53 bits from prod.hi (bits 63..11), round using bit 10..0 and prod.lo
        sig53 = prod.hi >> 11;
        const u64 rem = prod.hi & 0x7FFULL;
        if (rem > 0x400ULL || (rem == 0x400ULL && (prod.lo != 0 || (sig53 & 1ULL) != 0))) {
            ++sig53;
            if (sig53 >= (1ULL << 53)) {
                sig53 >>= 1;
                ++ieee_exp;
                if (ieee_exp >= 2047) {
                    return negative ? -kInf : kInf;
                }
            }
        }
        sig53 &= ((1ULL << 52) - 1ULL);
    }

    const u64 sign_bit = negative ? (1ULL << 63) : 0ULL;
    const u64 bits = sign_bit | (as<u64>(ieee_exp) << 52) | sig53;
    return bits_to_f64(bits);
}

struct SmallBigUint {
    static constexpr usize kCap = 40;
    u32 limbs[kCap]{};
    usize len = 0;

    void from_u64(u64 v) noexcept {
        limbs[0] = as<u32>(v & 0xFFFFFFFFULL);
        limbs[1] = as<u32>(v >> 32);
        len = (limbs[1] != 0u) ? 2u : (limbs[0] != 0u ? 1u : 0u);
    }

    void mul_u32(u32 m) noexcept {
        u64 carry = 0ULL;
        for (usize i = 0; i < len; ++i) {
            const u64 prod = as<u64>(limbs[i]) * as<u64>(m) + carry;
            limbs[i] = as<u32>(prod & 0xFFFFFFFFULL);
            carry = prod >> 32;
        }
        if (carry != 0ULL && len < kCap) {
            limbs[len++] = as<u32>(carry);
        }
    }

    void mul_pow5(u32 p) noexcept {
        // 5^13 = 1220703125 < 2^32
        while (p >= 13u) {
            mul_u32(1220703125u);
            p -= 13u;
        }
        if (p > 0u) {
            u32 m = 1u;
            for (u32 i = 0u; i < p; ++i) m *= 5u;
            mul_u32(m);
        }
    }

    void shl(u32 bits) noexcept {
        if (len == 0u || bits == 0u) return;
        const usize word_shift = as<usize>(bits >> 5);
        const u32 bit_shift = bits & 31u;
        if (word_shift >= kCap) {
            for (usize i = 0; i < kCap; ++i) limbs[i] = 0u;
            len = 0u;
            return;
        }
        u32 top_carry = 0u;
        if (bit_shift != 0u) {
            const u32 extra = limbs[len - 1u] >> (32u - bit_shift);
            top_carry = extra;
        }
        const usize new_len = min(kCap, len + word_shift + (top_carry != 0u ? 1u : 0u));
        for (usize i = new_len; i-- > 0;) {
            u32 val = 0u;
            if (i >= word_shift) {
                const usize src = i - word_shift;
                if (src < len) val |= (limbs[src] << bit_shift);
                if (bit_shift != 0u && src > 0u && (src - 1u) < len) {
                    val |= (limbs[src - 1u] >> (32u - bit_shift));
                }
            }
            limbs[i] = val;
        }
        len = new_len;
        while (len > 0u && limbs[len - 1u] == 0u) --len;
    }

    [[nodiscard]] i32 cmp(const SmallBigUint& o) const noexcept {
        if (len != o.len) return (len > o.len) ? 1 : -1;
        for (usize i = len; i-- > 0;) {
            if (limbs[i] != o.limbs[i]) return (limbs[i] > o.limbs[i]) ? 1 : -1;
        }
        return 0;
    }
};

// Compare exact binary64 value (sig * 2^e2) against exact decimal (dec_m * 10^dec_e10).
// Returns +1 if binary64 > decimal, -1 if binary64 < decimal, 0 if exact tie.
[[nodiscard]] i32 compare_f64_to_decimal_exact(u64 ieee_exp, u64 ieee_mant,
                                               u64 dec_m, i32 dec_e10) noexcept {
    const u64 sig = (ieee_exp == 0ULL) ? ieee_mant : ((1ULL << 52) | ieee_mant);
    const i32 e2 = (ieee_exp == 0ULL) ? -1074 : (as<i32>(ieee_exp) - 1075);

    SmallBigUint lhs;
    SmallBigUint rhs;
    lhs.from_u64(sig);
    rhs.from_u64(dec_m);

    if (dec_e10 >= 0) {
        rhs.mul_pow5(as<u32>(dec_e10));
    } else {
        lhs.mul_pow5(as<u32>(-dec_e10));
    }

    const i32 p2 = e2 - dec_e10;
    if (p2 >= 0) {
        lhs.shl(as<u32>(p2));
    } else {
        rhs.shl(as<u32>(-p2));
    }
    return lhs.cmp(rhs);
}

[[nodiscard]] u64 round_dec_drop_exact(u64 ieee_exp, u64 ieee_mant,
                                       u64 dec, i32 exp10, i32 drop) noexcept {
    u64 div = 1ULL;
    for (i32 i = 0; i < drop; ++i) div *= 10ULL;
    const u64 q = dec / div;
    const u64 rem = dec % div;
    const u64 half = div / 2ULL;
    if (rem > half) return q + 1ULL;
    if (rem < half) return q;
    const i32 exact_cmp = compare_f64_to_decimal_exact(
        ieee_exp, ieee_mant, q * 10ULL + 5ULL, exp10 + drop - 1);
    if (exact_cmp > 0) return q + 1ULL;
    if (exact_cmp < 0) return q;
    return ((q & 1ULL) != 0ULL) ? (q + 1ULL) : q;
}

} // namespace

Result<i64, ParseError> parse_i64(StringRef str, i32 base) noexcept {
    if (base < 2 || base > 36) return ParseError{ErrorCode::InvalidArgument, 0};
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0};

    usize i = 0;
    bool negative = false;
    if (str[0] == '-') {
        negative = true;
        ++i;
    } else if (str[0] == '+') {
        ++i;
    }
    if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};

    const u64 u_base = as<u64>(base);
    const u64 max_abs = negative ? (as<u64>(INT64_MAX) + 1ULL) : as<u64>(INT64_MAX);
    const u64 cutoff = max_abs / u_base;
    const u64 cutlim = max_abs % u_base;

    u64 acc = 0;
    for (; i < str.size(); ++i) {
        const i32 d = char_to_digit(str[i]);
        if (d < 0 || d >= base) return ParseError{ErrorCode::InvalidData, i};
        const u64 ud = as<u64>(d);
        if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
            return ParseError{ErrorCode::Overflow, i};
        }
        acc = acc * u_base + ud;
    }

    if (negative) {
        if (acc == as<u64>(INT64_MAX) + 1ULL) return INT64_MIN;
        return -as<i64>(acc);
    }
    return as<i64>(acc);
}

Result<u64, ParseError> parse_u64(StringRef str, i32 base) noexcept {
    if (base < 2 || base > 36) return ParseError{ErrorCode::InvalidArgument, 0};
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0};

    usize i = 0;
    if (str[0] == '+') {
        ++i;
    } else if (str[0] == '-') {
        return ParseError{ErrorCode::InvalidData, 0};
    }
    if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};

    const u64 u_base = as<u64>(base);
    const u64 cutoff = UINT64_MAX / u_base;
    const u64 cutlim = UINT64_MAX % u_base;

    u64 acc = 0;
    for (; i < str.size(); ++i) {
        const i32 d = char_to_digit(str[i]);
        if (d < 0 || d >= base) return ParseError{ErrorCode::InvalidData, i};
        const u64 ud = as<u64>(d);
        if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
            return ParseError{ErrorCode::Overflow, i};
        }
        acc = acc * u_base + ud;
    }
    return acc;
}

Result<f64, ParseError> parse_f64(StringRef str) noexcept {
    return parse_f64_localized(str, NumberSeparators{'.', '\0'});
}

namespace detail::number_impl {

constexpr bool is_invalid_group_sep(char g) noexcept {
    return (g >= '0' && g <= '9') || g == '+' || g == '-' || g == 'e' || g == 'E';
}

constexpr bool is_invalid_decimal_sep(char d) noexcept {
    return d == '\0' || (d >= '0' && d <= '9') || d == '+' || d == '-' || d == 'e' || d == 'E';
}

usize match_group_sep(StringRef str, usize pos, char group_sep) noexcept {
    if (group_sep == '\0' || pos >= str.size()) {
        return 0u;
    }
    if (str[pos] == group_sep) {
        return 1u;
    }
    if (group_sep == ' ') {
        if (pos + 1u < str.size() &&
            as<u8>(str[pos]) == 0xC2u &&
            as<u8>(str[pos + 1u]) == 0xA0u) {
            return 2u;
        }
        if (pos + 2u < str.size() &&
            as<u8>(str[pos]) == 0xE2u &&
            as<u8>(str[pos + 1u]) == 0x80u &&
            as<u8>(str[pos + 2u]) == 0xAFu) {
            return 3u;
        }
    }
    return 0u;
}

} // namespace detail::number_impl

Result<i64, ParseError> parse_i64_localized(StringRef str, char group_sep) noexcept {
    if (detail::number_impl::is_invalid_group_sep(group_sep)) {
        return ParseError{ErrorCode::InvalidArgument, 0};
    }
    if (group_sep == '\0') {
        return parse_i64(str, 10);
    }
    if (str.empty()) {
        return ParseError{ErrorCode::InvalidData, 0};
    }

    usize i = 0u;
    bool negative = false;
    if (str[0] == '-') {
        negative = true;
        ++i;
    } else if (str[0] == '+') {
        ++i;
    }
    if (i >= str.size()) {
        return ParseError{ErrorCode::InvalidData, i};
    }

    const u64 max_abs = negative ? (as<u64>(INT64_MAX) + 1ULL) : as<u64>(INT64_MAX);
    const u64 cutoff = max_abs / 10ULL;
    const u64 cutlim = max_abs % 10ULL;

    u64 acc = 0ULL;
    bool prev_digit = false;
    bool any_digits = false;

    while (i < str.size()) {
        const char c = str[i];
        if (c >= '0' && c <= '9') {
            const u64 ud = as<u64>(c - '0');
            if (acc > cutoff || (acc == cutoff && ud > cutlim)) {
                return ParseError{ErrorCode::Overflow, i};
            }
            acc = acc * 10ULL + ud;
            prev_digit = true;
            any_digits = true;
            ++i;
            continue;
        }
        if (prev_digit) {
            const usize gs_len = detail::number_impl::match_group_sep(str, i, group_sep);
            if (gs_len > 0u && (i + gs_len) < str.size() &&
                str[i + gs_len] >= '0' && str[i + gs_len] <= '9') {
                prev_digit = false;
                i += gs_len;
                continue;
            }
        }
        return ParseError{ErrorCode::InvalidData, i};
    }

    if (!any_digits) {
        return ParseError{ErrorCode::InvalidData, i};
    }
    if (negative) {
        if (acc == as<u64>(INT64_MAX) + 1ULL) return INT64_MIN;
        return -as<i64>(acc);
    }
    return as<i64>(acc);
}

Result<f64, ParseError> parse_f64_localized(StringRef str, NumberSeparators sep) noexcept {
    if (detail::number_impl::is_invalid_decimal_sep(sep.decimal) ||
        (sep.group != '\0' && (sep.group == sep.decimal || detail::number_impl::is_invalid_group_sep(sep.group)))) {
        return ParseError{ErrorCode::InvalidArgument, 0};
    }
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0};

    usize i = 0;
    bool negative = false;
    if (str[0] == '-') {
        negative = true;
        ++i;
    } else if (str[0] == '+') {
        ++i;
    }
    if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};

    const StringRef rem = str.substr(i);
    if (rem.equals_ignore_ascii_case("inf") || rem.equals_ignore_ascii_case("infinity")) {
        return negative ? -kInf : kInf;
    }
    if (rem.equals_ignore_ascii_case("nan")) {
        return kNaN;
    }

    u64 mantissa = 0;
    i32 exp10 = 0;
    i32 sig_digits = 0;
    bool any_digits = false;
    bool seen_dec = false;
    bool prev_int_digit = false;
    bool truncated = false;

    while (i < str.size()) {
        const char c = str[i];
        if (c >= '0' && c <= '9') {
            any_digits = true;
            if (!seen_dec) {
                prev_int_digit = true;
            }
            const u32 d = as<u32>(c - '0');
            if (sig_digits == 0 && d == 0) {
                if (seen_dec) --exp10;
                ++i;
                continue;
            }
            if (sig_digits < 19) {
                mantissa = mantissa * 10ULL + d;
                ++sig_digits;
                if (seen_dec) --exp10;
            } else {
                if (!seen_dec) ++exp10;
                if (d != 0) truncated = true;
            }
            ++i;
        } else if (c == sep.decimal && !seen_dec) {
            seen_dec = true;
            prev_int_digit = false;
            ++i;
        } else if (!seen_dec && prev_int_digit && sep.group != '\0') {
            const usize gs_len = detail::number_impl::match_group_sep(str, i, sep.group);
            if (gs_len > 0u && (i + gs_len) < str.size() &&
                str[i + gs_len] >= '0' && str[i + gs_len] <= '9') {
                prev_int_digit = false;
                i += gs_len;
            } else {
                break;
            }
        } else {
            break;
        }
    }

    if (!any_digits) return ParseError{ErrorCode::InvalidData, i};

    if (i < str.size() && (str[i] == 'e' || str[i] == 'E')) {
        ++i;
        if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};
        bool exp_neg = false;
        if (str[i] == '-') {
            exp_neg = true;
            ++i;
        } else if (str[i] == '+') {
            ++i;
        }
        if (i >= str.size()) return ParseError{ErrorCode::InvalidData, i};
        i32 parsed_exp = 0;
        for (; i < str.size(); ++i) {
            const char c = str[i];
            if (c < '0' || c > '9') return ParseError{ErrorCode::InvalidData, i};
            if (parsed_exp < 10000) {
                parsed_exp = parsed_exp * 10 + (c - '0');
            }
        }
        exp10 += exp_neg ? -parsed_exp : parsed_exp;
    }

    if (i != str.size()) {
        return ParseError{ErrorCode::InvalidData, i};
    }

    f64 val = mantissa_exp10_to_f64(mantissa, exp10, negative, truncated);
    if (is_inf(val) && mantissa != 0) {
        return ParseError{ErrorCode::Overflow, str.size()};
    }
    return val;
}

Result<f32, ParseError> parse_f32(StringRef str) noexcept {
    auto res = parse_f64(str);
    if (!res.is_ok()) return res.error();
    const f64 d = res.value();
    if (is_nan(d)) return kNaNF;
    const f32 f = as<f32>(d);
    if (is_inf(f) && !is_inf(d)) {
        return ParseError{ErrorCode::Overflow, str.size()};
    }
    return f;
}

usize format_u64(u64 value, i32 base, bool uppercase, char* buf, usize cap) noexcept {
    if (cap == 0 || base < 2 || base > 36) return 0;
    const char* digits = uppercase ? "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ" : "0123456789abcdefghijklmnopqrstuvwxyz";
    char tmp[68];
    usize n = 0;
    const u64 u_base = as<u64>(base);
    do {
        tmp[n++] = digits[value % u_base];
        value /= u_base;
    } while (value != 0);

    const usize out_len = min(n, cap);
    for (usize i = 0; i < out_len; ++i) {
        buf[i] = tmp[n - 1 - i];
    }
    return out_len;
}

usize format_i64(i64 value, i32 base, bool uppercase, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;
    if (value < 0 && base == 10) {
        buf[0] = '-';
        const u64 u_val = (value == INT64_MIN) ? (as<u64>(INT64_MAX) + 1ULL) : as<u64>(-value);
        return 1 + format_u64(u_val, base, uppercase, buf + 1, cap - 1);
    }
    return format_u64(as<u64>(value), base, uppercase, buf, cap);
}

namespace {

i32 count_decimal_digits(u64 v) noexcept {
    i32 n = 1;
    while (v >= 10ULL) {
        v /= 10ULL;
        ++n;
    }
    return n;
}

usize emit_decimal_sci_or_fixed(char* buf, usize cap, bool negative, u64 digits_val, i32 num_digits,
                                i32 exp10, i32 max_fixed_exp = 16, bool uppercase = false) noexcept {
    char dig[24];
    for (i32 i = num_digits - 1; i >= 0; --i) {
        dig[i] = as<char>('0' + (digits_val % 10ULL));
        digits_val /= 10ULL;
    }

    // Remove trailing zeros from `dig` and adjust `exp10`
    while (num_digits > 1 && dig[num_digits - 1] == '0') {
        --num_digits;
        ++exp10;
    }

    const i32 sci_exp = exp10 + num_digits - 1;
    char out[64];
    usize pos = 0;
    if (negative) out[pos++] = '-';

    // Choose fixed vs scientific notation (matching std::to_chars shortest general format)
    if (sci_exp >= -4 && sci_exp < max_fixed_exp) {
        if (exp10 >= 0) {
            for (i32 i = 0; i < num_digits; ++i) out[pos++] = dig[i];
            for (i32 i = 0; i < exp10; ++i) out[pos++] = '0';
        } else if (sci_exp >= 0) {
            const i32 int_digits = sci_exp + 1;
            for (i32 i = 0; i < int_digits; ++i) out[pos++] = dig[i];
            out[pos++] = '.';
            for (i32 i = int_digits; i < num_digits; ++i) out[pos++] = dig[i];
        } else {
            out[pos++] = '0';
            out[pos++] = '.';
            for (i32 i = 0; i < -sci_exp - 1; ++i) out[pos++] = '0';
            for (i32 i = 0; i < num_digits; ++i) out[pos++] = dig[i];
        }
    } else {
        out[pos++] = dig[0];
        if (num_digits > 1) {
            out[pos++] = '.';
            for (i32 i = 1; i < num_digits; ++i) out[pos++] = dig[i];
        }
        out[pos++] = uppercase ? 'E' : 'e';
        if (sci_exp >= 0) {
            out[pos++] = '+';
        } else {
            out[pos++] = '-';
        }
        u32 abs_exp = as<u32>(sci_exp >= 0 ? sci_exp : -sci_exp);
        if (abs_exp < 10) {
            out[pos++] = '0';
            out[pos++] = as<char>('0' + abs_exp);
        } else {
            pos += format_u64(abs_exp, 10, false, out + pos, sizeof(out) - pos);
        }
    }

    const usize copy_len = min(pos, cap);
    mem_copy(buf, out, copy_len);
    return copy_len;
}

} // namespace

void decompose_f64_shortest(f64 abs_val, u64 ieee_exp, u64 ieee_mant, u64& out_dec, i32& out_exp10) noexcept {
    i32 bin_exp = (ieee_exp == 0) ? -1022 : (as<i32>(ieee_exp) - 1023);
    u64 sig = (ieee_exp == 0) ? ieee_mant : ((1ULL << 52) | ieee_mant);
    const i32 lz = countl_zero(sig);
    bin_exp -= (lz - 11);

    const i32 approx_log10 = ((bin_exp * 78913) >> 18);
    i32 exp10 = approx_log10 - 16;

    const Fp128 v_fp{sig << lz, 0ULL, (ieee_exp == 0 ? -1074 : as<i32>(ieee_exp) - 1075) + (63 - lz)};
    const Fp128 scale = compute_pow10(-exp10);
    const Fp128 scaled = fp128_mul(v_fp, scale);

    u64 dec = 0;
    if (scaled.exp2 >= 0 && scaled.exp2 <= 63) {
        const i32 shift = 63 - scaled.exp2;
        dec = (shift == 0) ? scaled.hi : (scaled.hi >> shift);
        if (shift > 0 && ((scaled.hi >> (shift - 1)) & 1ULL) != 0) {
            ++dec;
        }
    }

    const u64 target_bits = f64_to_bits(abs_val);
    if (f64_to_bits(mantissa_exp10_to_f64(dec, exp10, false, false)) != target_bits) {
        for (i32 delta = 1; delta <= 4; ++delta) {
            if (dec >= as<u64>(delta) &&
                f64_to_bits(mantissa_exp10_to_f64(dec - delta, exp10, false, false)) == target_bits) {
                dec -= as<u64>(delta);
                break;
            }
            if (f64_to_bits(mantissa_exp10_to_f64(dec + delta, exp10, false, false)) == target_bits) {
                dec += as<u64>(delta);
                break;
            }
        }
    }

    while (dec >= 10ULL) {
        const u64 q = dec / 10ULL;
        const u64 r = dec % 10ULL;
        const u64 rounded = (r >= 5ULL) ? (q + 1ULL) : q;
        if (f64_to_bits(mantissa_exp10_to_f64(rounded, exp10 + 1, false, false)) == target_bits) {
            dec = rounded;
            ++exp10;
            continue;
        }
        const u64 alt = (r >= 5ULL) ? q : (q + 1ULL);
        if (f64_to_bits(mantissa_exp10_to_f64(alt, exp10 + 1, false, false)) == target_bits) {
            dec = alt;
            ++exp10;
            continue;
        }
        break;
    }

    out_dec = dec;
    out_exp10 = exp10;
}

usize format_f64(f64 value, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;

    const u64 bits = f64_to_bits(value);
    const bool negative = (bits >> 63) != 0;
    const u64 ieee_exp = (bits >> 52) & 0x7FFULL;
    const u64 ieee_mant = bits & ((1ULL << 52) - 1ULL);

    if (ieee_exp == 0x7FFULL) {
        const StringRef s = (ieee_mant != 0) ? StringRef("nan") : (negative ? StringRef("-inf") : StringRef("inf"));
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    if (ieee_exp == 0 && ieee_mant == 0) {
        const StringRef s = negative ? StringRef("-0") : StringRef("0");
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    const f64 abs_val = negative ? -value : value;

    // Estimate base-10 exponent k such that abs_val * 10^(-k) is in [10^16, 10^17)
    u64 dec = 0;
    i32 exp10 = 0;
    decompose_f64_shortest(abs_val, ieee_exp, ieee_mant, dec, exp10);
    const i32 num_digits = count_decimal_digits(dec);
    return emit_decimal_sci_or_fixed(buf, cap, negative, dec, num_digits, exp10);
}

usize format_f32(f32 value, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;

    const u32 bits = f32_to_bits(value);
    const bool negative = (bits >> 31) != 0;
    const u32 ieee_exp = (bits >> 23) & 0xFFu;
    const u32 ieee_mant = bits & ((1u << 23) - 1u);

    if (ieee_exp == 0xFFu) {
        const StringRef s = (ieee_mant != 0) ? StringRef("nan") : (negative ? StringRef("-inf") : StringRef("inf"));
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    if (ieee_exp == 0 && ieee_mant == 0) {
        const StringRef s = negative ? StringRef("-0") : StringRef("0");
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    const f32 abs_val = negative ? -value : value;
    const u32 target_bits = f32_to_bits(abs_val);

    i32 bin_exp = (ieee_exp == 0) ? -126 : (as<i32>(ieee_exp) - 127);
    u64 sig = (ieee_exp == 0) ? ieee_mant : ((1ULL << 23) | ieee_mant);
    const i32 lz = countl_zero(sig);
    bin_exp -= (lz - 40);

    const i32 approx_log10 = ((bin_exp * 78913) >> 18);
    i32 exp10 = approx_log10 - 8;

    const Fp128 v_fp{sig << lz, 0ULL, (ieee_exp == 0 ? -149 : as<i32>(ieee_exp) - 150) + (63 - lz)};
    const Fp128 scale = compute_pow10(-exp10);
    const Fp128 scaled = fp128_mul(v_fp, scale);

    u64 dec = 0;
    if (scaled.exp2 >= 0 && scaled.exp2 <= 63) {
        const i32 shift = 63 - scaled.exp2;
        dec = (shift == 0) ? scaled.hi : (scaled.hi >> shift);
        if (shift > 0 && ((scaled.hi >> (shift - 1)) & 1ULL) != 0) {
            ++dec;
        }
    }

    auto round_trips_f32 = [&](u64 m, i32 e10) noexcept -> bool {
        const f32 candidate = as<f32>(mantissa_exp10_to_f64(m, e10, false, false));
        return f32_to_bits(candidate) == target_bits;
    };

    if (!round_trips_f32(dec, exp10)) {
        for (i32 delta = 1; delta <= 4; ++delta) {
            if (dec >= as<u64>(delta) && round_trips_f32(dec - delta, exp10)) {
                dec -= as<u64>(delta);
                break;
            }
            if (round_trips_f32(dec + delta, exp10)) {
                dec += as<u64>(delta);
                break;
            }
        }
    }

    while (dec >= 10ULL) {
        const u64 q = dec / 10ULL;
        const u64 r = dec % 10ULL;
        const u64 rounded = (r >= 5ULL) ? (q + 1ULL) : q;
        if (round_trips_f32(rounded, exp10 + 1)) {
            dec = rounded;
            ++exp10;
            continue;
        }
        const u64 alt = (r >= 5ULL) ? q : (q + 1ULL);
        if (round_trips_f32(alt, exp10 + 1)) {
            dec = alt;
            ++exp10;
            continue;
        }
        break;
    }

    const i32 num_digits = count_decimal_digits(dec);
    return emit_decimal_sci_or_fixed(buf, cap, negative, dec, num_digits, exp10);
}

usize format_f64_fixed(f64 value, i32 precision, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;
    if (precision < 0) precision = 6;
    if (precision > 18) precision = 18;

    const u64 bits = f64_to_bits(value);
    const bool negative = (bits >> 63) != 0;
    const u64 ieee_exp = (bits >> 52) & 0x7FFULL;
    const u64 ieee_mant = bits & ((1ULL << 52) - 1ULL);

    if (ieee_exp == 0x7FFULL) {
        const StringRef s = (ieee_mant != 0) ? StringRef("nan") : (negative ? StringRef("-inf") : StringRef("inf"));
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    char tmp[64];
    usize pos = 0;

    if (ieee_exp == 0 && ieee_mant == 0) {
        if (negative) tmp[pos++] = '-';
        tmp[pos++] = '0';
        if (precision > 0) {
            tmp[pos++] = '.';
            for (i32 i = 0; i < precision; ++i) tmp[pos++] = '0';
        }
        const usize copy_len = min(pos, cap);
        mem_copy(buf, tmp, copy_len);
        return copy_len;
    }

    const f64 abs_val = negative ? -value : value;
    if (abs_val > 1e18) {
        return format_f64(value, buf, cap);
    }

    u64 dec = 0;
    i32 exp10 = 0;
    decompose_f64_shortest(abs_val, ieee_exp, ieee_mant, dec, exp10);

    i32 num_digits = count_decimal_digits(dec);
    i32 shift = exp10 + precision;
    if (shift < 0) {
        const i32 drop = -shift;
        if (drop > num_digits) {
            dec = 0;
            num_digits = 0;
        } else {
            dec = round_dec_drop_exact(ieee_exp, ieee_mant, dec, exp10, drop);
            num_digits = (dec == 0) ? 0 : count_decimal_digits(dec);
        }
        shift = 0;
    }

    char digits[24];
    usize d_len = 0;
    if (dec > 0) {
        d_len = format_u64(dec, 10, false, digits, sizeof(digits));
    }
    const usize trailing_zeros = as<usize>(shift);
    const usize total_digits = d_len + trailing_zeros;
    const usize prec_u = as<usize>(precision);

    if (negative) tmp[pos++] = '-';

    auto digit_at = [&](usize idx) noexcept -> char {
        return (idx < d_len) ? digits[idx] : '0';
    };

    if (total_digits == 0) {
        tmp[pos++] = '0';
        if (prec_u > 0) {
            tmp[pos++] = '.';
            for (usize i = 0; i < prec_u; ++i) tmp[pos++] = '0';
        }
    } else if (total_digits <= prec_u) {
        tmp[pos++] = '0';
        tmp[pos++] = '.';
        const usize lead_zeros = prec_u - total_digits;
        for (usize i = 0; i < lead_zeros; ++i) tmp[pos++] = '0';
        for (usize i = 0; i < total_digits; ++i) tmp[pos++] = digit_at(i);
    } else {
        const usize int_digits = total_digits - prec_u;
        for (usize i = 0; i < int_digits; ++i) tmp[pos++] = digit_at(i);
        if (prec_u > 0) {
            tmp[pos++] = '.';
            for (usize i = 0; i < prec_u; ++i) tmp[pos++] = digit_at(int_digits + i);
        }
    }

    const usize copy_len = min(pos, cap);
    mem_copy(buf, tmp, copy_len);
    return copy_len;
}

usize format_u64_grouped(u64 value, char group_sep, char* buf, usize cap) noexcept {
    if (cap == 0u) return 0u;
    if (group_sep == '\0') {
        return format_u64(value, 10, false, buf, cap);
    }
    char digits[24];
    const usize d_len = format_u64(value, 10, false, digits, sizeof(digits));
    char tmp[36];
    usize pos = 0u;
    for (usize i = 0u; i < d_len; ++i) {
        if (i > 0u && ((d_len - i) % 3u) == 0u) {
            tmp[pos++] = group_sep;
        }
        tmp[pos++] = digits[i];
    }
    const usize copy_len = min(pos, cap);
    mem_copy(buf, tmp, copy_len);
    return copy_len;
}

usize format_i64_grouped(i64 value, char group_sep, char* buf, usize cap) noexcept {
    if (cap == 0u) return 0u;
    if (group_sep == '\0') {
        return format_i64(value, 10, false, buf, cap);
    }
    char raw[24];
    const usize raw_len = format_i64(value, 10, false, raw, sizeof(raw));
    if (raw_len == 0u) return 0u;

    const usize int_start = (raw[0] == '-') ? 1u : 0u;
    const usize d_len = raw_len - int_start;
    char tmp[36];
    usize pos = 0u;
    if (int_start == 1u) {
        tmp[pos++] = '-';
    }
    for (usize i = 0u; i < d_len; ++i) {
        if (i > 0u && ((d_len - i) % 3u) == 0u) {
            tmp[pos++] = group_sep;
        }
        tmp[pos++] = raw[int_start + i];
    }
    const usize copy_len = min(pos, cap);
    mem_copy(buf, tmp, copy_len);
    return copy_len;
}

usize format_f64_grouped(f64 value, i32 precision, NumberSeparators sep, char* buf, usize cap) noexcept {
    if (cap == 0u) return 0u;
    const char dec_sep = (sep.decimal != '\0') ? sep.decimal : '.';
    const char grp_sep = sep.group;

    char raw[96];
    const usize raw_len = format_f64_fixed(value, precision, raw, sizeof(raw));
    if (raw_len == 0u) return 0u;

    const usize int_start = (raw[0] == '-' || raw[0] == '+') ? 1u : 0u;
    usize dot_pos = raw_len;
    bool is_plain_fixed = (int_start < raw_len);
    for (usize i = int_start; i < raw_len; ++i) {
        if (raw[i] == '.') {
            dot_pos = i;
            break;
        }
        if (raw[i] < '0' || raw[i] > '9') {
            is_plain_fixed = false;
            break;
        }
    }
    if (is_plain_fixed && dot_pos < raw_len) {
        for (usize i = dot_pos + 1u; i < raw_len; ++i) {
            if (raw[i] < '0' || raw[i] > '9') {
                is_plain_fixed = false;
                break;
            }
        }
    }

    if (!is_plain_fixed) {
        // Scientific fallback (> 1e18) or non-finite ("nan", "inf", "-inf"):
        // substitute decimal point only if surrounded by digits, no thousands grouping.
        if (dec_sep != '.') {
            for (usize i = 1u; i + 1u < raw_len; ++i) {
                if (raw[i] == '.' && raw[i - 1u] >= '0' && raw[i - 1u] <= '9' &&
                    raw[i + 1u] >= '0' && raw[i + 1u] <= '9') {
                    raw[i] = dec_sep;
                }
            }
        }
        const usize copy_len = min(raw_len, cap);
        mem_copy(buf, raw, copy_len);
        return copy_len;
    }

    const usize int_digits = dot_pos - int_start;
    char tmp[128];
    usize pos = 0u;
    if (int_start == 1u) {
        tmp[pos++] = raw[0];
    }
    for (usize i = 0u; i < int_digits; ++i) {
        if (i > 0u && grp_sep != '\0' && ((int_digits - i) % 3u) == 0u) {
            tmp[pos++] = grp_sep;
        }
        tmp[pos++] = raw[int_start + i];
    }
    if (dot_pos < raw_len) {
        tmp[pos++] = dec_sep;
        for (usize i = dot_pos + 1u; i < raw_len; ++i) {
            tmp[pos++] = raw[i];
        }
    }

    const usize copy_len = min(pos, cap);
    mem_copy(buf, tmp, copy_len);
    return copy_len;
}

usize format_f64_general(f64 value, i32 precision, bool uppercase, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;
    if (precision < 0) precision = 6;
    if (precision == 0) precision = 1;
    if (precision > 17) precision = 17;

    const u64 bits = f64_to_bits(value);
    const bool negative = (bits >> 63) != 0;
    const u64 ieee_exp = (bits >> 52) & 0x7FFULL;
    const u64 ieee_mant = bits & ((1ULL << 52) - 1ULL);

    if (ieee_exp == 0x7FFULL) {
        const StringRef s = (ieee_mant != 0)
                                ? (uppercase ? StringRef("NAN") : StringRef("nan"))
                                : (negative ? (uppercase ? StringRef("-INF") : StringRef("-inf"))
                                            : (uppercase ? StringRef("INF") : StringRef("inf")));
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    if (ieee_exp == 0 && ieee_mant == 0) {
        buf[0] = '0';
        return 1;
    }

    const f64 abs_val = negative ? -value : value;
    u64 dec = 0;
    i32 exp10 = 0;
    decompose_f64_shortest(abs_val, ieee_exp, ieee_mant, dec, exp10);

    i32 num_digits = count_decimal_digits(dec);
    if (num_digits > precision) {
        const i32 drop = num_digits - precision;
        dec = round_dec_drop_exact(ieee_exp, ieee_mant, dec, exp10, drop);
        exp10 += drop;
        num_digits = count_decimal_digits(dec);
    }

    return emit_decimal_sci_or_fixed(buf, cap, negative, dec, num_digits, exp10, precision, uppercase);
}

usize format_f64_scientific(f64 value, i32 precision, bool uppercase, char* buf, usize cap) noexcept {
    if (cap == 0) return 0;
    if (precision < 0) precision = 6;
    if (precision > 16) precision = 16;

    const u64 bits = f64_to_bits(value);
    const bool negative = (bits >> 63) != 0;
    const u64 ieee_exp = (bits >> 52) & 0x7FFULL;
    const u64 ieee_mant = bits & ((1ULL << 52) - 1ULL);

    if (ieee_exp == 0x7FFULL) {
        const StringRef s = (ieee_mant != 0)
                                ? (uppercase ? StringRef("NAN") : StringRef("nan"))
                                : (negative ? (uppercase ? StringRef("-INF") : StringRef("-inf"))
                                            : (uppercase ? StringRef("INF") : StringRef("inf")));
        const usize n = min(s.size(), cap);
        mem_copy(buf, s.data(), n);
        return n;
    }

    char out[64];
    usize pos = 0;

    if (ieee_exp == 0 && ieee_mant == 0) {
        out[pos++] = '0';
        if (precision > 0) {
            out[pos++] = '.';
            for (i32 i = 0; i < precision; ++i) out[pos++] = '0';
        }
        out[pos++] = uppercase ? 'E' : 'e';
        out[pos++] = '+';
        out[pos++] = '0';
        out[pos++] = '0';
        const usize copy_len = min(pos, cap);
        mem_copy(buf, out, copy_len);
        return copy_len;
    }

    if (negative) out[pos++] = '-';

    const f64 abs_val = negative ? -value : value;
    u64 dec = 0;
    i32 exp10 = 0;
    decompose_f64_shortest(abs_val, ieee_exp, ieee_mant, dec, exp10);

    const i32 sig_digits = precision + 1;
    i32 num_digits = count_decimal_digits(dec);
    if (num_digits > sig_digits) {
        const i32 drop = num_digits - sig_digits;
        dec = round_dec_drop_exact(ieee_exp, ieee_mant, dec, exp10, drop);
        exp10 += drop;
        num_digits = count_decimal_digits(dec);
        if (num_digits > sig_digits) {
            dec /= 10ULL;
            ++exp10;
            num_digits = sig_digits;
        }
    }

    char dig[24];
    u64 tmp_dec = dec;
    for (i32 i = num_digits - 1; i >= 0; --i) {
        dig[i] = as<char>('0' + (tmp_dec % 10ULL));
        tmp_dec /= 10ULL;
    }

    const i32 sci_exp = exp10 + num_digits - 1;
    out[pos++] = dig[0];
    if (precision > 0) {
        out[pos++] = '.';
        for (i32 i = 1; i <= precision; ++i) {
            out[pos++] = (i < num_digits) ? dig[i] : '0';
        }
    }
    out[pos++] = uppercase ? 'E' : 'e';
    out[pos++] = (sci_exp >= 0) ? '+' : '-';
    const u32 abs_exp = as<u32>(sci_exp >= 0 ? sci_exp : -sci_exp);
    if (abs_exp < 10) {
        out[pos++] = '0';
        out[pos++] = as<char>('0' + abs_exp);
    } else {
        pos += format_u64(abs_exp, 10, false, out + pos, sizeof(out) - pos);
    }

    const usize copy_len = min(pos, cap);
    mem_copy(buf, out, copy_len);
    return copy_len;
}

namespace {

template <typename T, typename ParseFloatFn>
[[nodiscard]] ParseError parse_complex_impl(StringRef str, Complex<T>& out, ParseFloatFn parse_fn) noexcept {
    if (str.empty()) return ParseError{ErrorCode::InvalidData, 0u};

    if (str.back() == 'i' || str.back() == 'I') {
        const StringRef body = str.substr(0u, str.size() - 1u);
        usize split = kInvalidIndex;
        for (usize k = 1u; k < body.size(); ++k) {
            if (body[k] == '+' || body[k] == '-') {
                const char prev = body[k - 1u];
                const bool is_exp = (prev == 'e' || prev == 'E') && (k >= 2u) &&
                                    ((body[k - 2u] >= '0' && body[k - 2u] <= '9') || body[k - 2u] == '.');
                if (!is_exp) {
                    split = k;
                    break;
                }
            }
        }
        if (split == kInvalidIndex) {
            if (body.empty() || body == "+") {
                out = Complex<T>(T(0), T(1));
                return ParseError::ok();
            }
            if (body == "-") {
                out = Complex<T>(T(0), T(-1));
                return ParseError::ok();
            }
            const auto im = parse_fn(body);
            if (im.is_err()) return im.error();
            out = Complex<T>(T(0), *im);
            return ParseError::ok();
        }
        const auto re = parse_fn(body.substr(0u, split));
        if (re.is_err()) return re.error();
        const StringRef im_str = body.substr(split);
        if (im_str == "+") {
            out = Complex<T>(*re, T(1));
            return ParseError::ok();
        }
        if (im_str == "-") {
            out = Complex<T>(*re, T(-1));
            return ParseError::ok();
        }
        const auto im = parse_fn(im_str);
        if (im.is_err()) return ParseError{im.error().code, split + im.error().offset};
        out = Complex<T>(*re, *im);
        return ParseError::ok();
    }

    const auto re = parse_fn(str);
    if (re.is_err()) return re.error();
    out = Complex<T>(*re, T(0));
    return ParseError::ok();
}

} // namespace

ParseError keel_parse(StringRef str, Complex<f32>& out) noexcept {
    return parse_complex_impl<f32>(str, out, [](StringRef s) noexcept { return parse_f32(s); });
}

ParseError keel_parse(StringRef str, Complex<f64>& out) noexcept {
    return parse_complex_impl<f64>(str, out, [](StringRef s) noexcept { return parse_f64(s); });
}

} // namespace keel
