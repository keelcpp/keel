#pragma once

#include "keel/core.h"
#include "keel/memory.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace keel {

// ============================================================================
// 1. Mathematical Constants & Angle Conversions (replaces <numbers>)
// ============================================================================

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T pi = static_cast<T>(3.141592653589793238462643383279502884L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T tau = static_cast<T>(6.283185307179586476925286766559005768L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T half_pi = static_cast<T>(1.570796326794896619231321691639751442L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T inv_pi = static_cast<T>(0.318309886183790671537767526745028724L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T sqrt2 = static_cast<T>(1.414213562373095048801688724209698079L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T inv_sqrt2 = static_cast<T>(0.707106781186547524400844362104849039L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T euler_e = static_cast<T>(2.718281828459045235360287471352662498L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T ln2 = static_cast<T>(0.693147180559945309417232121458176568L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T ln10 = static_cast<T>(2.302585092994045684017991454684364208L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T sqrt_pi = static_cast<T>(1.772453850905516027298167483341145183L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T inv_sqrt_pi = static_cast<T>(0.564189583547756286948079451560772586L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T sqrt_2pi = static_cast<T>(2.506628274631000502415765284811045253L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T inv_sqrt_2pi = static_cast<T>(0.398942280401432677939946059934381868L);

template <typename T>
    requires IsFloatingPoint<T>
inline constexpr T euler_gamma = static_cast<T>(0.577215664901532860606512090082402431L);

inline constexpr f64 kPi = pi<f64>;
inline constexpr f32 kPiF = pi<f32>;
inline constexpr f64 kTau = tau<f64>;
inline constexpr f32 kTauF = tau<f32>;
inline constexpr f64 kHalfPi = half_pi<f64>;
inline constexpr f32 kHalfPiF = half_pi<f32>;
inline constexpr f64 kInvPi = inv_pi<f64>;
inline constexpr f32 kInvPiF = inv_pi<f32>;
inline constexpr f64 kSqrt2 = sqrt2<f64>;
inline constexpr f32 kSqrt2F = sqrt2<f32>;
inline constexpr f64 kInvSqrt2 = inv_sqrt2<f64>;
inline constexpr f32 kInvSqrt2F = inv_sqrt2<f32>;
inline constexpr f64 kE = euler_e<f64>;
inline constexpr f32 kEF = euler_e<f32>;
inline constexpr f64 kLn2 = ln2<f64>;
inline constexpr f32 kLn2F = ln2<f32>;
inline constexpr f64 kLn10 = ln10<f64>;
inline constexpr f32 kLn10F = ln10<f32>;
inline constexpr f64 kSqrtPi = sqrt_pi<f64>;
inline constexpr f32 kSqrtPiF = sqrt_pi<f32>;
inline constexpr f64 kInvSqrtPi = inv_sqrt_pi<f64>;
inline constexpr f32 kInvSqrtPiF = inv_sqrt_pi<f32>;
inline constexpr f64 kSqrt2Pi = sqrt_2pi<f64>;
inline constexpr f32 kSqrt2PiF = sqrt_2pi<f32>;
inline constexpr f64 kInvSqrt2Pi = inv_sqrt_2pi<f64>;
inline constexpr f32 kInvSqrt2PiF = inv_sqrt_2pi<f32>;
inline constexpr f64 kEulerGamma = euler_gamma<f64>;
inline constexpr f32 kEulerGammaF = euler_gamma<f32>;

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T deg_to_rad(T deg) noexcept {
    return deg * (pi<T> / static_cast<T>(180));
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T rad_to_deg(T rad) noexcept {
    return rad * (static_cast<T>(180) / pi<T>);
}

// ============================================================================
// 2. IEEE-754 Special Value Shorthands (Limits<T> lives in "keel/core.h")
// ============================================================================

inline constexpr f64 kNaN = Limits<f64>::quiet_nan();
inline constexpr f32 kNaNF = Limits<f32>::quiet_nan();
inline constexpr f64 kInf = Limits<f64>::infinity();
inline constexpr f32 kInfF = Limits<f32>::infinity();

// ============================================================================
// 3. Sign, Magnitude & IEEE-754 Classification
// ============================================================================

[[nodiscard]] constexpr bool is_nan(f32 x) noexcept {
    return (__builtin_bit_cast(u32, x) & 0x7FFFFFFFu) > 0x7F800000u;
}

[[nodiscard]] constexpr bool is_nan(f64 x) noexcept {
    return (__builtin_bit_cast(u64, x) & 0x7FFFFFFFFFFFFFFFULL) > 0x7FF0000000000000ULL;
}

[[nodiscard]] constexpr bool is_inf(f32 x) noexcept {
    return (__builtin_bit_cast(u32, x) & 0x7FFFFFFFu) == 0x7F800000u;
}

[[nodiscard]] constexpr bool is_inf(f64 x) noexcept {
    return (__builtin_bit_cast(u64, x) & 0x7FFFFFFFFFFFFFFFULL) == 0x7FF0000000000000ULL;
}

[[nodiscard]] constexpr bool is_finite(f32 x) noexcept {
    return (__builtin_bit_cast(u32, x) & 0x7F800000u) != 0x7F800000u;
}

[[nodiscard]] constexpr bool is_finite(f64 x) noexcept {
    return (__builtin_bit_cast(u64, x) & 0x7FF0000000000000ULL) != 0x7FF0000000000000ULL;
}

template <typename T>
    requires IsIntegral<T>
[[nodiscard]] constexpr bool is_nan(T) noexcept {
    return false;
}

template <typename T>
    requires IsIntegral<T>
[[nodiscard]] constexpr bool is_inf(T) noexcept {
    return false;
}

template <typename T>
    requires IsIntegral<T>
[[nodiscard]] constexpr bool is_finite(T) noexcept {
    return true;
}

[[nodiscard]] constexpr bool signbit(f32 x) noexcept {
    return (__builtin_bit_cast(u32, x) >> 31) != 0u;
}

[[nodiscard]] constexpr bool signbit(f64 x) noexcept {
    return (__builtin_bit_cast(u64, x) >> 63) != 0ULL;
}

[[nodiscard]] constexpr f32 copysign(f32 mag, f32 sgn) noexcept {
    const u32 m = __builtin_bit_cast(u32, mag) & 0x7FFFFFFFu;
    const u32 s = __builtin_bit_cast(u32, sgn) & 0x80000000u;
    return __builtin_bit_cast(f32, m | s);
}

[[nodiscard]] constexpr f64 copysign(f64 mag, f64 sgn) noexcept {
    const u64 m = __builtin_bit_cast(u64, mag) & 0x7FFFFFFFFFFFFFFFULL;
    const u64 s = __builtin_bit_cast(u64, sgn) & 0x8000000000000000ULL;
    return __builtin_bit_cast(f64, m | s);
}

template <typename T>
    requires(IsSigned<T> && IsIntegral<T>)
[[nodiscard]] constexpr T abs(T x) noexcept {
    return (x < static_cast<T>(0)) ? static_cast<T>(0ULL - as<u64>(x)) : x;
}

[[nodiscard]] constexpr f32 abs(f32 x) noexcept {
    return __builtin_bit_cast(f32, __builtin_bit_cast(u32, x) & 0x7FFFFFFFu);
}

[[nodiscard]] constexpr f64 abs(f64 x) noexcept {
    return __builtin_bit_cast(f64, __builtin_bit_cast(u64, x) & 0x7FFFFFFFFFFFFFFFULL);
}

namespace detail {

[[nodiscard]] constexpr i32 msb_index_u32(u32 x) noexcept {
    if (!__builtin_is_constant_evaluated()) {
#if defined(__clang__) || defined(__GNUC__)
        return 31 - as<i32>(__builtin_clz(x));
#endif
    }
    i32 msb = 0;
    if ((x >> 16) != 0u) { msb += 16; x >>= 16; }
    if ((x >> 8) != 0u) { msb += 8; x >>= 8; }
    if ((x >> 4) != 0u) { msb += 4; x >>= 4; }
    if ((x >> 2) != 0u) { msb += 2; x >>= 2; }
    if ((x >> 1) != 0u) { msb += 1; }
    return msb;
}

[[nodiscard]] constexpr i32 msb_index_u64(u64 x) noexcept {
    if (!__builtin_is_constant_evaluated()) {
#if defined(__clang__) || defined(__GNUC__)
        return 63 - as<i32>(__builtin_clzll(x));
#endif
    }
    const u32 hi = as<u32>(x >> 32);
    return (hi != 0u) ? (32 + msb_index_u32(hi)) : msb_index_u32(as<u32>(x));
}

} // namespace detail

[[nodiscard]] constexpr f32 next_pow2_exp(f32 x) noexcept {
    const u32 bits = __builtin_bit_cast(u32, x) & 0x7FFFFFFFu;
    if (bits == 0u) return 0.0f;
    if (bits >= 0x7F800000u) return __builtin_bit_cast(f32, bits);
    const i32 exp_raw = as<i32>(bits >> 23);
    const u32 mant = bits & 0x007FFFFFu;
    if (exp_raw != 0) {
        return as<f32>((exp_raw - 127) + (mant != 0u ? 1 : 0));
    }
    const i32 msb = detail::msb_index_u32(mant);
    const i32 exact = ((mant & (mant - 1u)) == 0u) ? 0 : 1;
    return as<f32>((msb - 149) + exact);
}

[[nodiscard]] constexpr f64 next_pow2_exp(f64 x) noexcept {
    const u64 bits = __builtin_bit_cast(u64, x) & 0x7FFFFFFFFFFFFFFFULL;
    if (bits == 0ULL) return 0.0;
    if (bits >= 0x7FF0000000000000ULL) return __builtin_bit_cast(f64, bits);
    const i32 exp_raw = as<i32>(bits >> 52);
    const u64 mant = bits & 0x000FFFFFFFFFFFFFULL;
    if (exp_raw != 0) {
        return as<f64>((exp_raw - 1023) + (mant != 0ULL ? 1 : 0));
    }
    const i32 msb = detail::msb_index_u64(mant);
    const i32 exact = ((mant & (mant - 1ULL)) == 0ULL) ? 0 : 1;
    return as<f64>((msb - 1074) + exact);
}

[[nodiscard]] constexpr f32 ulp(f32 x) noexcept {
    const u32 bits = __builtin_bit_cast(u32, x) & 0x7FFFFFFFu;
    if (bits >= 0x7F800000u) return kNaNF;
    const i32 exp_raw = as<i32>(bits >> 23);
    if (exp_raw > 23) return __builtin_bit_cast(f32, as<u32>(exp_raw - 23) << 23);
    if (exp_raw == 0) return __builtin_bit_cast(f32, u32{1});
    return __builtin_bit_cast(f32, u32{1} << as<u32>(exp_raw - 1));
}

[[nodiscard]] constexpr f64 ulp(f64 x) noexcept {
    const u64 bits = __builtin_bit_cast(u64, x) & 0x7FFFFFFFFFFFFFFFULL;
    if (bits >= 0x7FF0000000000000ULL) return kNaN;
    const i32 exp_raw = as<i32>(bits >> 52);
    if (exp_raw > 52) return __builtin_bit_cast(f64, as<u64>(exp_raw - 52) << 52);
    if (exp_raw == 0) return __builtin_bit_cast(f64, u64{1});
    return __builtin_bit_cast(f64, u64{1} << as<u32>(exp_raw - 1));
}

[[nodiscard]] constexpr f32 fmin(f32 a, f32 b) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_fminf(a, b);
    }
#endif
    if (is_nan(a)) return b;
    if (is_nan(b)) return a;
    if (a == 0.0f && b == 0.0f) return signbit(a) ? a : b;
    return (a < b) ? a : b;
}

[[nodiscard]] constexpr f64 fmin(f64 a, f64 b) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_fmin(a, b);
    }
#endif
    if (is_nan(a)) return b;
    if (is_nan(b)) return a;
    if (a == 0.0 && b == 0.0) return signbit(a) ? a : b;
    return (a < b) ? a : b;
}

[[nodiscard]] constexpr f32 fmax(f32 a, f32 b) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_fmaxf(a, b);
    }
#endif
    if (is_nan(a)) return b;
    if (is_nan(b)) return a;
    if (a == 0.0f && b == 0.0f) return signbit(a) ? b : a;
    return (a > b) ? a : b;
}

[[nodiscard]] constexpr f64 fmax(f64 a, f64 b) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_fmax(a, b);
    }
#endif
    if (is_nan(a)) return b;
    if (is_nan(b)) return a;
    if (a == 0.0 && b == 0.0) return signbit(a) ? b : a;
    return (a > b) ? a : b;
}

template <typename T>
    requires(IsIntegral<T> || IsFloatingPoint<T>)
[[nodiscard]] constexpr T sqr(T x) noexcept {
    return x * x;
}

template <typename T>
    requires(IsSigned<T> && (IsIntegral<T> || IsFloatingPoint<T>))
[[nodiscard]] constexpr T sign(T x) noexcept {
    return static_cast<T>((static_cast<T>(0) < x) - (x < static_cast<T>(0)));
}

// ============================================================================
// 4. IEEE-754 Floating-Point Rounding (constexpr + hardware-inlined runtime)
// ============================================================================

[[nodiscard]] constexpr f32 trunc(f32 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_truncf(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 8388608.0f) return x;
    const f32 r = as<f32>(as<i32>(x));
    return (r == 0.0f) ? copysign(0.0f, x) : r;
}

[[nodiscard]] constexpr f64 trunc(f64 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_trunc(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 4503599627370496.0) return x;
    const f64 r = as<f64>(as<i64>(x));
    return (r == 0.0) ? copysign(0.0, x) : r;
}

[[nodiscard]] constexpr f32 floor(f32 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_floorf(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 8388608.0f) return x;
    const f32 t = trunc(x);
    return (t > x) ? (t - 1.0f) : t;
}

[[nodiscard]] constexpr f64 floor(f64 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_floor(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 4503599627370496.0) return x;
    const f64 t = trunc(x);
    return (t > x) ? (t - 1.0) : t;
}

[[nodiscard]] constexpr f32 ceil(f32 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_ceilf(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 8388608.0f) return x;
    const f32 t = trunc(x);
    return (t < x) ? (t + 1.0f) : t;
}

[[nodiscard]] constexpr f64 ceil(f64 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_ceil(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 4503599627370496.0) return x;
    const f64 t = trunc(x);
    return (t < x) ? (t + 1.0) : t;
}

[[nodiscard]] constexpr f32 round(f32 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_roundf(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 8388608.0f) return x;
    const f32 t = trunc(x);
    const f32 diff = x - t;
    if (diff >= 0.5f) return t + 1.0f;
    if (diff <= -0.5f) return t - 1.0f;
    return t;
}

[[nodiscard]] constexpr f64 round(f64 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    if (!__builtin_is_constant_evaluated()) {
        return __builtin_round(x);
    }
#endif
    if (!is_finite(x) || abs(x) >= 4503599627370496.0) return x;
    const f64 t = trunc(x);
    const f64 diff = x - t;
    if (diff >= 0.5) return t + 1.0;
    if (diff <= -0.5) return t - 1.0;
    return t;
}

[[nodiscard]] constexpr f32 fract(f32 x) noexcept {
    return x - floor(x);
}

[[nodiscard]] constexpr f64 fract(f64 x) noexcept {
    return x - floor(x);
}

[[nodiscard]] constexpr bool is_integer(f32 x) noexcept {
    return is_finite(x) && trunc(x) == x;
}

[[nodiscard]] constexpr bool is_integer(f64 x) noexcept {
    return is_finite(x) && trunc(x) == x;
}

// ============================================================================
// 5. UB-Free Exact Integer Rounding (replaces C long/long long lround/llround)
// ============================================================================

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i32 round_i32(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 2147483647.0) return Limits<i32>::kMax;
    if (d <= -2147483648.0) return Limits<i32>::kMin;
    const i32 t = as<i32>(d);
    const f64 frac = d - as<f64>(t);
    if (frac >= 0.5) return t + 1;
    if (frac <= -0.5) return t - 1;
    return t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i64 round_i64(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 9223372036854775808.0) return Limits<i64>::kMax;
    if (d <= -9223372036854775808.0) return Limits<i64>::kMin;
    if (abs(d) >= 4503599627370496.0) return as<i64>(d);
    const i64 t = as<i64>(d);
    const f64 frac = d - as<f64>(t);
    if (frac >= 0.5) return t + 1;
    if (frac <= -0.5) return t - 1;
    return t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr u64 round_u64(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d) || d <= 0.0) return 0ULL;
    if (d >= 18446744073709551616.0) return Limits<u64>::kMax;
    if (d >= 4503599627370496.0) return as<u64>(d);
    const u64 t = as<u64>(d);
    return ((d - as<f64>(t)) >= 0.5) ? (t + 1ULL) : t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr u32 round_u32(T x) noexcept {
    const u64 r = round_u64(x);
    return (r > Limits<u32>::kMax) ? Limits<u32>::kMax : as<u32>(r);
}

// Generic round-to-nearest (ties away from zero) with saturation to [Limits<Int>::kMin, Limits<Int>::kMax]; NaN -> 0.
template <typename Int, typename Float>
    requires(IsIntegral<Int> && !IsSame<RemoveCv<Int>, bool> && IsFloatingPoint<Float>)
[[nodiscard]] constexpr RemoveCv<Int> round_sat(Float x) noexcept {
    using CleanInt = RemoveCv<Int>;
    if constexpr (IsUnsigned<CleanInt>) {
        const u64 r = round_u64(x);
        return (r > as<u64>(Limits<CleanInt>::kMax)) ? Limits<CleanInt>::kMax : static_cast<CleanInt>(r);
    } else {
        const i64 r = round_i64(x);
        if (r < as<i64>(Limits<CleanInt>::kMin)) return Limits<CleanInt>::kMin;
        if (r > as<i64>(Limits<CleanInt>::kMax)) return Limits<CleanInt>::kMax;
        return static_cast<CleanInt>(r);
    }
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i32 floor_i32(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 2147483647.0) return Limits<i32>::kMax;
    if (d <= -2147483648.0) return Limits<i32>::kMin;
    const i32 t = as<i32>(d);
    return (as<f64>(t) > d) ? (t - 1) : t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i64 floor_i64(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 9223372036854775808.0) return Limits<i64>::kMax;
    if (d <= -9223372036854775808.0) return Limits<i64>::kMin;
    if (abs(d) >= 4503599627370496.0) return as<i64>(d);
    const i64 t = as<i64>(d);
    return (as<f64>(t) > d) ? (t - 1) : t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i32 ceil_i32(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 2147483647.0) return Limits<i32>::kMax;
    if (d <= -2147483648.0) return Limits<i32>::kMin;
    const i32 t = as<i32>(d);
    return (as<f64>(t) < d) ? (t + 1) : t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr i64 ceil_i64(T x) noexcept {
    const f64 d = as<f64>(x);
    if (is_nan(d)) return 0;
    if (d >= 9223372036854775808.0) return Limits<i64>::kMax;
    if (d <= -9223372036854775808.0) return Limits<i64>::kMin;
    if (abs(d) >= 4503599627370496.0) return as<i64>(d);
    const i64 t = as<i64>(d);
    return (as<f64>(t) < d) ? (t + 1) : t;
}

// ============================================================================
// 6. Elementary Scalar Math (f32 / f64, zero <cmath> in header)
// ============================================================================

#if defined(__GNUC__) || defined(__clang__)

[[nodiscard]] inline f32 sqrt(f32 x) noexcept { return __builtin_sqrtf(x); }
[[nodiscard]] inline f64 sqrt(f64 x) noexcept { return __builtin_sqrt(x); }
[[nodiscard]] inline f32 cbrt(f32 x) noexcept { return __builtin_cbrtf(x); }
[[nodiscard]] inline f64 cbrt(f64 x) noexcept { return __builtin_cbrt(x); }
[[nodiscard]] inline f32 hypot(f32 x, f32 y) noexcept { return __builtin_hypotf(x, y); }
[[nodiscard]] inline f64 hypot(f64 x, f64 y) noexcept { return __builtin_hypot(x, y); }
[[nodiscard]] inline f32 pow(f32 b, f32 e) noexcept { return __builtin_powf(b, e); }
[[nodiscard]] inline f64 pow(f64 b, f64 e) noexcept { return __builtin_pow(b, e); }
[[nodiscard]] inline f32 fma(f32 a, f32 b, f32 c) noexcept { return __builtin_fmaf(a, b, c); }
[[nodiscard]] inline f64 fma(f64 a, f64 b, f64 c) noexcept { return __builtin_fma(a, b, c); }
[[nodiscard]] inline f32 fmod(f32 x, f32 y) noexcept { return __builtin_fmodf(x, y); }
[[nodiscard]] inline f64 fmod(f64 x, f64 y) noexcept { return __builtin_fmod(x, y); }
[[nodiscard]] inline f32 remainder(f32 x, f32 y) noexcept { return __builtin_remainderf(x, y); }
[[nodiscard]] inline f64 remainder(f64 x, f64 y) noexcept { return __builtin_remainder(x, y); }

[[nodiscard]] inline f32 exp(f32 x) noexcept { return __builtin_expf(x); }
[[nodiscard]] inline f64 exp(f64 x) noexcept { return __builtin_exp(x); }
[[nodiscard]] inline f32 exp2(f32 x) noexcept { return __builtin_exp2f(x); }
[[nodiscard]] inline f64 exp2(f64 x) noexcept { return __builtin_exp2(x); }
[[nodiscard]] inline f32 expm1(f32 x) noexcept { return __builtin_expm1f(x); }
[[nodiscard]] inline f64 expm1(f64 x) noexcept { return __builtin_expm1(x); }

[[nodiscard]] inline f32 log(f32 x) noexcept { return __builtin_logf(x); }
[[nodiscard]] inline f64 log(f64 x) noexcept { return __builtin_log(x); }
[[nodiscard]] inline f32 log2(f32 x) noexcept { return __builtin_log2f(x); }
[[nodiscard]] inline f64 log2(f64 x) noexcept { return __builtin_log2(x); }
[[nodiscard]] inline f32 log10(f32 x) noexcept { return __builtin_log10f(x); }
[[nodiscard]] inline f64 log10(f64 x) noexcept { return __builtin_log10(x); }
[[nodiscard]] inline f32 log1p(f32 x) noexcept { return __builtin_log1pf(x); }
[[nodiscard]] inline f64 log1p(f64 x) noexcept { return __builtin_log1p(x); }

[[nodiscard]] inline f32 sin(f32 x) noexcept { return __builtin_sinf(x); }
[[nodiscard]] inline f64 sin(f64 x) noexcept { return __builtin_sin(x); }
[[nodiscard]] inline f32 cos(f32 x) noexcept { return __builtin_cosf(x); }
[[nodiscard]] inline f64 cos(f64 x) noexcept { return __builtin_cos(x); }
[[nodiscard]] inline f32 tan(f32 x) noexcept { return __builtin_tanf(x); }
[[nodiscard]] inline f64 tan(f64 x) noexcept { return __builtin_tan(x); }

[[nodiscard]] inline f32 asin(f32 x) noexcept { return __builtin_asinf(x); }
[[nodiscard]] inline f64 asin(f64 x) noexcept { return __builtin_asin(x); }
[[nodiscard]] inline f32 acos(f32 x) noexcept { return __builtin_acosf(x); }
[[nodiscard]] inline f64 acos(f64 x) noexcept { return __builtin_acos(x); }
[[nodiscard]] inline f32 atan(f32 x) noexcept { return __builtin_atanf(x); }
[[nodiscard]] inline f64 atan(f64 x) noexcept { return __builtin_atan(x); }
[[nodiscard]] inline f32 atan2(f32 y, f32 x) noexcept { return __builtin_atan2f(y, x); }
[[nodiscard]] inline f64 atan2(f64 y, f64 x) noexcept { return __builtin_atan2(y, x); }

[[nodiscard]] inline f32 sinh(f32 x) noexcept { return __builtin_sinhf(x); }
[[nodiscard]] inline f64 sinh(f64 x) noexcept { return __builtin_sinh(x); }
[[nodiscard]] inline f32 cosh(f32 x) noexcept { return __builtin_coshf(x); }
[[nodiscard]] inline f64 cosh(f64 x) noexcept { return __builtin_cosh(x); }
[[nodiscard]] inline f32 tanh(f32 x) noexcept { return __builtin_tanhf(x); }
[[nodiscard]] inline f64 tanh(f64 x) noexcept { return __builtin_tanh(x); }

[[nodiscard]] inline f32 asinh(f32 x) noexcept { return __builtin_asinhf(x); }
[[nodiscard]] inline f64 asinh(f64 x) noexcept { return __builtin_asinh(x); }
[[nodiscard]] inline f32 acosh(f32 x) noexcept { return __builtin_acoshf(x); }
[[nodiscard]] inline f64 acosh(f64 x) noexcept { return __builtin_acosh(x); }
[[nodiscard]] inline f32 atanh(f32 x) noexcept { return __builtin_atanhf(x); }
[[nodiscard]] inline f64 atanh(f64 x) noexcept { return __builtin_atanh(x); }

[[nodiscard]] inline f32 erf(f32 x) noexcept { return __builtin_erff(x); }
[[nodiscard]] inline f64 erf(f64 x) noexcept { return __builtin_erf(x); }
[[nodiscard]] inline f32 erfc(f32 x) noexcept { return __builtin_erfcf(x); }
[[nodiscard]] inline f64 erfc(f64 x) noexcept { return __builtin_erfc(x); }
[[nodiscard]] inline f32 tgamma(f32 x) noexcept { return __builtin_tgammaf(x); }
[[nodiscard]] inline f64 tgamma(f64 x) noexcept { return __builtin_tgamma(x); }
[[nodiscard]] inline f32 lgamma(f32 x) noexcept { return __builtin_lgammaf(x); }
[[nodiscard]] inline f64 lgamma(f64 x) noexcept { return __builtin_lgamma(x); }
[[nodiscard]] inline f32 nextafter(f32 from, f32 to) noexcept { return __builtin_nextafterf(from, to); }
[[nodiscard]] inline f64 nextafter(f64 from, f64 to) noexcept { return __builtin_nextafter(from, to); }
[[nodiscard]] inline f32 nearbyint(f32 x) noexcept { return __builtin_nearbyintf(x); }
[[nodiscard]] inline f64 nearbyint(f64 x) noexcept { return __builtin_nearbyint(x); }
[[nodiscard]] inline f32 rint(f32 x) noexcept { return __builtin_rintf(x); }
[[nodiscard]] inline f64 rint(f64 x) noexcept { return __builtin_rint(x); }
[[nodiscard]] inline f32 fdim(f32 x, f32 y) noexcept { return __builtin_fdimf(x, y); }
[[nodiscard]] inline f64 fdim(f64 x, f64 y) noexcept { return __builtin_fdim(x, y); }

[[nodiscard]] inline f32 ldexp(f32 x, i32 exp_val) noexcept { return __builtin_ldexpf(x, as<int>(exp_val)); } // keel-lint: ignore
[[nodiscard]] inline f64 ldexp(f64 x, i32 exp_val) noexcept { return __builtin_ldexp(x, as<int>(exp_val)); } // keel-lint: ignore

[[nodiscard]] inline f32 frexp(f32 x, i32* exp_out) noexcept {
    int e = 0; // keel-lint: ignore
    const f32 m = __builtin_frexpf(x, &e);
    if (exp_out) *exp_out = as<i32>(e);
    return m;
}

[[nodiscard]] inline f64 frexp(f64 x, i32* exp_out) noexcept {
    int e = 0; // keel-lint: ignore
    const f64 m = __builtin_frexp(x, &e);
    if (exp_out) *exp_out = as<i32>(e);
    return m;
}

[[nodiscard]] inline f32 modf(f32 x, f32* iptr) noexcept {
    f32 ip = 0.0f;
    const f32 frac = __builtin_modff(x, &ip);
    if (iptr) *iptr = ip;
    return frac;
}

[[nodiscard]] inline f64 modf(f64 x, f64* iptr) noexcept {
    f64 ip = 0.0;
    const f64 frac = __builtin_modf(x, &ip);
    if (iptr) *iptr = ip;
    return frac;
}

#else

[[nodiscard]] f32 sqrt(f32 x) noexcept;
[[nodiscard]] f64 sqrt(f64 x) noexcept;
[[nodiscard]] f32 cbrt(f32 x) noexcept;
[[nodiscard]] f64 cbrt(f64 x) noexcept;
[[nodiscard]] f32 hypot(f32 x, f32 y) noexcept;
[[nodiscard]] f64 hypot(f64 x, f64 y) noexcept;
[[nodiscard]] f32 pow(f32 b, f32 e) noexcept;
[[nodiscard]] f64 pow(f64 b, f64 e) noexcept;
[[nodiscard]] f32 fma(f32 a, f32 b, f32 c) noexcept;
[[nodiscard]] f64 fma(f64 a, f64 b, f64 c) noexcept;
[[nodiscard]] f32 fmod(f32 x, f32 y) noexcept;
[[nodiscard]] f64 fmod(f64 x, f64 y) noexcept;
[[nodiscard]] f32 remainder(f32 x, f32 y) noexcept;
[[nodiscard]] f64 remainder(f64 x, f64 y) noexcept;

[[nodiscard]] f32 exp(f32 x) noexcept;
[[nodiscard]] f64 exp(f64 x) noexcept;
[[nodiscard]] f32 exp2(f32 x) noexcept;
[[nodiscard]] f64 exp2(f64 x) noexcept;
[[nodiscard]] f32 expm1(f32 x) noexcept;
[[nodiscard]] f64 expm1(f64 x) noexcept;

[[nodiscard]] f32 log(f32 x) noexcept;
[[nodiscard]] f64 log(f64 x) noexcept;
[[nodiscard]] f32 log2(f32 x) noexcept;
[[nodiscard]] f64 log2(f64 x) noexcept;
[[nodiscard]] f32 log10(f32 x) noexcept;
[[nodiscard]] f64 log10(f64 x) noexcept;
[[nodiscard]] f32 log1p(f32 x) noexcept;
[[nodiscard]] f64 log1p(f64 x) noexcept;

[[nodiscard]] f32 sin(f32 x) noexcept;
[[nodiscard]] f64 sin(f64 x) noexcept;
[[nodiscard]] f32 cos(f32 x) noexcept;
[[nodiscard]] f64 cos(f64 x) noexcept;
[[nodiscard]] f32 tan(f32 x) noexcept;
[[nodiscard]] f64 tan(f64 x) noexcept;

[[nodiscard]] f32 asin(f32 x) noexcept;
[[nodiscard]] f64 asin(f64 x) noexcept;
[[nodiscard]] f32 acos(f32 x) noexcept;
[[nodiscard]] f64 acos(f64 x) noexcept;
[[nodiscard]] f32 atan(f32 x) noexcept;
[[nodiscard]] f64 atan(f64 x) noexcept;
[[nodiscard]] f32 atan2(f32 y, f32 x) noexcept;
[[nodiscard]] f64 atan2(f64 y, f64 x) noexcept;

[[nodiscard]] f32 sinh(f32 x) noexcept;
[[nodiscard]] f64 sinh(f64 x) noexcept;
[[nodiscard]] f32 cosh(f32 x) noexcept;
[[nodiscard]] f64 cosh(f64 x) noexcept;
[[nodiscard]] f32 tanh(f32 x) noexcept;
[[nodiscard]] f64 tanh(f64 x) noexcept;

[[nodiscard]] f32 asinh(f32 x) noexcept;
[[nodiscard]] f64 asinh(f64 x) noexcept;
[[nodiscard]] f32 acosh(f32 x) noexcept;
[[nodiscard]] f64 acosh(f64 x) noexcept;
[[nodiscard]] f32 atanh(f32 x) noexcept;
[[nodiscard]] f64 atanh(f64 x) noexcept;

[[nodiscard]] f32 erf(f32 x) noexcept;
[[nodiscard]] f64 erf(f64 x) noexcept;
[[nodiscard]] f32 erfc(f32 x) noexcept;
[[nodiscard]] f64 erfc(f64 x) noexcept;
[[nodiscard]] f32 tgamma(f32 x) noexcept;
[[nodiscard]] f64 tgamma(f64 x) noexcept;
[[nodiscard]] f32 lgamma(f32 x) noexcept;
[[nodiscard]] f64 lgamma(f64 x) noexcept;
[[nodiscard]] f32 nextafter(f32 from, f32 to) noexcept;
[[nodiscard]] f64 nextafter(f64 from, f64 to) noexcept;
[[nodiscard]] f32 nearbyint(f32 x) noexcept;
[[nodiscard]] f64 nearbyint(f64 x) noexcept;
[[nodiscard]] f32 rint(f32 x) noexcept;
[[nodiscard]] f64 rint(f64 x) noexcept;
[[nodiscard]] f32 fdim(f32 x, f32 y) noexcept;
[[nodiscard]] f64 fdim(f64 x, f64 y) noexcept;

[[nodiscard]] f32 ldexp(f32 x, i32 exp_val) noexcept;
[[nodiscard]] f64 ldexp(f64 x, i32 exp_val) noexcept;
[[nodiscard]] f32 frexp(f32 x, i32* exp_out) noexcept;
[[nodiscard]] f64 frexp(f64 x, i32* exp_out) noexcept;
[[nodiscard]] f32 modf(f32 x, f32* iptr) noexcept;
[[nodiscard]] f64 modf(f64 x, f64* iptr) noexcept;

#endif

// ============================================================================
// 7. Accurate Pi-Scaled, Degree & Angle-Wrapping Scalar Math
// ============================================================================

inline void sincos(f32 x, f32& out_sin, f32& out_cos) noexcept {
    out_sin = sin(x);
    out_cos = cos(x);
}

inline void sincos(f64 x, f64& out_sin, f64& out_cos) noexcept {
    out_sin = sin(x);
    out_cos = cos(x);
}

namespace detail {

inline constexpr f64 kSinpiPolyO[8] = {
     9.94480387626843774090208e-16,
    -3.89796226062932799164047e-13,
     1.150115825399960352669010e-10,
    -2.46113695010446974953590e-08,
     3.590860448590527540050620e-06,
    -0.000325991886927389905997954,
     0.0158543442438155018914259,
    -0.308425137534042437259529,
};

inline constexpr f64 kSinpiPolyE[8] = {
    -2.02461120785182399295868e-14,
     6.948218305801794613277840e-12,
    -1.75724749952853179952664e-09,
     3.133616889668683928784220e-07,
    -3.65762041821615519203610e-05,
     0.0024903945701927185027435600,
    -0.0807455121882807852484731,
     0.785398163397448278999491,
};

inline constexpr f64 kSinpiIntThreshold = 9007199254740992.0;

[[nodiscard]] inline f64 sinpi_poly(bool odd_octant, f64 s) noexcept {
    const f64* c = odd_octant ? kSinpiPolyO : kSinpiPolyE;
    f64 r = c[0];
    for (i32 k = 1; k < 8; ++k) {
        r = fma(r, s, c[k]);
    }
    return r;
}

[[nodiscard]] inline i64 sinpi_octant(f64 u) noexcept {
    i64 q = as<i64>(u);
    q += (q < 0) ? 0 : 1;
    return q & ~as<i64>(1);
}

template <typename T>
[[nodiscard]] inline T wrap_mod_pos(T x, T period) noexcept {
    return x - floor(x / period) * period;
}

template <typename T>
[[nodiscard]] inline T wrap_to_upper(T x, T period) noexcept {
    const bool pos = x > as<T>(0);
    T m = wrap_mod_pos(x, period);
    if (m == as<T>(0) && pos) {
        m = period;
    }
    return m;
}

template <typename T>
[[nodiscard]] inline T wrap_to_sym(T x, T half, T period) noexcept {
    if (x < -half || half < x) {
        return wrap_to_upper(x + half, period) - half;
    }
    return x;
}

} // namespace detail

[[nodiscard]] inline f64 sinpi(f64 x) noexcept {
    if (is_nan(x)) return x;
    if (is_inf(x)) return kNaN;
    if (abs(x) >= detail::kSinpiIntThreshold) return copysign(0.0, x);

    const f64 u = x * 4.0;
    const i64 q = detail::sinpi_octant(u);
    const bool o = (q & 2) != 0;
    const f64 t = u - as<f64>(q);
    const f64 s = t * t;

    f64 r = detail::sinpi_poly(o, s) * (o ? s : t);
    if (o) r += 1.0;
    r = (q & 4) ? -r : r;
    return (r == 0.0) ? copysign(0.0, x) : r;
}

[[nodiscard]] inline f64 cospi(f64 x) noexcept {
    if (is_nan(x)) return x;
    if (is_inf(x)) return kNaN;
    if (abs(x) >= detail::kSinpiIntThreshold) return 1.0;

    const f64 u = x * 4.0;
    const i64 q = detail::sinpi_octant(u);
    const bool o = (q & 2) == 0;
    const f64 t = u - as<f64>(q);
    const f64 s = t * t;

    f64 r = detail::sinpi_poly(o, s) * (o ? s : t);
    if (o) r += 1.0;
    r = ((q + 2) & 4) ? -r : r;
    return (r == 0.0) ? 0.0 : r;
}

[[nodiscard]] inline f32 sinpi(f32 x) noexcept {
    if (is_nan(x)) return x;
    if (is_inf(x)) return kNaNF;
    return as<f32>(sinpi(as<f64>(x)));
}

[[nodiscard]] inline f32 cospi(f32 x) noexcept {
    if (is_nan(x)) return x;
    if (is_inf(x)) return kNaNF;
    return as<f32>(cospi(as<f64>(x)));
}

[[nodiscard]] inline f64 sind(f64 x) noexcept {
    if (!is_finite(x)) return kNaN;
    const f64 xr = fmod(x, 360.0);
    if (xr == 0.0 || xr == 180.0 || xr == -180.0) return (xr == 0.0) ? xr : 0.0;
    if (xr == 90.0 || xr == -270.0) return 1.0;
    if (xr == -90.0 || xr == 270.0) return -1.0;
    return sin(deg_to_rad(xr));
}

[[nodiscard]] inline f32 sind(f32 x) noexcept {
    if (!is_finite(x)) return kNaNF;
    return as<f32>(sind(as<f64>(x)));
}

[[nodiscard]] inline f64 cosd(f64 x) noexcept {
    if (!is_finite(x)) return kNaN;
    const f64 xr = fmod(x, 360.0);
    if (xr == 90.0 || xr == -90.0 || xr == 270.0 || xr == -270.0) return 0.0;
    if (xr == 0.0) return 1.0;
    if (xr == 180.0 || xr == -180.0) return -1.0;
    return cos(deg_to_rad(xr));
}

[[nodiscard]] inline f32 cosd(f32 x) noexcept {
    if (!is_finite(x)) return kNaNF;
    return as<f32>(cosd(as<f64>(x)));
}

[[nodiscard]] inline f64 tand(f64 x) noexcept {
    if (!is_finite(x)) return kNaN;
    const f64 xr = fmod(x, 360.0);
    if (xr == 0.0 || xr == 180.0 || xr == -180.0) return (xr == 0.0) ? xr : 0.0;
    if (xr == 90.0 || xr == 270.0) return kInf;
    if (xr == -90.0 || xr == -270.0) return -kInf;
    if (xr == 45.0 || xr == 225.0 || xr == -135.0 || xr == -315.0) return 1.0;
    if (xr == -45.0 || xr == -225.0 || xr == 135.0 || xr == 315.0) return -1.0;
    return tan(deg_to_rad(xr));
}

[[nodiscard]] inline f32 tand(f32 x) noexcept {
    if (!is_finite(x)) return kNaNF;
    const f64 r = tand(as<f64>(x));
    if (is_inf(r)) return copysign(kInfF, as<f32>(r));
    return as<f32>(r);
}

[[nodiscard]] inline f64 asind(f64 x) noexcept {
    if (x < -1.0 || x > 1.0 || is_nan(x)) return kNaN;
    if (x == 1.0) return 90.0;
    if (x == -1.0) return -90.0;
    if (x == 0.0) return x;
    return rad_to_deg(asin(x));
}

[[nodiscard]] inline f32 asind(f32 x) noexcept {
    if (x < -1.0f || x > 1.0f || is_nan(x)) return kNaNF;
    return as<f32>(asind(as<f64>(x)));
}

[[nodiscard]] inline f64 acosd(f64 x) noexcept {
    if (x < -1.0 || x > 1.0 || is_nan(x)) return kNaN;
    if (x == 1.0) return 0.0;
    if (x == 0.0) return 90.0;
    if (x == -1.0) return 180.0;
    return rad_to_deg(acos(x));
}

[[nodiscard]] inline f32 acosd(f32 x) noexcept {
    if (x < -1.0f || x > 1.0f || is_nan(x)) return kNaNF;
    return as<f32>(acosd(as<f64>(x)));
}

[[nodiscard]] inline f64 atand(f64 x) noexcept {
    if (is_nan(x)) return x;
    if (x == 0.0) return x;
    if (x == 1.0) return 45.0;
    if (x == -1.0) return -45.0;
    if (is_inf(x)) return copysign(90.0, x);
    return rad_to_deg(atan(x));
}

[[nodiscard]] inline f32 atand(f32 x) noexcept {
    if (is_nan(x)) return x;
    return as<f32>(atand(as<f64>(x)));
}

[[nodiscard]] inline f64 atan2d(f64 y, f64 x) noexcept {
    if (is_nan(y) || is_nan(x)) return kNaN;
    return rad_to_deg(atan2(y, x));
}

[[nodiscard]] inline f32 atan2d(f32 y, f32 x) noexcept {
    if (is_nan(y) || is_nan(x)) return kNaNF;
    return as<f32>(rad_to_deg(atan2(as<f64>(y), as<f64>(x))));
}

[[nodiscard]] inline f64 wrap_to_pi(f64 x) noexcept { return detail::wrap_to_sym(x, kPi, kTau); }
[[nodiscard]] inline f32 wrap_to_pi(f32 x) noexcept { return detail::wrap_to_sym(x, kPiF, kTauF); }
[[nodiscard]] inline f64 wrap_to_2pi(f64 x) noexcept { return detail::wrap_to_upper(x, kTau); }
[[nodiscard]] inline f32 wrap_to_2pi(f32 x) noexcept { return detail::wrap_to_upper(x, kTauF); }
[[nodiscard]] inline f64 wrap_to_180(f64 x) noexcept { return detail::wrap_to_sym(x, 180.0, 360.0); }
[[nodiscard]] inline f32 wrap_to_180(f32 x) noexcept { return detail::wrap_to_sym(x, 180.0f, 360.0f); }
[[nodiscard]] inline f64 wrap_to_360(f64 x) noexcept { return detail::wrap_to_upper(x, 360.0); }
[[nodiscard]] inline f32 wrap_to_360(f32 x) noexcept { return detail::wrap_to_upper(x, 360.0f); }

// ============================================================================
// 8. Interpolation, Smoothstep & Approximate Equality
// ============================================================================

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T lerp(T a, T b, T t) noexcept {
    return a + (b - a) * t;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T inverse_lerp(T a, T b, T v) noexcept {
    const T span = b - a;
    return (span != static_cast<T>(0)) ? ((v - a) / span) : static_cast<T>(0);
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T remap(T v, T in_min, T in_max, T out_min, T out_max) noexcept {
    return lerp(out_min, out_max, inverse_lerp(in_min, in_max, v));
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr T smoothstep(T edge0, T edge1, T x) noexcept {
    const T span = edge1 - edge0;
    if (span == static_cast<T>(0)) {
        return (x < edge0) ? static_cast<T>(0) : static_cast<T>(1);
    }
    const T t = clamp((x - edge0) / span, static_cast<T>(0), static_cast<T>(1));
    return t * t * (static_cast<T>(3) - static_cast<T>(2) * t);
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr bool approx_eq(T a, T b, T eps = static_cast<T>(1e-5)) noexcept {
    return abs(a - b) <= eps;
}

template <typename DstInt, typename Float>
    requires(IsIntegral<DstInt> && !IsSame<RemoveCv<DstInt>, bool> && IsFloatingPoint<Float>)
[[nodiscard]] constexpr RemoveCv<DstInt> round_saturate(Float v) noexcept {
    using CleanDst = RemoveCv<DstInt>;
    if (is_nan(v)) return as<CleanDst>(0);
    const f64 r = round(as<f64>(v));
    if constexpr (IsUnsigned<CleanDst>) {
        if (r <= 0.0) return as<CleanDst>(0);
        if constexpr (sizeof(CleanDst) == 8) {
            if (r >= 18446744073709551616.0) return Limits<CleanDst>::kMax;
            return as<CleanDst>(r);
        } else {
            constexpr f64 hi = as<f64>(Limits<CleanDst>::kMax);
            if (r >= hi) return Limits<CleanDst>::kMax;
            return as<CleanDst>(r);
        }
    } else {
        if constexpr (sizeof(CleanDst) == 8) {
            if (r <= -9223372036854775808.0) return Limits<CleanDst>::kMin;
            if (r >= 9223372036854775808.0) return Limits<CleanDst>::kMax;
            return as<CleanDst>(r);
        } else {
            constexpr f64 lo = as<f64>(Limits<CleanDst>::kMin);
            constexpr f64 hi = as<f64>(Limits<CleanDst>::kMax);
            if (r <= lo) return Limits<CleanDst>::kMin;
            if (r >= hi) return Limits<CleanDst>::kMax;
            return as<CleanDst>(r);
        }
    }
}

[[nodiscard]] constexpr f64 index_0_to_1_f64(usize idx) noexcept {
    const u64 u = as<u64>(idx);
    if ((u >> 52) == 0ULL) {
        return __builtin_bit_cast(f64, u | 0x4330000000000000ULL) - 4503599627370495.0;
    }
    return as<f64>(u) + 1.0;
}

// ============================================================================
// 9. Saturating Scalar Arithmetic (floating-point passthroughs; integer
//    saturating operations live in "keel/bits.h")
// ============================================================================

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_add(T a, T b) noexcept {
    return a + b;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_sub(T a, T b) noexcept {
    return a - b;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_mul(T a, T b) noexcept {
    return a * b;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_div_round(T a, T b) noexcept {
    return a / b;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_neg(T a) noexcept {
    return -a;
}

template <typename T>
    requires IsFloatingPoint<T>
[[nodiscard]] constexpr RemoveCv<T> sat_abs(T a) noexcept {
    return abs(a);
}

// ============================================================================
// 10. Regularized Continued-Fraction Rational Approximation
// ============================================================================

struct RatApprox {
    i64 num = 0;
    i64 den = 0;
    StaticArray<i64, 64> coeffs{};
    i32 count = 0;
};

[[nodiscard]] RatApprox rat_approx(f64 x, f64 tol = -1.0) noexcept;
[[nodiscard]] String rat_cf_string(const RatApprox& r, Allocator* alloc = default_allocator());
[[nodiscard]] String rats_format_value(f64 x, i32 field_len = 13, Allocator* alloc = default_allocator());

// ============================================================================
// 11. Tie-Breaking Rounding & Odd Real N-th Root
// ============================================================================

enum class RoundTieMode : u8 {
    FromZero = 0,
    Even = 1,
    ToZero = 2,
    PlusInf = 3,
    MinusInf = 4,
};

[[nodiscard]] inline f64 round_tie(f64 v, RoundTieMode mode) noexcept {
    if (!is_finite(v) || v == 0.0 || abs(v) >= 4503599627370496.0) return v;
    if (mode == RoundTieMode::FromZero) return round(v);

    const f64 t = trunc(v);
    const f64 af = abs(v - t);
    if (af > 0.5) return t + copysign(1.0, v);
    if (af < 0.5) return t;

    switch (mode) {
    case RoundTieMode::FromZero:
        return t + copysign(1.0, v);
    case RoundTieMode::ToZero:
        return t;
    case RoundTieMode::PlusInf:
        return (v > 0.0) ? (t + 1.0) : (t == 0.0 ? 0.0 : t);
    case RoundTieMode::MinusInf:
        return (v < 0.0) ? (t - 1.0) : (t == 0.0 ? 0.0 : t);
    case RoundTieMode::Even: {
        const f64 ae = fmod(abs(t), 2.0);
        if (ae == 0.0) return (t == 0.0) ? 0.0 : t;
        return t + copysign(1.0, v);
    }
    }
    return round(v);
}

[[nodiscard]] inline f32 round_tie(f32 v, RoundTieMode mode) noexcept {
    return as<f32>(round_tie(as<f64>(v), mode));
}

[[nodiscard]] inline f64 round_digits_tie(f64 v, i32 n, bool significant, RoundTieMode mode) noexcept {
    if (!is_finite(v)) return v;
    if (v == 0.0) return significant ? 0.0 : v;
    const i32 digits = significant ? (n - as<i32>(floor(log10(abs(v)))) - 1) : n;
    if (digits == 0) return round_tie(v, mode);
    if (digits > 0) {
        const f64 f = pow(10.0, as<f64>(digits));
        return round_tie(v * f, mode) / f;
    }
    const f64 f = pow(10.0, as<f64>(-digits));
    return round_tie(v / f, mode) * f;
}

[[nodiscard]] inline f32 round_digits_tie(f32 v, i32 n, bool significant, RoundTieMode mode) noexcept {
    return as<f32>(round_digits_tie(as<f64>(v), n, significant, mode));
}

[[nodiscard]] inline bool nthroot_odd_checked(f64 x, f64 n, f64& out) noexcept {
    if (x < 0.0) {
        if (!is_finite(n) || n == 0.0 || floor(n) != n || fmod(abs(n), 2.0) == 0.0) {
            out = kNaN;
            return false;
        }
        out = -pow(-x, 1.0 / n);
        return true;
    }
    if (n == 0.0) {
        out = kNaN;
        return true;
    }
    out = pow(x, 1.0 / n);
    return true;
}

} // namespace keel
