#pragma once

#include "keel/core.h"
#include "keel/math.h"
#include "keel/optional.h"

namespace keel {

[[nodiscard]] constexpr i32 countl_zero(u32 x) noexcept {
    if (x == 0) return 32;
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_clz(x));
#else
    i32 n = 0;
    if ((x & 0xFFFF0000u) == 0) {
        n += 16;
        x <<= 16;
    }
    if ((x & 0xFF000000u) == 0) {
        n += 8;
        x <<= 8;
    }
    if ((x & 0xF0000000u) == 0) {
        n += 4;
        x <<= 4;
    }
    if ((x & 0xC0000000u) == 0) {
        n += 2;
        x <<= 2;
    }
    if ((x & 0x80000000u) == 0) {
        n += 1;
    }
    return n;
#endif
}

[[nodiscard]] constexpr i32 countl_zero(u64 x) noexcept {
    if (x == 0) return 64;
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_clzll(x));
#else
    const u32 hi = as<u32>(x >> 32);
    return (hi != 0) ? countl_zero(hi) : (32 + countl_zero(as<u32>(x)));
#endif
}

[[nodiscard]] constexpr i32 countr_zero(u32 x) noexcept {
    if (x == 0) return 32;
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_ctz(x));
#else
    i32 n = 0;
    if ((x & 0x0000FFFFu) == 0) {
        n += 16;
        x >>= 16;
    }
    if ((x & 0x000000FFu) == 0) {
        n += 8;
        x >>= 8;
    }
    if ((x & 0x0000000Fu) == 0) {
        n += 4;
        x >>= 4;
    }
    if ((x & 0x00000003u) == 0) {
        n += 2;
        x >>= 2;
    }
    if ((x & 0x00000001u) == 0) {
        n += 1;
    }
    return n;
#endif
}

[[nodiscard]] constexpr i32 countr_zero(u64 x) noexcept {
    if (x == 0) return 64;
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_ctzll(x));
#else
    const u32 lo = as<u32>(x);
    return (lo != 0) ? countr_zero(lo) : (32 + countr_zero(as<u32>(x >> 32)));
#endif
}

[[nodiscard]] constexpr i32 popcount(u32 x) noexcept {
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_popcount(x));
#else
    x = x - ((x >> 1) & 0x55555555u);
    x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
    return as<i32>((((x + (x >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24);
#endif
}

[[nodiscard]] constexpr i32 popcount(u64 x) noexcept {
#if defined(__clang__) || defined(__GNUC__)
    return as<i32>(__builtin_popcountll(x));
#else
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    return as<i32>((((x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL) * 0x0101010101010101ULL) >> 56);
#endif
}

[[nodiscard]] constexpr i32 bit_width(u64 x) noexcept { return 64 - countl_zero(x); }

[[nodiscard]] constexpr bool is_power_of_two(u64 x) noexcept { return x != 0 && (x & (x - 1)) == 0; }

// Returns a bitmask with the lowest `n` bits set (UB-free for n == 0 and n >= Limits<T>::kBits).
template <typename T = u64>
    requires(IsUnsigned<T> && IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> low_bits_mask(u32 n) noexcept {
    using CleanT = RemoveCv<T>;
    if (n == 0u) return static_cast<CleanT>(0);
    if (n >= as<u32>(Limits<CleanT>::kBits)) return Limits<CleanT>::kMax;
    return static_cast<CleanT>((static_cast<CleanT>(1) << n) - static_cast<CleanT>(1));
}

[[nodiscard]] constexpr u64 bit_ceil(u64 x) noexcept {
    if (x <= 1) return 1;
    if (x > (u64{1} << 63)) return 0;
    return u64{1} << bit_width(x - 1);
}

[[nodiscard]] constexpr i32 bit_ceil_log2(u64 x) noexcept {
    return (x <= 1ULL) ? 0 : bit_width(x - 1ULL);
}

namespace detail {

template <usize Bytes> struct UnsignedBySize;
template <> struct UnsignedBySize<1> { using Type = u8; };
template <> struct UnsignedBySize<2> { using Type = u16; };
template <> struct UnsignedBySize<4> { using Type = u32; };
template <> struct UnsignedBySize<8> { using Type = u64; };

} // namespace detail

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool> &&
             (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8))
using MakeUnsigned = typename detail::UnsignedBySize<sizeof(RemoveCv<T>)>::Type;

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr MakeUnsigned<T> unsigned_abs(T x) noexcept {
    using CleanT = RemoveCv<T>;
    using U = MakeUnsigned<CleanT>;
    if constexpr (IsUnsigned<CleanT>) {
        return x;
    } else {
        if (x < as<CleanT>(0)) {
            return as<U>(0ULL - as<u64>(as<i64>(x)));
        }
        return as<U>(x);
    }
}

template <typename IntT>
    requires(IsIntegral<IntT> && !IsSame<RemoveCv<IntT>, bool>)
[[nodiscard]] constexpr RemoveCv<IntT> next_pow2_exp(IntT x) noexcept {
    using CleanT = RemoveCv<IntT>;
    return as<CleanT>(bit_ceil_log2(as<u64>(unsigned_abs(x))));
}

[[nodiscard]] constexpr u64 bit_floor(u64 x) noexcept {
    const i32 w = bit_width(x);
    return (w <= 0) ? 0 : (u64{1} << (w - 1));
}

[[nodiscard]] constexpr u32 rotl(u32 x, i32 s) noexcept {
    const u32 r = as<u32>(s) & 31u;
    return (r == 0) ? x : ((x << r) | (x >> (32u - r)));
}

[[nodiscard]] constexpr u64 rotl(u64 x, i32 s) noexcept {
    const u32 r = as<u32>(s) & 63u;
    return (r == 0) ? x : ((x << r) | (x >> (64u - r)));
}

[[nodiscard]] constexpr u32 rotr(u32 x, i32 s) noexcept {
    const u32 r = as<u32>(s) & 31u;
    return (r == 0) ? x : ((x >> r) | (x << (32u - r)));
}

[[nodiscard]] constexpr u64 rotr(u64 x, i32 s) noexcept {
    const u32 r = as<u32>(s) & 63u;
    return (r == 0) ? x : ((x >> r) | (x << (64u - r)));
}

[[nodiscard]] constexpr u16 byteswap(u16 x) noexcept { return as<u16>((x << 8) | (x >> 8)); }

[[nodiscard]] constexpr u32 byteswap(u32 x) noexcept {
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_bswap32(x);
#else
    return ((x & 0x000000FFu) << 24) | ((x & 0x0000FF00u) << 8) | ((x & 0x00FF0000u) >> 8) |
           ((x & 0xFF000000u) >> 24);
#endif
}

[[nodiscard]] constexpr u64 byteswap(u64 x) noexcept {
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_bswap64(x);
#else
    return (as<u64>(byteswap(as<u32>(x))) << 32) | byteswap(as<u32>(x >> 32));
#endif
}

[[nodiscard]] constexpr u8 byteswap(u8 x) noexcept { return x; }

template <typename T>
    requires((IsIntegral<T> || IsFloatingPoint<T>) &&
             !IsSame<RemoveCv<T>, bool> &&
             !IsSame<RemoveCv<T>, u8> &&
             !IsSame<RemoveCv<T>, u16> &&
             !IsSame<RemoveCv<T>, u32> &&
             !IsSame<RemoveCv<T>, u64> &&
             (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8))
[[nodiscard]] constexpr RemoveCv<T> byteswap(T x) noexcept {
    using CleanT = RemoveCv<T>;
    if constexpr (sizeof(CleanT) == 1) {
        return x;
    } else if constexpr (sizeof(CleanT) == 2) {
        const u16 u = __builtin_bit_cast(u16, x);
        const u16 s = byteswap(u);
        return __builtin_bit_cast(CleanT, s);
    } else if constexpr (sizeof(CleanT) == 4) {
        const u32 u = __builtin_bit_cast(u32, x);
        const u32 s = byteswap(u);
        return __builtin_bit_cast(CleanT, s);
    } else {
        const u64 u = __builtin_bit_cast(u64, x);
        const u64 s = byteswap(u);
        return __builtin_bit_cast(CleanT, s);
    }
}

// ============================================================================
// Checked & Saturating Integer Arithmetic (constexpr, UB-free)
// ============================================================================

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr Optional<RemoveCv<T>> checked_add(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
#if defined(__clang__) || defined(__GNUC__)
    CleanT out{};
    if (__builtin_add_overflow(a, b, &out)) return kNullOpt;
    return out;
#else
    if constexpr (IsUnsigned<CleanT>) {
        if (as<u64>(a) > as<u64>(Limits<CleanT>::kMax) - as<u64>(b)) {
            return kNullOpt;
        }
        return static_cast<CleanT>(as<u64>(a) + as<u64>(b));
    } else {
        if (b > static_cast<CleanT>(0) && a > static_cast<CleanT>(Limits<CleanT>::kMax - b)) return kNullOpt;
        if (b < static_cast<CleanT>(0) && a < static_cast<CleanT>(Limits<CleanT>::kMin - b)) return kNullOpt;
        return static_cast<CleanT>(as<u64>(a) + as<u64>(b));
    }
#endif
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr Optional<RemoveCv<T>> checked_sub(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
#if defined(__clang__) || defined(__GNUC__)
    CleanT out{};
    if (__builtin_sub_overflow(a, b, &out)) return kNullOpt;
    return out;
#else
    if constexpr (IsUnsigned<CleanT>) {
        if (a < b) return kNullOpt;
        return static_cast<CleanT>(a - b);
    } else {
        if (b < static_cast<CleanT>(0) && a > static_cast<CleanT>(Limits<CleanT>::kMax + b)) return kNullOpt;
        if (b > static_cast<CleanT>(0) && a < static_cast<CleanT>(Limits<CleanT>::kMin + b)) return kNullOpt;
        return static_cast<CleanT>(as<u64>(a) - as<u64>(b));
    }
#endif
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr Optional<RemoveCv<T>> checked_mul(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
#if defined(__clang__) || defined(__GNUC__)
    CleanT out{};
    if (__builtin_mul_overflow(a, b, &out)) return kNullOpt;
    return out;
#else
    if constexpr (sizeof(CleanT) < 8) {
        if constexpr (IsUnsigned<CleanT>) {
            const u64 prod = as<u64>(a) * as<u64>(b);
            if (prod > as<u64>(Limits<CleanT>::kMax)) return kNullOpt;
            return static_cast<CleanT>(prod);
        } else {
            const i64 prod = as<i64>(a) * as<i64>(b);
            if (prod < as<i64>(Limits<CleanT>::kMin) || prod > as<i64>(Limits<CleanT>::kMax)) {
                return kNullOpt;
            }
            return static_cast<CleanT>(prod);
        }
    } else if constexpr (IsUnsigned<CleanT>) {
        if (a == 0 || b == 0) {
            return static_cast<CleanT>(0);
        }
        if (as<u64>(a) > Limits<u64>::kMax / as<u64>(b)) return kNullOpt;
        return static_cast<CleanT>(as<u64>(a) * as<u64>(b));
    } else {
        if (a == 0 || b == 0) {
            return static_cast<CleanT>(0);
        }
        const bool neg = (a < 0) != (b < 0);
        const u64 ua = as<u64>(unsigned_abs(a));
        const u64 ub = as<u64>(unsigned_abs(b));
        const u64 max_mag = neg ? (as<u64>(Limits<i64>::kMax) + 1ULL) : as<u64>(Limits<i64>::kMax);
        if (ua > max_mag / ub) return kNullOpt;
        const u64 prod = ua * ub;
        return neg ? static_cast<CleanT>(0ULL - prod) : static_cast<CleanT>(prod);
    }
#endif
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_add(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
    if (const auto res = checked_add(a, b)) return *res;
    if constexpr (IsUnsigned<CleanT>) {
        return Limits<CleanT>::kMax;
    } else {
        return (b < static_cast<CleanT>(0)) ? Limits<CleanT>::kMin : Limits<CleanT>::kMax;
    }
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_sub(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
    if (const auto res = checked_sub(a, b)) return *res;
    if constexpr (IsUnsigned<CleanT>) {
        return Limits<CleanT>::kMin;
    } else {
        return (b < static_cast<CleanT>(0)) ? Limits<CleanT>::kMax : Limits<CleanT>::kMin;
    }
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_mul(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
    if (const auto res = checked_mul(a, b)) return *res;
    if constexpr (IsUnsigned<CleanT>) {
        return Limits<CleanT>::kMax;
    } else {
        const bool neg = (a < static_cast<CleanT>(0)) != (b < static_cast<CleanT>(0));
        return neg ? Limits<CleanT>::kMin : Limits<CleanT>::kMax;
    }
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_div_round(T a, T b) noexcept {
    using CleanT = RemoveCv<T>;
    if constexpr (IsUnsigned<CleanT>) {
        if (b == as<CleanT>(0)) {
            return (a == as<CleanT>(0)) ? as<CleanT>(0) : Limits<CleanT>::kMax;
        }
        const u64 ua = as<u64>(a);
        const u64 ub = as<u64>(b);
        u64 q = ua / ub;
        const u64 rem = ua % ub;
        if (rem >= ub - rem && q < Limits<u64>::kMax) {
            ++q;
        }
        return (q > as<u64>(Limits<CleanT>::kMax)) ? Limits<CleanT>::kMax : as<CleanT>(q);
    } else {
        if (b == as<CleanT>(0)) {
            return (a > as<CleanT>(0)) ? Limits<CleanT>::kMax
                 : ((a < as<CleanT>(0)) ? Limits<CleanT>::kMin : as<CleanT>(0));
        }
        if (a == Limits<CleanT>::kMin && b == as<CleanT>(-1)) {
            return Limits<CleanT>::kMax;
        }
        const bool neg = (a < as<CleanT>(0)) != (b < as<CleanT>(0));
        const u64 mag_a = as<u64>(unsigned_abs(a));
        const u64 mag_b = as<u64>(unsigned_abs(b));
        u64 q = mag_a / mag_b;
        const u64 rem = mag_a % mag_b;
        if (rem >= mag_b - rem) {
            ++q;
        }
        const u64 max_pos = as<u64>(Limits<CleanT>::kMax);
        if (!neg) {
            return (q >= max_pos) ? Limits<CleanT>::kMax : as<CleanT>(q);
        }
        const u64 max_neg = max_pos + 1ULL;
        if (q >= max_neg) {
            return Limits<CleanT>::kMin;
        }
        if constexpr (sizeof(CleanT) == 8u) {
            return as<i64>(0ULL - q);
        } else {
            return as<CleanT>(-as<i64>(q));
        }
    }
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_neg(T a) noexcept {
    using CleanT = RemoveCv<T>;
    if constexpr (IsUnsigned<CleanT>) {
        return as<CleanT>(0);
    } else {
        return (a == Limits<CleanT>::kMin) ? Limits<CleanT>::kMax : as<CleanT>(-as<i64>(a));
    }
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> sat_abs(T a) noexcept {
    using CleanT = RemoveCv<T>;
    if constexpr (IsUnsigned<CleanT>) {
        return a;
    } else {
        return (a == Limits<CleanT>::kMin) ? Limits<CleanT>::kMax
             : ((a < as<CleanT>(0)) ? as<CleanT>(-as<i64>(a)) : a);
    }
}

template <typename To, typename From>
    requires(IsIntegral<To> && !IsSame<RemoveCv<To>, bool> && IsIntegral<From> && !IsSame<RemoveCv<From>, bool>)
[[nodiscard]] constexpr RemoveCv<To> sat_cast(From x) noexcept {
    return saturate<To>(x);
}

// ============================================================================
// Unaligned Endian Load / Store (constexpr, aliasing-safe)
// ============================================================================

[[nodiscard]] constexpr u16 read_le16(const u8* p) noexcept {
    return as<u16>(as<u16>(p[0]) | (as<u16>(p[1]) << 8));
}

[[nodiscard]] constexpr u32 read_le32(const u8* p) noexcept {
    return as<u32>(p[0]) | (as<u32>(p[1]) << 8) | (as<u32>(p[2]) << 16) |
           (as<u32>(p[3]) << 24);
}

[[nodiscard]] constexpr u64 read_le64(const u8* p) noexcept {
    return as<u64>(read_le32(p)) | (as<u64>(read_le32(p + 4)) << 32);
}

[[nodiscard]] constexpr u16 read_be16(const u8* p) noexcept {
    return as<u16>((as<u16>(p[0]) << 8) | as<u16>(p[1]));
}

[[nodiscard]] constexpr u32 read_be32(const u8* p) noexcept {
    return (as<u32>(p[0]) << 24) | (as<u32>(p[1]) << 16) | (as<u32>(p[2]) << 8) |
           as<u32>(p[3]);
}

[[nodiscard]] constexpr u64 read_be64(const u8* p) noexcept {
    return (as<u64>(read_be32(p)) << 32) | as<u64>(read_be32(p + 4));
}

constexpr void write_le16(u8* p, u16 v) noexcept {
    p[0] = as<u8>(v & 0xFFu);
    p[1] = as<u8>((v >> 8) & 0xFFu);
}

constexpr void write_le32(u8* p, u32 v) noexcept {
    p[0] = as<u8>(v & 0xFFu);
    p[1] = as<u8>((v >> 8) & 0xFFu);
    p[2] = as<u8>((v >> 16) & 0xFFu);
    p[3] = as<u8>((v >> 24) & 0xFFu);
}

constexpr void write_le64(u8* p, u64 v) noexcept {
    write_le32(p, as<u32>(v));
    write_le32(p + 4, as<u32>(v >> 32));
}

constexpr void write_be16(u8* p, u16 v) noexcept {
    p[0] = as<u8>((v >> 8) & 0xFFu);
    p[1] = as<u8>(v & 0xFFu);
}

constexpr void write_be32(u8* p, u32 v) noexcept {
    p[0] = as<u8>((v >> 24) & 0xFFu);
    p[1] = as<u8>((v >> 16) & 0xFFu);
    p[2] = as<u8>((v >> 8) & 0xFFu);
    p[3] = as<u8>(v & 0xFFu);
}

constexpr void write_be64(u8* p, u64 v) noexcept {
    write_be32(p, as<u32>(v >> 32));
    write_be32(p + 4, as<u32>(v));
}

template <typename T>
    requires(IsIntegral<T> && !IsSame<RemoveCv<T>, bool>)
[[nodiscard]] constexpr RemoveCv<T> bit_shift(T x, i32 k) noexcept {
    using CleanT = RemoveCv<T>;
    constexpr i32 kBits = Limits<CleanT>::kBits;
    if (k == 0) return x;
    if (k > 0) {
        if (k >= kBits) return as<CleanT>(0);
        const u64 mask = low_bits_mask<u64>(as<u32>(kBits));
        const u64 ux = as<u64>(x) & mask;
        return as<CleanT>((ux << as<u32>(k)) & mask);
    }
    const u32 s = (k == Limits<i32>::kMin) ? as<u32>(kBits) : as<u32>(-k);
    if constexpr (IsUnsigned<CleanT>) {
        if (s >= as<u32>(kBits)) return as<CleanT>(0);
        return as<CleanT>((as<u64>(x) & low_bits_mask<u64>(as<u32>(kBits))) >> s);
    } else {
        if (s >= as<u32>(kBits)) return (x < as<CleanT>(0)) ? as<CleanT>(-1) : as<CleanT>(0);
        return as<CleanT>(x >> s);
    }
}

[[nodiscard]] constexpr u64 gcd(u64 a, u64 b) noexcept {
    if (a == 0ULL) return b;
    if (b == 0ULL) return a;
    const i32 sa = countr_zero(a);
    const i32 sb = countr_zero(b);
    const i32 shift = (sa < sb) ? sa : sb;
    a >>= as<u32>(sa);
    do {
        b >>= as<u32>(countr_zero(b));
        if (a > b) {
            const u64 t = a;
            a = b;
            b = t;
        }
        b -= a;
    } while (b != 0ULL);
    return a << as<u32>(shift);
}

[[nodiscard]] constexpr Optional<u64> checked_lcm(u64 a, u64 b) noexcept {
    if (a == 0ULL || b == 0ULL) return u64{0};
    return checked_mul<u64>(a / gcd(a, b), b);
}

struct ExtGcd {
    i64 g = 0;
    i64 u = 0;
    i64 v = 0;
};

[[nodiscard]] constexpr ExtGcd ext_gcd(i64 a, i64 b) noexcept {
    if (a == 0 && b == 0) return {0, 0, 0};
    if (a == Limits<i64>::kMin && b == 0) return {Limits<i64>::kMin, 1, 0};
    i64 old_r = a;
    i64 r = b;
    i64 old_s = 1;
    i64 s = 0;
    i64 old_t = 0;
    i64 t = 1;
    while (r != 0) {
        if (old_r == Limits<i64>::kMin && r == -1) {
            old_r = -1;
            old_s = s;
            old_t = t;
            break;
        }
        const i64 q = old_r / r;
        const i64 next_r = as<i64>(as<u64>(old_r) - as<u64>(q) * as<u64>(r));
        const i64 next_s = as<i64>(as<u64>(old_s) - as<u64>(q) * as<u64>(s));
        const i64 next_t = as<i64>(as<u64>(old_t) - as<u64>(q) * as<u64>(t));
        old_r = r; r = next_r;
        old_s = s; s = next_s;
        old_t = t; t = next_t;
    }
    if (old_r < 0 && old_r != Limits<i64>::kMin) {
        old_r = -old_r;
        old_s = as<i64>(0ULL - as<u64>(old_s));
        old_t = as<i64>(0ULL - as<u64>(old_t));
    }
    return {old_r, old_s, old_t};
}

} // namespace keel
