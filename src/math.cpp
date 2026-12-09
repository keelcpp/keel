#include "keel/math.h"
#include "keel/number.h"

#if !defined(__GNUC__) && !defined(__clang__)

#include <cmath>

namespace keel {

f32 sqrt(f32 x) noexcept { return std::sqrt(x); }
f64 sqrt(f64 x) noexcept { return std::sqrt(x); }
f32 cbrt(f32 x) noexcept { return std::cbrt(x); }
f64 cbrt(f64 x) noexcept { return std::cbrt(x); }
f32 hypot(f32 x, f32 y) noexcept { return std::hypot(x, y); }
f64 hypot(f64 x, f64 y) noexcept { return std::hypot(x, y); }
f32 pow(f32 b, f32 e) noexcept { return std::pow(b, e); }
f64 pow(f64 b, f64 e) noexcept { return std::pow(b, e); }
f32 fma(f32 a, f32 b, f32 c) noexcept { return std::fma(a, b, c); }
f64 fma(f64 a, f64 b, f64 c) noexcept { return std::fma(a, b, c); }
f32 fmod(f32 x, f32 y) noexcept { return std::fmod(x, y); }
f64 fmod(f64 x, f64 y) noexcept { return std::fmod(x, y); }
f32 remainder(f32 x, f32 y) noexcept { return std::remainder(x, y); }
f64 remainder(f64 x, f64 y) noexcept { return std::remainder(x, y); }

f32 exp(f32 x) noexcept { return std::exp(x); }
f64 exp(f64 x) noexcept { return std::exp(x); }
f32 exp2(f32 x) noexcept { return std::exp2(x); }
f64 exp2(f64 x) noexcept { return std::exp2(x); }
f32 expm1(f32 x) noexcept { return std::expm1(x); }
f64 expm1(f64 x) noexcept { return std::expm1(x); }

f32 log(f32 x) noexcept { return std::log(x); }
f64 log(f64 x) noexcept { return std::log(x); }
f32 log2(f32 x) noexcept { return std::log2(x); }
f64 log2(f64 x) noexcept { return std::log2(x); }
f32 log10(f32 x) noexcept { return std::log10(x); }
f64 log10(f64 x) noexcept { return std::log10(x); }
f32 log1p(f32 x) noexcept { return std::log1p(x); }
f64 log1p(f64 x) noexcept { return std::log1p(x); }

f32 sin(f32 x) noexcept { return std::sin(x); }
f64 sin(f64 x) noexcept { return std::sin(x); }
f32 cos(f32 x) noexcept { return std::cos(x); }
f64 cos(f64 x) noexcept { return std::cos(x); }
f32 tan(f32 x) noexcept { return std::tan(x); }
f64 tan(f64 x) noexcept { return std::tan(x); }

f32 asin(f32 x) noexcept { return std::asin(x); }
f64 asin(f64 x) noexcept { return std::asin(x); }
f32 acos(f32 x) noexcept { return std::acos(x); }
f64 acos(f64 x) noexcept { return std::acos(x); }
f32 atan(f32 x) noexcept { return std::atan(x); }
f64 atan(f64 x) noexcept { return std::atan(x); }
f32 atan2(f32 y, f32 x) noexcept { return std::atan2(y, x); }
f64 atan2(f64 y, f64 x) noexcept { return std::atan2(y, x); }

f32 sinh(f32 x) noexcept { return std::sinh(x); }
f64 sinh(f64 x) noexcept { return std::sinh(x); }
f32 cosh(f32 x) noexcept { return std::cosh(x); }
f64 cosh(f64 x) noexcept { return std::cosh(x); }
f32 tanh(f32 x) noexcept { return std::tanh(x); }
f64 tanh(f64 x) noexcept { return std::tanh(x); }

f32 asinh(f32 x) noexcept { return std::asinh(x); }
f64 asinh(f64 x) noexcept { return std::asinh(x); }
f32 acosh(f32 x) noexcept { return std::acosh(x); }
f64 acosh(f64 x) noexcept { return std::acosh(x); }
f32 atanh(f32 x) noexcept { return std::atanh(x); }
f64 atanh(f64 x) noexcept { return std::atanh(x); }

f32 erf(f32 x) noexcept { return std::erf(x); }
f64 erf(f64 x) noexcept { return std::erf(x); }
f32 erfc(f32 x) noexcept { return std::erfc(x); }
f64 erfc(f64 x) noexcept { return std::erfc(x); }
f32 tgamma(f32 x) noexcept { return std::tgamma(x); }
f64 tgamma(f64 x) noexcept { return std::tgamma(x); }
f32 lgamma(f32 x) noexcept { return std::lgamma(x); }
f64 lgamma(f64 x) noexcept { return std::lgamma(x); }
f32 nextafter(f32 from, f32 to) noexcept { return std::nextafter(from, to); }
f64 nextafter(f64 from, f64 to) noexcept { return std::nextafter(from, to); }
f32 nearbyint(f32 x) noexcept { return std::nearbyint(x); }
f64 nearbyint(f64 x) noexcept { return std::nearbyint(x); }
f32 rint(f32 x) noexcept { return std::rint(x); }
f64 rint(f64 x) noexcept { return std::rint(x); }
f32 fdim(f32 x, f32 y) noexcept { return std::fdim(x, y); }
f64 fdim(f64 x, f64 y) noexcept { return std::fdim(x, y); }

f32 ldexp(f32 x, i32 exp_val) noexcept { return std::ldexp(x, as<int>(exp_val)); }
f64 ldexp(f64 x, i32 exp_val) noexcept { return std::ldexp(x, as<int>(exp_val)); }

f32 frexp(f32 x, i32* exp_out) noexcept {
    int e = 0;
    const f32 m = std::frexp(x, &e);
    if (exp_out) *exp_out = as<i32>(e);
    return m;
}

f64 frexp(f64 x, i32* exp_out) noexcept {
    int e = 0;
    const f64 m = std::frexp(x, &e);
    if (exp_out) *exp_out = as<i32>(e);
    return m;
}

f32 modf(f32 x, f32* iptr) noexcept {
    f32 ip = 0.0f;
    const f32 frac = std::modf(x, &ip);
    if (iptr) *iptr = ip;
    return frac;
}

f64 modf(f64 x, f64* iptr) noexcept {
    f64 ip = 0.0;
    const f64 frac = std::modf(x, &ip);
    if (iptr) *iptr = ip;
    return frac;
}

} // namespace keel

#endif

namespace keel {

RatApprox rat_approx(f64 x, f64 tol) noexcept {
    RatApprox r;
    if (!is_finite(x)) return r;

    const f64 eff_tol = (tol > 0.0) ? tol : (1e-6 * max(1.0, abs(x)));
    f64 rem = x;
    i64 prev_p = 0;
    i64 curr_p = 1;
    i64 prev_q = 1;
    i64 curr_q = 0;

    for (i32 i = 0; i < 64; ++i) {
        const i64 a = round_i64(rem);
        const i64 new_p = a * curr_p + prev_p;
        const i64 new_q = a * curr_q + prev_q;
        r.coeffs[as<usize>(r.count++)] = a;
        prev_p = curr_p;
        curr_p = new_p;
        prev_q = curr_q;
        curr_q = new_q;

        if (curr_q != 0) {
            const f64 approx = as<f64>(curr_p) / as<f64>(curr_q);
            if (abs(approx - x) <= eff_tol) break;
        }
        const f64 frac = rem - as<f64>(a);
        if (frac == 0.0) break;
        rem = 1.0 / frac;
        if (abs(rem) > 1e15) break;
    }

    r.num = curr_p;
    r.den = curr_q;
    if (r.den < 0) {
        r.num = -r.num;
        r.den = -r.den;
    }
    return r;
}

String rat_cf_string(const RatApprox& r, Allocator* alloc) {
    Allocator* eff_alloc = alloc ? alloc : default_allocator();
    if (r.count <= 0) {
        return String::from("0", eff_alloc);
    }
    char buf[32];
    String s = String::from(format_i64_to(r.coeffs[as<usize>(r.count - 1)], MutStringRef(buf, sizeof(buf))), eff_alloc);
    for (i32 i = r.count - 2; i >= 0; --i) {
        const StringRef coef = format_i64_to(r.coeffs[as<usize>(i)], MutStringRef(buf, sizeof(buf)));
        String next(eff_alloc);
        next.reserve(coef.size() + 6u + s.size() + 1u);
        next.append(coef);
        next.append(" + 1/(");
        next.append(s.as_ref());
        next.push_back(')');
        s = keel::move(next);
    }
    return s;
}

String rats_format_value(f64 x, i32 field_len, Allocator* alloc) {
    if (field_len <= 0) field_len = 13;
    const i32 field_width = field_len + 1;
    const i32 num_width = field_width / 2;
    const i32 den_width = field_width - num_width - 1;
    Allocator* eff_alloc = alloc ? alloc : default_allocator();

    String dst(eff_alloc);
    dst.reserve(as<usize>(field_width));

    if (!is_finite(x)) {
        const StringRef s = is_nan(x) ? "NaN" : (x > 0.0 ? "Inf" : "-Inf");
        const i32 slack = max(i32{0}, field_width - as<i32>(s.size()));
        for (i32 k = 0; k < slack; ++k) dst.push_back(' ');
        dst.append(s);
        return dst;
    }

    const RatApprox exp = rat_approx(x, -1.0);
    char nbuf[32];
    const StringRef ns = format_i64_to(exp.num, MutStringRef(nbuf, sizeof(nbuf)));
    const i32 nlen = as<i32>(ns.size());
    if (exp.den == 1) {
        const i32 slack = max(i32{0}, field_width - nlen);
        for (i32 k = 0; k < slack; ++k) dst.push_back(' ');
        dst.append(ns);
        return dst;
    }

    char dbuf[32];
    const StringRef ds = format_i64_to(exp.den, MutStringRef(dbuf, sizeof(dbuf)));
    const i32 dlen = as<i32>(ds.size());
    const i32 n_pad = max(i32{0}, num_width - nlen);
    const i32 d_pad = max(i32{0}, den_width - dlen);
    for (i32 k = 0; k < n_pad; ++k) dst.push_back(' ');
    dst.append(ns);
    dst.push_back('/');
    dst.append(ds);
    for (i32 k = 0; k < d_pad; ++k) dst.push_back(' ');
    return dst;
}

} // namespace keel
