#include "keel/complex.h"
#include "keel/math.h"

namespace keel {

namespace {

template <typename T> Complex<T> complex_exp(Complex<T> z) noexcept {
    const T r = keel::exp(z.re);
    if (z.im == T(0)) return {r, T(0)};
    return {r * keel::cos(z.im), r * keel::sin(z.im)};
}

template <typename T> Complex<T> complex_expm1(Complex<T> z) noexcept {
    if (z.im == T(0)) return {keel::expm1(z.re), z.im};
    const T er = keel::exp(z.re);
    if (!keel::is_finite(er) || !keel::is_finite(z.im)) {
        return complex_exp(z) - T(1);
    }
    const T sh = keel::sin(T(0.5) * z.im);
    return {keel::expm1(z.re) - T(2) * er * sh * sh, er * keel::sin(z.im)};
}

template <typename T> Complex<T> complex_log(Complex<T> z) noexcept {
    return {keel::log(keel::hypot(z.re, z.im)), keel::atan2(z.im, z.re)};
}

template <typename T> Complex<T> complex_log2(Complex<T> z) noexcept {
    constexpr T kInvLn2 = T(1) / ln2<T>;
    const Complex<T> w = complex_log(z);
    return {w.re * kInvLn2, w.im * kInvLn2};
}

template <typename T> Complex<T> complex_log10(Complex<T> z) noexcept {
    constexpr T kInvLn10 = T(1) / ln10<T>;
    const Complex<T> w = complex_log(z);
    return {w.re * kInvLn10, w.im * kInvLn10};
}

template <typename T> Complex<T> complex_log1p(Complex<T> z) noexcept {
    if (keel::abs(z.re) < T(0.5) && keel::abs(z.im) < T(0.5)) {
        return {T(0.5) * keel::log1p(T(2) * z.re + (z.re * z.re + z.im * z.im)),
                keel::atan2(z.im, T(1) + z.re)};
    }
    return complex_log(Complex<T>(T(1) + z.re, z.im));
}

template <typename T> Complex<T> complex_sqrt(Complex<T> z) noexcept {
    if (keel::is_inf(z.im)) {
        return {Limits<T>::infinity(), z.im};
    }
    if (z.re == T(0) && z.im == T(0)) {
        return {T(0), z.im};
    }
    const T ax = keel::abs(z.re);
    const T ay = keel::abs(z.im);
    if (keel::is_nan(ax) || keel::is_nan(ay)) {
        const T qnan = Limits<T>::quiet_nan();
        return {qnan, qnan};
    }
    if (keel::is_inf(z.re)) {
        if (z.re > T(0)) {
            return {Limits<T>::infinity(), keel::copysign(T(0), z.im)};
        }
        return {T(0), keel::copysign(Limits<T>::infinity(), z.im)};
    }

    T w = T(0);
    if (ax >= ay) {
        const T r = ay / ax;
        w = keel::sqrt(ax) * keel::sqrt(T(0.5) * (T(1) + keel::hypot(T(1), r)));
    } else {
        const T r = ax / ay;
        w = keel::sqrt(ay) * keel::sqrt(T(0.5) * (r + keel::hypot(T(1), r)));
    }

    if (z.re >= T(0)) {
        return {w, z.im / (T(2) * w)};
    }
    return {ay / (T(2) * w), keel::signbit(z.im) ? -w : w};
}

template <typename T> Complex<T> complex_pow(Complex<T> z, Complex<T> w) noexcept {
    if (z.re == T(0) && z.im == T(0)) {
        if (w.re == T(0) && w.im == T(0)) return {T(1), T(0)};
        if (w.re > T(0) && w.im == T(0)) return {T(0), T(0)};
    }
    if (w.im == T(0) && z.im == T(0) && z.re > T(0)) {
        return {keel::pow(z.re, w.re), T(0)};
    }
    return complex_exp(w * complex_log(z));
}

template <typename T> Complex<T> complex_pow_scalar(Complex<T> z, T p) noexcept {
    if (p == T(0)) return {T(1), T(0)};
    if (z.im == T(0) && z.re >= T(0)) {
        return {keel::pow(z.re, p), T(0)};
    }
    const T r = keel::hypot(z.re, z.im);
    const T theta = keel::atan2(z.im, z.re);
    const T rp = keel::pow(r, p);
    const T ang = p * theta;
    return {rp * keel::cos(ang), rp * keel::sin(ang)};
}

template <typename T> Complex<T> scalar_pow_complex(T b, Complex<T> w) noexcept {
    if (b > T(0)) {
        const T r = keel::pow(b, w.re);
        const T ang = w.im * keel::log(b);
        return {r * keel::cos(ang), r * keel::sin(ang)};
    }
    return complex_pow(Complex<T>(b, T(0)), w);
}

template <typename T> Complex<T> complex_sin(Complex<T> z) noexcept {
    return {keel::sin(z.re) * keel::cosh(z.im), keel::cos(z.re) * keel::sinh(z.im)};
}

template <typename T> Complex<T> complex_cos(Complex<T> z) noexcept {
    return {keel::cos(z.re) * keel::cosh(z.im), -keel::sin(z.re) * keel::sinh(z.im)};
}

template <typename T> Complex<T> complex_sinh(Complex<T> z) noexcept {
    return {keel::sinh(z.re) * keel::cos(z.im), keel::cosh(z.re) * keel::sin(z.im)};
}

template <typename T> Complex<T> complex_cosh(Complex<T> z) noexcept {
    return {keel::cosh(z.re) * keel::cos(z.im), keel::sinh(z.re) * keel::sin(z.im)};
}

template <typename T> Complex<T> complex_tanh(Complex<T> z) noexcept {
    constexpr T kLarge = (sizeof(T) == 4) ? T(12) : T(22);
    if (keel::abs(z.re) > kLarge) {
        return {keel::copysign(T(1), z.re), keel::copysign(T(0), keel::sin(T(2) * z.im))};
    }
    const T d = keel::cosh(T(2) * z.re) + keel::cos(T(2) * z.im);
    return {keel::sinh(T(2) * z.re) / d, keel::sin(T(2) * z.im) / d};
}

template <typename T> Complex<T> complex_tan(Complex<T> z) noexcept {
    // tan(z) = -i * tanh(i * z)
    const Complex<T> th = complex_tanh(Complex<T>(-z.im, z.re));
    return {th.im, -th.re};
}

template <typename T> Complex<T> complex_asinh(Complex<T> z) noexcept {
    const bool neg_re = keel::signbit(z.re);
    const Complex<T> s = neg_re ? Complex<T>(-z.re, -z.im) : z;
    // Perform intermediate arithmetic in f64 to avoid premature f32 overflow on s * s + 1
    const c64 sd(as<f64>(s.re), as<f64>(s.im));
    const c64 root = complex_sqrt<f64>(sd * sd + 1.0);
    const c64 w = complex_log<f64>(sd + root);
    const Complex<T> out(static_cast<T>(w.re), static_cast<T>(w.im));
    return neg_re ? Complex<T>(-out.re, -out.im) : out;
}

template <typename T> Complex<T> complex_asin(Complex<T> z) noexcept {
    // asin(z) = -i * asinh(i * z)
    const Complex<T> w = complex_asinh(Complex<T>(-z.im, z.re));
    return {w.im, -w.re};
}

template <typename T> Complex<T> complex_acos(Complex<T> z) noexcept {
    // Kahan's formula: acos(z) = 2 * atan2(Re(sqrt(1 - z)), Re(sqrt(1 + z))) + i * asinh(Im(conj(sqrt(1 + z)) * sqrt(1 - z)))
    const c64 zd(as<f64>(z.re), as<f64>(z.im));
    const c64 u = complex_sqrt<f64>(1.0 - zd);
    const c64 v = complex_sqrt<f64>(1.0 + zd);
    const f64 r = 2.0 * keel::atan2(u.re, v.re);
    const f64 i = keel::asinh(v.re * u.im - v.im * u.re);
    return {static_cast<T>(r), static_cast<T>(i)};
}

template <typename T> Complex<T> complex_acosh(Complex<T> z) noexcept {
    // Kahan's branch-cut-exact formula: 2 * log(sqrt((z + 1)/2) + sqrt((z - 1)/2))
    const c64 zd(as<f64>(z.re), as<f64>(z.im));
    const c64 a = complex_sqrt<f64>((zd + 1.0) * 0.5);
    const c64 b = complex_sqrt<f64>((zd - 1.0) * 0.5);
    const c64 w = 2.0 * complex_log<f64>(a + b);
    return {static_cast<T>(w.re), static_cast<T>(w.im)};
}

template <typename T> Complex<T> complex_atanh(Complex<T> z) noexcept {
    const c64 zd(as<f64>(z.re), as<f64>(z.im));
    const c64 w = 0.5 * (complex_log<f64>(1.0 + zd) - complex_log<f64>(1.0 - zd));
    return {static_cast<T>(w.re), static_cast<T>(w.im)};
}

template <typename T> Complex<T> complex_atan(Complex<T> z) noexcept {
    // atan(z) = -i * atanh(i * z)
    const Complex<T> w = complex_atanh(Complex<T>(-z.im, z.re));
    return {w.im, -w.re};
}

} // namespace

f32 abs(c32 z) noexcept { return keel::hypot(z.re, z.im); }
f64 abs(c64 z) noexcept { return keel::hypot(z.re, z.im); }

f32 next_pow2_exp(c32 z) noexcept { return keel::next_pow2_exp(keel::abs(z)); }
f64 next_pow2_exp(c64 z) noexcept { return keel::next_pow2_exp(keel::abs(z)); }

f32 arg(c32 z) noexcept { return keel::atan2(z.im, z.re); }
f64 arg(c64 z) noexcept { return keel::atan2(z.im, z.re); }

c32 polar(f32 r, f32 theta) noexcept { return {r * keel::cos(theta), r * keel::sin(theta)}; }
c64 polar(f64 r, f64 theta) noexcept { return {r * keel::cos(theta), r * keel::sin(theta)}; }

c32 exp(c32 z) noexcept { return complex_exp(z); }
c64 exp(c64 z) noexcept { return complex_exp(z); }
c32 expm1(c32 z) noexcept { return complex_expm1(z); }
c64 expm1(c64 z) noexcept { return complex_expm1(z); }
c32 log(c32 z) noexcept { return complex_log(z); }
c64 log(c64 z) noexcept { return complex_log(z); }
c32 log2(c32 z) noexcept { return complex_log2(z); }
c64 log2(c64 z) noexcept { return complex_log2(z); }
c32 log10(c32 z) noexcept { return complex_log10(z); }
c64 log10(c64 z) noexcept { return complex_log10(z); }
c32 log1p(c32 z) noexcept { return complex_log1p(z); }
c64 log1p(c64 z) noexcept { return complex_log1p(z); }
c32 sqrt(c32 z) noexcept { return complex_sqrt(z); }
c64 sqrt(c64 z) noexcept { return complex_sqrt(z); }
c32 pow(c32 z, c32 w) noexcept { return complex_pow(z, w); }
c64 pow(c64 z, c64 w) noexcept { return complex_pow(z, w); }
c32 pow(c32 z, f32 p) noexcept { return complex_pow_scalar(z, p); }
c64 pow(c64 z, f64 p) noexcept { return complex_pow_scalar(z, p); }
c32 pow(f32 b, c32 w) noexcept { return scalar_pow_complex(b, w); }
c64 pow(f64 b, c64 w) noexcept { return scalar_pow_complex(b, w); }

c32 sin(c32 z) noexcept { return complex_sin(z); }
c64 sin(c64 z) noexcept { return complex_sin(z); }
c32 cos(c32 z) noexcept { return complex_cos(z); }
c64 cos(c64 z) noexcept { return complex_cos(z); }
c32 tan(c32 z) noexcept { return complex_tan(z); }
c64 tan(c64 z) noexcept { return complex_tan(z); }
c32 sinh(c32 z) noexcept { return complex_sinh(z); }
c64 sinh(c64 z) noexcept { return complex_sinh(z); }
c32 cosh(c32 z) noexcept { return complex_cosh(z); }
c64 cosh(c64 z) noexcept { return complex_cosh(z); }
c32 tanh(c32 z) noexcept { return complex_tanh(z); }
c64 tanh(c64 z) noexcept { return complex_tanh(z); }

c32 asin(c32 z) noexcept { return complex_asin(z); }
c64 asin(c64 z) noexcept { return complex_asin(z); }
c32 acos(c32 z) noexcept { return complex_acos(z); }
c64 acos(c64 z) noexcept { return complex_acos(z); }
c32 atan(c32 z) noexcept { return complex_atan(z); }
c64 atan(c64 z) noexcept { return complex_atan(z); }
c32 asinh(c32 z) noexcept { return complex_asinh(z); }
c64 asinh(c64 z) noexcept { return complex_asinh(z); }
c32 acosh(c32 z) noexcept { return complex_acosh(z); }
c64 acosh(c64 z) noexcept { return complex_acosh(z); }
c32 atanh(c32 z) noexcept { return complex_atanh(z); }
c64 atanh(c64 z) noexcept { return complex_atanh(z); }

c32 sinpi(c32 z) noexcept {
    return {keel::sinpi(z.re) * keel::cosh(kPiF * z.im),
            keel::cospi(z.re) * keel::sinh(kPiF * z.im)};
}

c64 sinpi(c64 z) noexcept {
    return {keel::sinpi(z.re) * keel::cosh(kPi * z.im),
            keel::cospi(z.re) * keel::sinh(kPi * z.im)};
}

c32 cospi(c32 z) noexcept {
    return {keel::cospi(z.re) * keel::cosh(kPiF * z.im),
            -keel::sinpi(z.re) * keel::sinh(kPiF * z.im)};
}

c64 cospi(c64 z) noexcept {
    return {keel::cospi(z.re) * keel::cosh(kPi * z.im),
            -keel::sinpi(z.re) * keel::sinh(kPi * z.im)};
}

c64 asin_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= -1.0 && v <= 1.0) return c64(asin(v), 0.0);
    if (v > 1.0) return c64(kHalfPi, -acosh(v));
    return c64(-kHalfPi, acosh(-v));
}

c64 acos_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= -1.0 && v <= 1.0) return c64(acos(v), 0.0);
    if (v > 1.0) return c64(0.0, acosh(v));
    return c64(kPi, -acosh(-v));
}

c64 acosh_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 1.0) return c64(acosh(v), 0.0);
    return acosh(c64(v, 0.0));
}

c64 atanh_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= -1.0 && v <= 1.0) return c64(atanh(v), 0.0);
    return c64(atanh(1.0 / v), v > 0.0 ? kHalfPi : -kHalfPi);
}

c64 atan_branch(c64 z) noexcept {
    if (z.re == 0.0 && abs(z.im) > 1.0) {
        return c64(z.im > 0.0 ? -kHalfPi : kHalfPi, atanh(1.0 / z.im));
    }
    return atan(z);
}

c64 atanh_branch(c64 z) noexcept {
    if (z.im == 0.0 && abs(z.re) > 1.0) {
        return atanh_real_to_complex(z.re);
    }
    return atanh(z);
}

c64 sind(c64 z) noexcept { return sin(z * deg_to_rad(1.0)); }
c64 cosd(c64 z) noexcept { return cos(z * deg_to_rad(1.0)); }
c64 tand(c64 z) noexcept { return tan(z * deg_to_rad(1.0)); }
c64 secd(c64 z) noexcept { return c64(1.0, 0.0) / cos(z * deg_to_rad(1.0)); }
c64 cscd(c64 z) noexcept { return c64(1.0, 0.0) / sin(z * deg_to_rad(1.0)); }
c64 cotd(c64 z) noexcept {
    const c64 rad = z * deg_to_rad(1.0);
    return cos(rad) / sin(rad);
}
c64 asind(c64 z) noexcept { return asin(z) * rad_to_deg(1.0); }
c64 acosd(c64 z) noexcept { return acos(z) * rad_to_deg(1.0); }
c64 atand(c64 z) noexcept { return atan_branch(z) * rad_to_deg(1.0); }
c64 acotd(c64 z) noexcept { return atan(c64(1.0, 0.0) / z) * rad_to_deg(1.0); }

c64 asec_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v <= -1.0 || v >= 1.0) return c64(acos(1.0 / v), 0.0);
    return acos_real_to_complex(1.0 / v);
}

c64 acsc_real_to_complex(f64 v) noexcept {
    if (is_nan(v) || v == 0.0) return c64(asin(1.0 / v), 0.0);
    if (v <= -1.0 || v >= 1.0) return c64(asin(1.0 / v), 0.0);
    return asin_real_to_complex(1.0 / v);
}

c64 asech_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 0.0 && v <= 1.0) return c64(acosh(1.0 / v), 0.0);
    return acosh(c64(1.0 / v, 0.0));
}

c64 acoth_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v <= -1.0 || v >= 1.0) return c64(atanh(1.0 / v), 0.0);
    return atanh_real_to_complex(1.0 / v);
}

c64 asecd_real_to_complex(f64 v) noexcept { return asec_real_to_complex(v) * rad_to_deg(1.0); }
c64 acscd_real_to_complex(f64 v) noexcept { return acsc_real_to_complex(v) * rad_to_deg(1.0); }

c64 sqrt_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 0.0) return c64(sqrt(v), 0.0);
    return c64(0.0, sqrt(-v));
}

c64 log_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 0.0) return c64(log(v), 0.0);
    return c64(log(-v), kPi);
}

c64 log2_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 0.0) return c64(log2(v), 0.0);
    return log2(c64(v, 0.0));
}

c64 log10_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= 0.0) return c64(log10(v), 0.0);
    return log10(c64(v, 0.0));
}

c64 log1p_real_to_complex(f64 v) noexcept {
    if (is_nan(v)) return c64(v, 0.0);
    if (v >= -1.0) return c64(log1p(v), 0.0);
    return c64(log(-(1.0 + v)), kPi);
}

} // namespace keel
