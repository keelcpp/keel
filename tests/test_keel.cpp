#include "keel/keel.h"

#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
#include "keel/interop_std.h"
#endif

#include <charconv> // keel-lint: ignore
#include <cstdlib> // keel-lint: ignore
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <unistd.h>
#endif

struct LexTraitOverride {
    keel::i32 code = 0;
};

namespace keel {
template <>
struct FormatTraits<LexTraitOverride> {
    static void write(const FormatWriter& out, const LexTraitOverride& v) {
        out.write("T:");
        out.write_i64(as<i64>(v.code));
    }
};
} // namespace keel

using namespace keel;

namespace {

i32 g_tests_passed = 0;
i32 g_tests_failed = 0;

#define TEST_CHECK(cond)                                                                                               \
    do {                                                                                                               \
        if (!::keel::detail::eval_assert_cond(static_cast<bool>(cond))) {                                              \
            eprintln("FAIL: %s (%s:%d)", #cond, __FILE__, __LINE__);                                     \
            ++g_tests_failed;                                                                                          \
        } else {                                                                                                       \
            ++g_tests_passed;                                                                                          \
        }                                                                                                              \
    } while (0)

struct TrackedObj {
    i32 value = 0;
    inline static i32 live_count = 0;

    TrackedObj() noexcept : value(0) { ++live_count; }
    explicit TrackedObj(i32 v) noexcept : value(v) { ++live_count; }
    TrackedObj(const TrackedObj& o) noexcept : value(o.value) { ++live_count; }
    TrackedObj(TrackedObj&& o) noexcept : value(o.value) {
        o.value = -1;
        ++live_count;
    }
    TrackedObj& operator=(const TrackedObj& o) noexcept {
        value = o.value;
        return *this;
    }
    TrackedObj& operator=(TrackedObj&& o) noexcept {
        value = o.value;
        o.value = -1;
        return *this;
    }
    ~TrackedObj() noexcept { --live_count; }

    bool operator==(const TrackedObj& o) const noexcept { return value == o.value; }
};

void test_core_and_bits() {
    static_assert(sizeof(i8) == 1 && sizeof(u8) == 1);
    static_assert(sizeof(i16) == 2 && sizeof(u16) == 2);
    static_assert(sizeof(i32) == 4 && sizeof(u32) == 4);
    static_assert(sizeof(i64) == 8 && sizeof(u64) == 8);
    static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);
    static_assert(IsTriviallyCopyable<i32>);
    static_assert(IsTriviallyDestructible<i32>);
    static_assert(!IsTriviallyDestructible<TrackedObj>);

    TEST_CHECK(countl_zero(u32{0}) == 32);
    TEST_CHECK(countl_zero(u32{1}) == 31);
    TEST_CHECK(countl_zero(u64{0}) == 64);
    TEST_CHECK(countl_zero(u64{1} << 63) == 0);
    TEST_CHECK(countr_zero(u32{8}) == 3);
    TEST_CHECK(countr_zero(u64{1} << 40) == 40);
    TEST_CHECK(popcount(u32{0b10110100}) == 4);
    TEST_CHECK(popcount(u64{0xFFFFFFFFFFFFFFFFULL}) == 64);
    TEST_CHECK(bit_ceil(u64{1}) == 1);
    TEST_CHECK(bit_ceil(u64{5}) == 8);
    TEST_CHECK(bit_ceil_log2(u64{0}) == 0);
    TEST_CHECK(bit_ceil_log2(u64{1}) == 0);
    TEST_CHECK(bit_ceil_log2(u64{2}) == 1);
    TEST_CHECK(bit_ceil_log2(u64{5}) == 3);
    TEST_CHECK(bit_ceil_log2(u64{8}) == 3);
    TEST_CHECK(bit_ceil_log2((u64{1} << 53)) == 53);
    TEST_CHECK(bit_ceil_log2((u64{1} << 53) + u64{1}) == 54);
    TEST_CHECK(bit_ceil_log2(u64{1} << 63) == 63);
    TEST_CHECK(bit_ceil_log2((u64{1} << 63) + u64{1}) == 64);
    TEST_CHECK(bit_ceil_log2(u64{0xFFFFFFFFFFFFFFFFULL}) == 64);
    static_assert(bit_ceil_log2((u64{1} << 53) + u64{1}) == 54);
    static_assert(bit_ceil_log2(u64{0xFFFFFFFFFFFFFFFFULL}) == 64);
    static_assert(next_pow2_exp(0.0) == 0.0);
    static_assert(next_pow2_exp(-0.0) == 0.0);
    static_assert(next_pow2_exp(1.0) == 0.0);
    static_assert(next_pow2_exp(0.5) == -1.0);
    static_assert(next_pow2_exp(-5.0) == 3.0);
    static_assert(next_pow2_exp(8.0) == 3.0);
    static_assert(next_pow2_exp(__builtin_bit_cast(f64, __builtin_bit_cast(u64, 16.0) + u64{1})) == 5.0);
    static_assert(next_pow2_exp(__builtin_bit_cast(f64, __builtin_bit_cast(u64, 16.0) - u64{1})) == 4.0);
    static_assert(next_pow2_exp(__builtin_bit_cast(f64, u64{1})) == -1074.0);
    static_assert(next_pow2_exp(__builtin_bit_cast(f64, u64{3})) == -1072.0);
    static_assert(next_pow2_exp(kInf) == kInf);
    static_assert(next_pow2_exp(-kInf) == kInf);
    static_assert(is_nan(next_pow2_exp(kNaN)));
    static_assert(next_pow2_exp(__builtin_bit_cast(f32, __builtin_bit_cast(u32, 16.0f) + u32{1})) == 5.0f);
    static_assert(next_pow2_exp(__builtin_bit_cast(f32, __builtin_bit_cast(u32, 16.0f) - u32{1})) == 4.0f);
    static_assert(next_pow2_exp(__builtin_bit_cast(f32, u32{1})) == -149.0f);
    static_assert(next_pow2_exp(__builtin_bit_cast(f32, u32{3})) == -147.0f);
    TEST_CHECK(next_pow2_exp(0.0) == 0.0);
    TEST_CHECK(next_pow2_exp(-0.0) == 0.0);
    TEST_CHECK(next_pow2_exp(1.0) == 0.0);
    TEST_CHECK(next_pow2_exp(0.5) == -1.0);
    TEST_CHECK(next_pow2_exp(-5.0) == 3.0);
    TEST_CHECK(next_pow2_exp(8.0) == 3.0);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f64, __builtin_bit_cast(u64, 16.0) + u64{1})) == 5.0);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f64, __builtin_bit_cast(u64, 16.0) - u64{1})) == 4.0);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f64, u64{1})) == -1074.0);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f64, u64{3})) == -1072.0);
    TEST_CHECK(next_pow2_exp(kInf) == kInf);
    TEST_CHECK(next_pow2_exp(-kInf) == kInf);
    TEST_CHECK(is_nan(next_pow2_exp(kNaN)));
    TEST_CHECK(next_pow2_exp(0.0f) == 0.0f);
    TEST_CHECK(next_pow2_exp(-5.0f) == 3.0f);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f32, __builtin_bit_cast(u32, 16.0f) + u32{1})) == 5.0f);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f32, __builtin_bit_cast(u32, 16.0f) - u32{1})) == 4.0f);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f32, u32{1})) == -149.0f);
    TEST_CHECK(next_pow2_exp(__builtin_bit_cast(f32, u32{3})) == -147.0f);
    TEST_CHECK(next_pow2_exp(kInfF) == kInfF);
    TEST_CHECK(next_pow2_exp(-kInfF) == kInfF);
    TEST_CHECK(is_nan(next_pow2_exp(kNaNF)));

    static_assert(unsigned_abs(i8{0}) == u8{0});
    static_assert(unsigned_abs(Limits<i8>::kMin) == u8{128});
    static_assert(unsigned_abs(Limits<i16>::kMin) == u16{32768});
    static_assert(unsigned_abs(Limits<i32>::kMin) == u32{0x80000000u});
    static_assert(unsigned_abs(Limits<i64>::kMin) == (u64{1} << 63));
    static_assert(unsigned_abs(Limits<u64>::kMax) == Limits<u64>::kMax);
    static_assert(next_pow2_exp(i8{0}) == i8{0});
    static_assert(next_pow2_exp(i8{-5}) == i8{3});
    static_assert(next_pow2_exp(Limits<i8>::kMin) == i8{7});
    static_assert(next_pow2_exp(Limits<i64>::kMin) == i64{63});
    static_assert(next_pow2_exp(Limits<u64>::kMax) == u64{64});
    TEST_CHECK(next_pow2_exp(Limits<i8>::kMin) == i8{7});
    TEST_CHECK(next_pow2_exp(Limits<i64>::kMin) == i64{63});
    TEST_CHECK(next_pow2_exp(Limits<u64>::kMax) == u64{64});
    TEST_CHECK(next_pow2_exp(c32(3.0f, 4.0f)) == 3.0f);
    TEST_CHECK(next_pow2_exp(c64(-3.0, 4.0)) == 3.0);
    TEST_CHECK(next_pow2_exp(c64(0.0, 0.0)) == 0.0);

    static_assert(ulp(0.0) == Limits<f64>::kDenormMin);
    static_assert(ulp(1.0) == Limits<f64>::kEpsilon);
    static_assert(ulp(-2.0) == 2.0 * Limits<f64>::kEpsilon);
    static_assert(is_nan(ulp(kInf)));
    static_assert(is_nan(ulp(-kInf)));
    static_assert(is_nan(ulp(kNaN)));
    static_assert(ulp(0.0f) == Limits<f32>::kDenormMin);
    static_assert(ulp(1.0f) == Limits<f32>::kEpsilon);
    static_assert(byteswap(i16{0x1234}) == i16{0x3412});
    static_assert(byteswap(u8{0xAB}) == u8{0xAB});
    static_assert(bit_shift(i8{-16}, -2) == i8{-4});
    static_assert(bit_shift(i8{16}, 4) == i8{0});
    static_assert(bit_shift(u64{1}, 60) == (u64{1} << 60));
    static_assert(gcd(u64{12}, u64{18}) == u64{6});
    static_assert(gcd(u64{0}, u64{5}) == u64{5});
    static_assert(ext_gcd(i64{-6}, i64{15}).g == 3 && ext_gcd(i64{-6}, i64{15}).u == 2 &&
                  ext_gcd(i64{-6}, i64{15}).v == 1);
    static_assert(ext_gcd(i64{0}, i64{0}).g == 0 && ext_gcd(i64{0}, i64{0}).u == 0 &&
                  ext_gcd(i64{0}, i64{0}).v == 0);

    TEST_CHECK(ulp(Limits<f64>::kMin) == Limits<f64>::kDenormMin);
    TEST_CHECK(ulp(Limits<f64>::kMax) == __builtin_bit_cast(f64, u64{0x7CA0000000000000ULL}));
    TEST_CHECK(ulp(Limits<f32>::kMin) == Limits<f32>::kDenormMin);
    TEST_CHECK(is_nan(ulp(kInfF)) && is_nan(ulp(kNaNF)));
    TEST_CHECK(byteswap(byteswap(1.25)) == 1.25);
    TEST_CHECK(byteswap(byteswap(1.25f)) == 1.25f);
    TEST_CHECK(byteswap(i32{0x11223344}) == i32{0x44332211});
    TEST_CHECK(byteswap(i64{0x0102030405060708LL}) == i64{0x0807060504030201LL});
    TEST_CHECK(bit_shift(i32{-16}, -2) == -4);
    TEST_CHECK(bit_shift(i32{-16}, -40) == -1);
    TEST_CHECK(bit_shift(u32{16}, -40) == 0u);
    TEST_CHECK(gcd((u64{1} << 60) + u64{3}, (u64{1} << 60) + u64{6}) == u64{1});
    TEST_CHECK(checked_lcm(u64{12}, u64{18}).value_or(u64{0}) == u64{36});
    TEST_CHECK(!checked_lcm(Limits<u64>::kMax, Limits<u64>::kMax - u64{1}).has_value());
    const ExtGcd eg1 = ext_gcd(i64{12}, i64{18});
    TEST_CHECK(eg1.g == 6 && eg1.u == -1 && eg1.v == 1);
    const ExtGcd egMin = ext_gcd(Limits<i64>::kMin, i64{-1});
    TEST_CHECK(egMin.g == 1 && egMin.u == 0 && egMin.v == -1);
    const c64 cxSmall(1e-12, 2e-12);
    TEST_CHECK(abs(expm1(cxSmall) - (cxSmall + 0.5 * cxSmall * cxSmall)) < 1e-26);
    TEST_CHECK(abs(log1p(cxSmall) - (cxSmall - 0.5 * cxSmall * cxSmall)) < 1e-26);
    const c64 cxMid(0.15, -0.25);
    TEST_CHECK(abs(expm1(cxMid) - (exp(cxMid) - c64(1.0, 0.0))) < 1e-15);
    TEST_CHECK(abs(log1p(cxMid) - log(c64(1.0, 0.0) + cxMid)) < 1e-15);
    TEST_CHECK(abs(log2(c64(2.0, 2.0)) - log(c64(2.0, 2.0)) / ln2<f64>) < 1e-14);
    TEST_CHECK(abs(expm1(c32(0.0f, 0.5f)) - (exp(c32(0.0f, 0.5f)) - c32(1.0f, 0.0f))) < 1e-6f);
    TEST_CHECK(abs(log1p(c32(1e-4f, 2e-4f)) - log(c32(1.0f, 0.0f) + c32(1e-4f, 2e-4f))) < 1e-6f);
    TEST_CHECK(abs(log2(c32(2.0f, 2.0f)) - log(c32(2.0f, 2.0f)) / ln2<f32>) < 1e-6f);

    static_assert(round_saturate<i8>(kNaN) == i8{0});
    static_assert(round_saturate<i8>(kInf) == Limits<i8>::kMax);
    static_assert(round_saturate<i8>(-kInf) == Limits<i8>::kMin);
    static_assert(round_saturate<u8>(-0.5) == u8{0});
    static_assert(round_saturate<i8>(-0.5) == i8{-1});
    static_assert(round_saturate<i8>(0.5) == i8{1});
    static_assert(round_saturate<i32>(kInf) == Limits<i32>::kMax);
    static_assert(round_saturate<u32>(-1.0f) == u32{0});
    static_assert(round_saturate<i64>(9223372036854775808.0) == Limits<i64>::kMax);
    static_assert(round_saturate<u64>(18446744073709551616.0) == Limits<u64>::kMax);
    static_assert(index_0_to_1_f64(usize{0}) == 1.0);
    static_assert(index_0_to_1_f64(usize{1}) == 2.0);
    static_assert(index_0_to_1_f64(as<usize>((u64{1} << 52) - u64{1})) == 4503599627370496.0);
    static_assert(index_0_to_1_f64(as<usize>(u64{1} << 52)) == 4503599627370497.0);
    TEST_CHECK(round_saturate<i8>(kNaNF) == i8{0});
    TEST_CHECK(round_saturate<u64>(1e30) == Limits<u64>::kMax);
    TEST_CHECK(index_0_to_1_f64(as<usize>((u64{1} << 53) - u64{1})) == 9007199254740992.0);
    TEST_CHECK(bit_floor(u64{7}) == 4);
    TEST_CHECK(is_power_of_two(u64{64}));
    TEST_CHECK(!is_power_of_two(u64{0}));
    TEST_CHECK(!is_power_of_two(u64{65}));
    TEST_CHECK(byteswap(u32{0x12345678u}) == 0x78563412u);

    const u64 h1 = hash_bytes("hello", 5);
    const u64 h2 = hash_bytes("hello", 5);
    const u64 h3 = hash_bytes("world", 5);
    TEST_CHECK(h1 == h2 && h1 != h3);

    auto aEmpty = Array<f64>::uninit(0);
    TEST_CHECK(aEmpty.empty());
    auto aUninit = Array<f64>::uninit(8);
    TEST_CHECK(aUninit.size() == 8 && aUninit.capacity() == 8);
    for (usize i = 0; i < 8; ++i) aUninit[i] = as<f64>(i) * 1.5;
    TEST_CHECK(aUninit[7] == 10.5);

    Array<c64> cArr;
    cArr.resize_uninit(4);
    TEST_CHECK(cArr.size() == 4);
    cArr[3] = c64(2.0, -3.0);
    cArr.resize_uninit(6);
    TEST_CHECK(cArr.size() == 6 && cArr[3] == c64(2.0, -3.0));
    cArr.resize_uninit(2);
    TEST_CHECK(cArr.size() == 2);
}

void test_arena_and_memory() {
    Arena arena(4 * 1024 * 1024);
    TEST_CHECK(arena.used() == 0);

    // Verify in-place extension of the top allocation on the arena
    void* p1 = arena.alloc(64, 16);
    TEST_CHECK(p1 != nullptr);
    void* p1_grown = arena.realloc(p1, 64, 256, 16);
    TEST_CHECK(p1_grown == p1);
    TEST_CHECK(arena.used() == 256);

    {
        ArenaTemp temp = arena.begin_temp();
        Array<i32> temp_arr(temp.allocator());
        for (i32 i = 0; i < 1000; ++i) temp_arr.push_back(i);
        TEST_CHECK(arena.used() > 256);
    }
    TEST_CHECK(arena.used() == 256);

    // Scratch arena conflict resolution
    ArenaTemp s1 = get_scratch();
    Arena* conflict = &s1.arena();
    ArenaTemp s2 = get_scratch(&conflict, 1);
    TEST_CHECK(&s1.arena() != &s2.arena());

    // Generational Pool<T>
    Pool<TrackedObj> pool;
    TrackedObj::live_count = 0;
    Handle<TrackedObj> h_a = pool.emplace(42);
    Handle<TrackedObj> h_b = pool.emplace(99);
    TEST_CHECK(pool.size() == 2);
    TEST_CHECK(TrackedObj::live_count == 2);
    TEST_CHECK(pool.get(h_a) != nullptr && pool.get(h_a)->value == 42);
    TEST_CHECK(pool.get(h_b) != nullptr && pool.get(h_b)->value == 99);
    TEST_CHECK(pool.remove(h_a));
    TEST_CHECK(!pool.is_valid(h_a));
    TEST_CHECK(pool.get(h_a) == nullptr);
    Handle<TrackedObj> h_c = pool.emplace(77);
    TEST_CHECK(h_c.index == h_a.index && h_c.generation != h_a.generation);
    TEST_CHECK(!pool.is_valid(h_a));
    TEST_CHECK(pool.get(h_c)->value == 77);
    pool.clear();
    TEST_CHECK(TrackedObj::live_count == 0);
}

Result<i32> helper_try(i32 x) {
    if (x < 0) return ErrorCode::InvalidArgument;
    return x * 2;
}

Result<i32> helper_try_chain(i32 x) {
    KEEL_TRY_ASSIGN(i32 a, helper_try(x));
    KEEL_TRY_ASSIGN(i32 b, helper_try(a + 1));
    return a + b;
}

void test_vocabulary() {
    // Optional triviality and sentinel zero-size-overhead guarantees
    static_assert(IsTriviallyCopyable<Optional<i32>>);
    static_assert(IsTriviallyDestructible<Optional<i32>>);
    static_assert(sizeof(SentinelOptional<i32, -1>) == sizeof(i32));

    Optional<i32> opt;
    TEST_CHECK(!opt.has_value());
    TEST_CHECK(opt.value_or(10) == 10);
    opt = 25;
    TEST_CHECK(opt.has_value() && *opt == 25);
    opt.reset();
    TEST_CHECK(!opt.has_value());

    // Optional<T&> lvalue reference specialization (rebind on assign, non-owning, zero overhead, rvalue blocked)
    static_assert(sizeof(Optional<i32&>) == sizeof(i32*));
    static_assert(sizeof(Optional<const i32&>) == sizeof(const i32*));
    static_assert(IsTriviallyCopyable<Optional<i32&>>);
    static_assert(IsTriviallyDestructible<Optional<i32&>>);
    static_assert(!IsConstructible<Optional<const i32&>, i32&&>);

    i32 x = 10;
    i32 y = 20;
    Optional<i32&> refOpt;
    TEST_CHECK(!refOpt.has_value());
    TEST_CHECK(refOpt == kNullOpt);
    TEST_CHECK(refOpt.value_or(99) == 99);

    refOpt = x;
    TEST_CHECK(refOpt.has_value());
    TEST_CHECK(&(*refOpt) == &x);
    *refOpt = 15;
    TEST_CHECK(x == 15);
    TEST_CHECK(refOpt == 15);

    refOpt = y; // rebinds reference, does NOT overwrite x
    TEST_CHECK(x == 15);
    TEST_CHECK(&(*refOpt) == &y);

    Optional<const i32&> crefOpt = refOpt; // converting Optional<int&> -> Optional<const int&>
    TEST_CHECK(crefOpt.has_value() && &(*crefOpt) == &y);
    crefOpt = x;
    TEST_CHECK(&(*crefOpt) == &x);
    crefOpt = kNullOpt;
    TEST_CHECK(!crefOpt.has_value());

    TrackedObj::live_count = 0;
    {
        Optional<TrackedObj> tobj(TrackedObj(7));
        TEST_CHECK(TrackedObj::live_count == 1);
        TEST_CHECK(tobj->value == 7);
    }
    TEST_CHECK(TrackedObj::live_count == 0);

    SentinelOptional<i32, -1> sopt;
    TEST_CHECK(!sopt.has_value());
    sopt = 0;
    TEST_CHECK(sopt.has_value() && *sopt == 0);
    sopt.reset();
    TEST_CHECK(!sopt.has_value());

    // Result & KEEL_TRY_ASSIGN
    auto ok_res = helper_try_chain(5);
    TEST_CHECK(ok_res.is_ok() && *ok_res == 10 + 22);
    auto err_res = helper_try_chain(-1);
    TEST_CHECK(err_res.is_err() && err_res.error().code == ErrorCode::InvalidArgument);

    // StringRef operations
    StringRef sr = "  hello/world.txt  ";
    TEST_CHECK(sr.trim() == "hello/world.txt");
    StringRef clean = sr.trim();
    TEST_CHECK(clean.starts_with("hello"));
    TEST_CHECK(clean.ends_with(".txt"));
    TEST_CHECK(clean.contains("world"));
    TEST_CHECK(clean.find('/') == 5);
    TEST_CHECK(clean.rfind('.') == 11);
    auto sp = clean.split_once('/');
    TEST_CHECK(sp.found && sp.first == "hello" && sp.second == "world.txt");
    TEST_CHECK(StringRef("AbCd").equals_ignore_ascii_case("abcd"));

    // FixedString<N> (zero-heap, Rule-of-Zero pure stack string) & SmallString<N> (SSO + Allocator fallback)
    {
        static_assert(IsTriviallyCopyable<FixedString<64>>);
        constexpr FixedString<64> s_lit("Static Command");
        TEST_CHECK(s_lit.size() == 14);
        TEST_CHECK(s_lit == "Static Command");

        FixedString<64> s_fixed(StringRef("Dynamic Value"));
        TEST_CHECK(s_fixed == "Dynamic Value");
        TEST_CHECK(StringRef(s_fixed.c_str()) == "Dynamic Value");

        // Rule of Zero copy must not alias source inline buffer
        FixedString<64> s_copy = s_fixed;
        TEST_CHECK(s_copy.data() != s_fixed.data());
        s_fixed = StringRef("Mutated");
        TEST_CHECK(s_copy == "Dynamic Value");
        TEST_CHECK(s_fixed == "Mutated");

        // Truncation at N - 1
        FixedString<8> s_trunc("0123456789");
        TEST_CHECK(s_trunc.size() == 7 && s_trunc.full() && s_trunc == "0123456");

        FixedString<32> s_fmt = format_fixed<32>("Ch %d: %.1f dB", 2, -6.5);
        TEST_CHECK(s_fmt == "Ch 2: -6.5 dB");

        // SmallString<N>: inline up to N - 1, spills to Allocator when size >= N
        SmallString<16> sm("short");
        TEST_CHECK(sm.is_inline() && sm.size() == 5 && sm == "short");
        SmallString<16> sm_moved_inline = keel::move(sm);
        TEST_CHECK(sm.empty() && sm_moved_inline.is_inline() && sm_moved_inline == "short");

        // Self-aliasing append across inline-to-heap boundary
        sm_moved_inline.append("_0123456789_overflow");
        TEST_CHECK(!sm_moved_inline.is_inline());
        TEST_CHECK(sm_moved_inline == "short_0123456789_overflow");
        sm_moved_inline.append(sm_moved_inline.substr(0, 5));
        TEST_CHECK(sm_moved_inline == "short_0123456789_overflowshort");

        SmallString<16> sm_cloned = sm_moved_inline.clone();
        TEST_CHECK(!sm_cloned.is_inline() && sm_cloned == sm_moved_inline);

        SmallString<32> sm_fmt = format_small<32>("Small {}: {}", "ok", 42);
        TEST_CHECK(sm_fmt.is_inline() && sm_fmt == "Small ok: 42");
    }

    // FunctionRef & FixedFunction<Sig, N>
    i32 multiplier = 3;
    auto lam = [&](i32 v) { return v * multiplier; };
    FunctionRef<i32(i32)> fref(lam);
    TEST_CHECK(fref(7) == 21);

    FixedFunction<i32(i32), 32> fn([multiplier](i32 v) noexcept { return v + multiplier; });
    TEST_CHECK(static_cast<bool>(fn));
    TEST_CHECK(fn(10) == 13);
    FixedFunction<i32(i32), 32> fn_moved = keel::move(fn);
    TEST_CHECK(!static_cast<bool>(fn));
    TEST_CHECK(fn_moved(10) == 13);
}

void test_containers() {
    TrackedObj::live_count = 0;
    {
        Array<TrackedObj> arr;
        for (i32 i = 0; i < 20; ++i) arr.emplace_back(i);
        TEST_CHECK(arr.size() == 20);
        TEST_CHECK(TrackedObj::live_count == 20);

        Array<TrackedObj> cloned = arr.clone();
        TEST_CHECK(cloned.size() == 20 && cloned[15].value == 15);
        TEST_CHECK(TrackedObj::live_count == 40);

        Array<TrackedObj> moved = keel::move(arr);
        TEST_CHECK(arr.empty() && arr.data() == nullptr && arr.capacity() == 0);
        TEST_CHECK(moved.size() == 20);

        moved.remove_at(0);
        TEST_CHECK(moved.size() == 19 && moved[0].value == 1);
        moved.swap_remove(0);
        TEST_CHECK(moved.size() == 18 && moved[0].value == 19);
    }
    TEST_CHECK(TrackedObj::live_count == 0);

    // SmallArray & FixedArray
    SmallArray<i32, 4> small;
    for (i32 i = 0; i < 4; ++i) small.push_back(i * 10);
    TEST_CHECK(small.is_inline());
    // Self-aliasing push_back across inline-to-heap boundary
    small.push_back(small[0]);
    TEST_CHECK(!small.is_inline());
    TEST_CHECK(small.size() == 5 && small[4] == 0);
    SmallArray<i32, 4> small_copy = small.clone();
    TEST_CHECK(small_copy.size() == 5 && small_copy[3] == 30);

    FixedArray<i32, 4> fixed_arr;
    TEST_CHECK(fixed_arr.try_push_back(10) && fixed_arr.try_push_back(20));
    fixed_arr.push_back(30);
    fixed_arr.push_back(40);
    TEST_CHECK(fixed_arr.full() && !fixed_arr.try_push_back(50));
    TEST_CHECK(fixed_arr.front() == 10 && fixed_arr.back() == 40);

    // HashMap & HashSet with heterogeneous StringRef lookup
    HashMap<String, i32> map;
    TEST_CHECK(map.put(String::from("alpha"), 1));
    TEST_CHECK(map.put(String::from("beta"), 2));
    TEST_CHECK(!map.put(String::from("alpha"), 10)); // Overwrite existing

    // Lookup using StringRef without allocating a String!
    i32* p_alpha = map.get(StringRef("alpha"));
    TEST_CHECK(p_alpha != nullptr && *p_alpha == 10);
    TEST_CHECK(map.contains("beta"));
    TEST_CHECK(!map.contains("gamma"));

    i32& gamma_ref = map.get_or_insert(String::from("gamma"), 30);
    TEST_CHECK(gamma_ref == 30);
    gamma_ref = 33;
    TEST_CHECK(*map.get("gamma") == 33);

    HashMap<String, i32> map_clone = map.clone();
    TEST_CHECK(map_clone.size() == 3 && *map_clone.get("gamma") == 33);

    TEST_CHECK(map.remove("beta"));
    TEST_CHECK(!map.contains("beta") && map.size() == 2);

    HashSet<i32> set;
    for (i32 i = 0; i < 100; ++i) TEST_CHECK(set.insert(i));
    for (i32 i = 0; i < 100; ++i) TEST_CHECK(!set.insert(i));
    for (i32 i = 0; i < 50; ++i) TEST_CHECK(set.remove(i));
    TEST_CHECK(set.size() == 50);
    for (i32 i = 50; i < 100; ++i) TEST_CHECK(set.contains(i));

    // ArenaArray<T> triviality & in-place try_extend growth
    static_assert(IsTriviallyDestructible<ArenaArray<i32>>);
    static_assert(!IsTriviallyDestructible<ArenaArray<TrackedObj>>);
    {
        Arena arena(1024 * 1024);
        ArenaArray<i32> aarr(arena, 8);
        const i32* init_ptr = aarr.data();
        for (i32 i = 0; i < 64; ++i) aarr.push_back(i * 3);
        TEST_CHECK(aarr.size() == 64 && aarr.data() == init_ptr && aarr[20] == 60);
    }

    // LruCache<K, V, Capacity>
    LruCache<i32, i32, 3> lru;
    lru.put(1, 10);
    lru.put(2, 20);
    lru.put(3, 30);
    TEST_CHECK(lru.size() == 3);
    TEST_CHECK(lru.find(1) != nullptr && *lru.find(1) == 10); // Promotes key 1; key 2 is now LRU
    lru.put(4, 40);                                           // Evicts key 2
    TEST_CHECK(lru.find(2) == nullptr);
    TEST_CHECK(lru.find(1) != nullptr && *lru.find(1) == 10);
    TEST_CHECK(lru.find(3) != nullptr && *lru.find(3) == 30);
    TEST_CHECK(lru.find(4) != nullptr && *lru.find(4) == 40);
}

void test_text_utf8_and_numbers() {
    String s = String::from("keel");
    TEST_CHECK(s.size() == 4 && StringRef(s.c_str()) == "keel");
    s.append(" library");
    TEST_CHECK(s == "keel library");
    // Self-aliasing append
    s.append(s.substr(0, 4));
    TEST_CHECK(s == "keel librarykeel");

    // UTF-8 validation, decoding, encoding
    const StringRef utf8_sample = "Привет, мир! 🚀";
    TEST_CHECK(utf8_validate(utf8_sample));
    TEST_CHECK(utf8_codepoint_count(utf8_sample) == 14);

    // Overlong 2-byte sequence (0xC0 0x80) and UTF-16 surrogate (0xED 0xA0 0x80) must be rejected
    const char overlong[] = {'\xC0', '\x80', '\0'};
    const char surrogate[] = {'\xED', '\xA0', '\x80', '\0'};
    TEST_CHECK(!utf8_validate(StringRef(overlong, 2)));
    TEST_CHECK(!utf8_validate(StringRef(surrogate, 3)));

    // Integer parsing & formatting
    auto i_ok = parse_i64("-9223372036854775808");
    TEST_CHECK(i_ok.is_ok() && *i_ok == INT64_MIN);
    auto i_ovf = parse_i64("9223372036854775808");
    TEST_CHECK(i_ovf.is_err() && i_ovf.error().code == ErrorCode::Overflow);
    auto u_ok = parse_u64("18446744073709551615");
    TEST_CHECK(u_ok.is_ok() && *u_ok == UINT64_MAX);

    // Floating-point shortest round-trip vs std::to_chars / std::from_chars
    const f64 test_doubles[] = {
        0.0,
        -0.0,
        1.0,
        -1.0,
        0.1,
        0.2,
        0.3,
        0.1 + 0.2,
        3.14159265358979323846,
        2.71828182845904523536,
        1e-4,
        1e-5,
        1e15,
        1e16,
        1e20,
        1e-20,
        1.2345678901234567e-100,
        9.876543210987654e+150,
        2.2250738585072014e-308, // DBL_MIN (smallest normal)
        5e-324,                  // DBL_TRUE_MIN (smallest subnormal)
        1.7976931348623157e+308, // DBL_MAX
    };

    for (f64 d : test_doubles) {
        char buf[64];
        const usize len = format_f64(d, buf, sizeof(buf));
        TEST_CHECK(len > 0);
        auto parsed = parse_f64(StringRef(buf, len));
        TEST_CHECK(parsed.is_ok());
        if (parsed.is_ok()) {
            u64 b1 = 0, b2 = 0;
            mem_copy(&b1, &d, 8);
            f64 pv = *parsed;
            mem_copy(&b2, &pv, 8);
            TEST_CHECK(b1 == b2);

            // Also verify that std::from_chars parses our shortest output back to exact same double!
            f64 std_parsed = 0.0;
            auto [ptr, ec] = std::from_chars(buf, buf + len, std_parsed); // keel-lint: ignore
            TEST_CHECK(ec == std::errc{} && ptr == buf + len);
            u64 b_std = 0;
            mem_copy(&b_std, &std_parsed, 8);
            TEST_CHECK(b1 == b_std);
        }
    }

    // Format API (`%S`, `%d`, `%.2f`)
    String formatted = format("Item %S: count=%d, ratio=%.2f%%", StringRef("Widget"), 42, 98.765);
    TEST_CHECK(formatted == "Item Widget: count=42, ratio=98.77%");
}

void test_fs_and_io() {
    TEST_CHECK(path_dirname("/usr/local/bin/keel") == "/usr/local/bin");
    TEST_CHECK(path_basename("/usr/local/bin/keel") == "keel");
    TEST_CHECK(path_extension("archive.tar.gz") == ".gz");
    TEST_CHECK(path_stem("archive.tar.gz") == "archive.tar");
    TEST_CHECK(path_extension(".gitignore") == "");
    TEST_CHECK(path_join("a/b/", "/c/d") == "/c/d");
    TEST_CHECK(path_join("a/b", "c/d") == "a/b/c/d");
    TEST_CHECK(path_normalize("a/b/../c/./d//e") == "a/c/d/e");
    TEST_CHECK(path_normalize("C:/work/sub/../helpers/fn.m") == "C:/work/helpers/fn.m");
    TEST_CHECK(path_normalize("C:\\a\\..") == "C:/");
    const bool unc1_ok = (path_normalize("\\\\server\\share\\a\\..\\b") == "//server/share/b");
    const bool unc2_ok = (path_normalize("//server/share/./x") == "//server/share/x");
    const bool root_ok = (path_normalize("///a/b/../c") == "/a/c");
    TEST_CHECK(unc1_ok);
    TEST_CHECK(unc2_ok);
    TEST_CHECK(root_ok);

    auto tmp_res = fs_temp_dir();
    TEST_CHECK(tmp_res.is_ok());
    String test_dir = path_join(*tmp_res, "keel_unit_test_dir");
    keel::discard(fs_create_dirs(test_dir));
    TEST_CHECK(fs_exists(test_dir));

    // Test UTF-8 filename (Cyrillic)
    String file_path = path_join(test_dir, "тест_файл.txt");
    const StringRef payload = "Line 1: Hello keel!\nLine 2: Проверка UTF-8 пути\n";
    TEST_CHECK(fs_write_text(file_path, payload).is_ok());
    TEST_CHECK(fs_exists(file_path));

    auto stat_res = fs_stat(file_path);
    TEST_CHECK(stat_res.is_ok() && stat_res->is_file && stat_res->size == as<u64>(payload.size()));

    auto read_res = fs_read_text(file_path);
    TEST_CHECK(read_res.is_ok() && *read_res == payload);

    i32 dir_entries = 0;
    Error dir_err = fs_read_dir(test_dir, [&](const DirEntry& ent) {
        if (ent.name == "тест_файл.txt" && ent.is_file) {
            ++dir_entries;
        }
        return true;
    });
    TEST_CHECK(dir_err.is_ok() && dir_entries == 1);

    TEST_CHECK(fs_remove(file_path).is_ok());
    TEST_CHECK(!fs_exists(file_path));
    TEST_CHECK(fs_remove(test_dir).is_ok());
}

void test_std_interop() {
#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
    std::string std_s = "from std::string"; // keel-lint: ignore
    StringRef ref_from_std = std_s; // Zero-cost implicit conversion without interop_std.h
    TEST_CHECK(ref_from_std == "from std::string"); // keel-lint: ignore

    std::string_view sv_from_ref = ref_from_std; // Zero-header implicit conversion to std::string_view // keel-lint: ignore
    TEST_CHECK(sv_from_ref == "from std::string"); // keel-lint: ignore

    String k_str = String::from("keel::String");
    std::string_view sv_from_str = k_str; // keel-lint: ignore
    TEST_CHECK(sv_from_str == "keel::String");

    FixedString<32> k_inp("keel::FixedString");
    std::string_view sv_from_inp = k_inp; // keel-lint: ignore
    TEST_CHECK(sv_from_inp == "keel::FixedString");

    SmallString<32> k_sm("keel::SmallString");
    std::string_view sv_from_sm = k_sm; // keel-lint: ignore
    TEST_CHECK(sv_from_sm == "keel::SmallString");

    std::string roundtrip = to_std_string(ref_from_std); // keel-lint: ignore
    TEST_CHECK(roundtrip == std_s);

    // Ensure niebloid `keel::swap` never causes ADL ambiguity with `using std::swap; swap(a, b);`
    static_assert(std::is_swappable_v<c64>);
    static_assert(std::is_swappable_v<Array<i32>>);
    static_assert(std::is_swappable_v<std::pair<c64, usize>>); // keel-lint: ignore
    {
        std::pair<c64, usize> pa{c64(1.0, 2.0), 10u}, pb{c64(3.0, 4.0), 20u}; // keel-lint: ignore
        using std::swap; // keel-lint: ignore
        swap(pa, pb);
        TEST_CHECK(pa.first == c64(3.0, 4.0) && pa.second == 20u);
        TEST_CHECK(pb.first == c64(1.0, 2.0) && pb.second == 10u);
    }

    std::vector<i32> std_vec = {10, 20, 30, 40}; // keel-lint: ignore
    ArrayRef<i32> arr_ref = std_vec;
    TEST_CHECK(arr_ref.size() == 4 && arr_ref[2] == 30);

    std::span<const i32> span_from_ref = arr_ref; // keel-lint: ignore
    TEST_CHECK(span_from_ref.size() == 4 && span_from_ref[2] == 30);

    SmallArray<i32, 4> small_arr;
    small_arr.push_back(7);
    small_arr.push_back(8);
    std::span<const i32> span_from_small = small_arr; // keel-lint: ignore
    std::span<i32> mut_span_from_small = small_arr; // keel-lint: ignore
    TEST_CHECK(span_from_small.size() == 2 && mut_span_from_small[1] == 8);

#if KEEL_INTEROP_HAS_PMR
    {
        u8 stack_buf[4096];
        std::pmr::monotonic_buffer_resource mono(stack_buf, sizeof(stack_buf), std::pmr::null_memory_resource()); // keel-lint: ignore
        PmrAllocatorBridge bridge(&mono);

        Array<i32> k_arr(bridge.allocator());
        for (i32 i = 0; i < 64; ++i) k_arr.push_back(i * 3);
        TEST_CHECK(k_arr.size() == 64 && k_arr[20] == 60);

        // Exhaust null-backed monotonic_buffer_resource -> try_alloc_bytes returns nullptr without throwing
        void* too_big = bridge.allocator()->try_alloc_bytes(64 * 1024, 16);
        TEST_CHECK(too_big == nullptr);
    }
    {
        Arena pmr_arena(1024 * 1024);
        AllocatorMemoryResource mr(pmr_arena.allocator());
        {
            std::pmr::vector<i32> pvec(&mr); // keel-lint: ignore
            for (i32 i = 0; i < 100; ++i) pvec.push_back(i + 1);
            TEST_CHECK(pvec.size() == 100 && pvec[99] == 100);
            TEST_CHECK(pmr_arena.used() > 0);
        }

        Allocator fail_alloc{
            .alloc = [](void*, usize, usize) noexcept -> void* { return nullptr; },
            .realloc = [](void*, void*, usize, usize, usize) noexcept -> void* { return nullptr; },
            .free = [](void*, void*, usize, usize) noexcept {},
            .ctx = nullptr,
        };
        AllocatorMemoryResource fail_mr(&fail_alloc);
        bool threw_bad_alloc = false;
        try {
            keel::discard(fail_mr.allocate(64, 16));
        } catch (const std::bad_alloc&) {
            threw_bad_alloc = true;
        }
        TEST_CHECK(threw_bad_alloc);
    }
#endif
#endif
}

void test_algo_and_rtree() {
    Array<i32> nums;
    for (i32 i = 100; i >= 1; --i) {
        nums.push_back((i * 37) % 101);
    }
    keel::sort(nums);
    for (usize i = 1; i < nums.size(); ++i) {
        TEST_CHECK(nums[i - 1] <= nums[i]);
    }
    TEST_CHECK(keel::binary_search(ArrayRef<i32>(nums), nums[42]));
    TEST_CHECK(!keel::binary_search(ArrayRef<i32>(nums), 999999));

    RTree<u32, f32, 2, 4> tree;
    Array<RTreeItem<u32, f32, 2>> items;
    for (u32 y = 0; y < 10; ++y) {
        for (u32 x = 0; x < 10; ++x) {
            const u32 id = y * 10 + x;
            const f32 fx = as<f32>(x * 10);
            const f32 fy = as<f32>(y * 10);
            items.push_back(RTreeItem<u32, f32, 2>{
                .id = id,
                .box = RTreeBox<f32, 2>::from_xywh(fx, fy, 8.0f, 8.0f)
            });
        }
    }
    tree.build(items);
    TEST_CHECK(!tree.empty());
    TEST_CHECK(tree.item_count() == 100);

    Array<u32> hits;
    tree.query_box(RTreeBox<f32, 2>::from_xywh(12.0f, 22.0f, 15.0f, 15.0f), hits);
    // Should hit cells (1,2), (2,2), (1,3), (2,3) -> ids 21, 22, 31, 32
    keel::sort(hits);
    TEST_CHECK(hits.size() == 4);
    if (hits.size() == 4) {
        TEST_CHECK(hits[0] == 21 && hits[1] == 22 && hits[2] == 31 && hits[3] == 32);
    }

    i32 point_hits = 0;
    u32 hit_id = 999;
    tree.query_point(44.0f, 54.0f, [&](u32 id) {
        ++point_hits;
        hit_id = id;
    });
    TEST_CHECK(point_hits == 1 && hit_id == 54);

    // 3D RTree (Dim = 3)
    RTree<u32, f32, 3, 4> tree3d;
    Array<RTreeItem<u32, f32, 3>> items3d;
    for (u32 z = 0; z < 4; ++z) {
        for (u32 y = 0; y < 4; ++y) {
            for (u32 x = 0; x < 4; ++x) {
                const u32 id = z * 16 + y * 4 + x;
                items3d.push_back(RTreeItem<u32, f32, 3>{
                    .id = id,
                    .box = RTreeBox<f32, 3>::from_xyzwhd(
                        as<f32>(x * 10),
                        as<f32>(y * 10),
                        as<f32>(z * 10),
                        6.0f, 6.0f, 6.0f
                    )
                });
            }
        }
    }
    tree3d.build(items3d);
    TEST_CHECK(tree3d.item_count() == 64);

    u32 hit3d = 999;
    i32 count3d = 0;
    tree3d.query_point(12.0f, 22.0f, 32.0f, [&](u32 id) {
        ++count3d;
        hit3d = id;
    });
    TEST_CHECK(count3d == 1 && hit3d == (3 * 16 + 2 * 4 + 1));

    // Ring, SmallRing, FixedRing
    Ring<i32> rb;
    for (i32 i = 0; i < 20; ++i) {
        rb.push_back(i * 10);
    }
    TEST_CHECK(rb.size() == 20 && rb.front() == 0 && rb.back() == 190);
    for (i32 i = 0; i < 5; ++i) {
        rb.pop_front();
    }
    TEST_CHECK(rb.size() == 15 && rb.front() == 50);
    rb.push_front(40);
    rb.push_front(30);
    TEST_CHECK(rb.size() == 17 && rb.front() == 30 && rb[1] == 40 && rb[2] == 50);

    FixedRing<i32, 3> fring;
    fring.push_back_overwrite(1);
    fring.push_back_overwrite(2);
    fring.push_back_overwrite(3);
    TEST_CHECK(fring.full() && fring.front() == 1 && fring.back() == 3);
    fring.push_back_overwrite(4);
    TEST_CHECK(fring.full() && fring.front() == 2 && fring[1] == 3 && fring.back() == 4);

    SmallRing<i32, 4> sring;
    for (i32 i = 0; i < 4; ++i) sring.push_back(i + 1);
    TEST_CHECK(sring.is_inline() && sring.size() == 4);
    sring.pop_front();
    sring.push_back(5);
    TEST_CHECK(sring.is_inline() && sring.front() == 2 && sring.back() == 5);
    sring.push_back(6);
    TEST_CHECK(!sring.is_inline() && sring.size() == 5 && sring[0] == 2 && sring[4] == 6);

    // UTF-8 boundary, word navigation & case-insensitive search
    const StringRef text = "Привет, Мир!";
    TEST_CHECK(utf8_next_boundary(text, 0) == 2);
    TEST_CHECK(utf8_prev_boundary(text, 2) == 0);
    TEST_CHECK(utf8_next_word_boundary(text, 0) == 12); // "Привет" = 6 Cyrillic chars = 12 bytes
    const Utf8ByteRange wb = utf8_word_bounds_at(text, 4);
    TEST_CHECK(wb.start == 0 && wb.end == 12);
    const auto mr_ci = utf8_find_case_insensitive_range(text, "МИР");
    TEST_CHECK(mr_ci.has_value());
    TEST_CHECK(mr_ci->start == 14 && mr_ci->len() == 6);
    TEST_CHECK(utf8_is_cont_byte(text[1]) && !utf8_is_cont_byte(text[0]));
    TEST_CHECK(utf8_clamp_boundary(text, 1u) == 0u && utf8_clamp_boundary(text, 3u) == 2u);
    TEST_CHECK(utf8_clamp_boundary(text, 999u) == text.size());
    static_assert(ascii_equals_ignore_case("Plot_Weld.M", "plot_weld.m"));
    static_assert(!ascii_equals_ignore_case("Plot_Weld.M", "plot_weld.nk"));
    static_assert(ascii_starts_with_ignore_case("Error: plot.m", "error:"));
    static_assert(ascii_ends_with_ignore_case("Signal_Data.MAT", ".mat"));
    static_assert(ascii_compare_ignore_case(".M", ".m") == 0);
    static_assert(ascii_compare_ignore_case("alpha", "Beta") < 0);
    static_assert(ascii_compare_ignore_case("Beta2", "beta") > 0);

    // Brace-style {} and zero-padded formatting + FNV-1a
    const auto fmt1 = format_fixed<64>("{:04d}-{:02d}-{:02d} {:.1f}", 2026, 11, 7, 12.34f);
    TEST_CHECK(fmt1.as_ref() == "2026-11-07 12.3");
    const auto fmt2 = format_fixed<64>("hex: {:04X}, str: {}", 0x2Au, "ok");
    TEST_CHECK(fmt2.as_ref() == "hex: 002A, str: ok" && format_fixed<64>("{:.3G}", 12340.0).as_ref() == "1.23E+04");
    const auto fmt_g1 = format_fixed<64>("{:g} %", 0.1 * 0.2);
    TEST_CHECK(fmt_g1.as_ref() == "0.02 %");
    const auto fmt_g2 = format_fixed<64>("{:g}", -2.0 + 3.0 * 0.2);
    TEST_CHECK(fmt_g2.as_ref() == "-1.4");
    const auto fmt_e1 = format_fixed<64>("{:.2e} / {:.3E}", 12340.0, 12000.0);
    TEST_CHECK(fmt_e1.as_ref() == "1.23e+04 / 1.200E+04");
    constexpr u64 h_compile = fnv1a64_chars("hello", 5);
    TEST_CHECK(h_compile == fnv1a64_bytes("hello", 5));

    // Verify format_arena allocates exact size (zero intermediate reallocation waste in target arena)
    // and avoids conflict when target arena is itself a thread-local scratch arena
    {
        Arena exact_arena;
        const StringRef long_sv = format_arena(
            exact_arena,
            "Long string exceeding initial 15-byte String capacity: [0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ] {}",
            42);
        TEST_CHECK(exact_arena.used() == long_sv.size() + 1);

        ArenaTemp scratch = get_scratch();
        const usize before = scratch.arena().used();
        const StringRef scratch_sv = format_arena(scratch.arena(), "Scratch-backed format: {} {:g}%", "ok", 12.5);
        TEST_CHECK(scratch.arena().used() == before + scratch_sv.size() + 1);
        TEST_CHECK(scratch_sv == "Scratch-backed format: ok 12.5%");

        // Verify path_normalize, fs_current_dir, and fs_exe_path do not rewind caller's scratch arena
        String norm_in_scratch = path_normalize("a/b/../c/./d/e/f", scratch.allocator());
        TEST_CHECK(scratch.arena().used() > before + scratch_sv.size() + 1);
        TEST_CHECK(norm_in_scratch.as_ref() == "a/c/d/e/f");

        auto cwd_res = fs_current_dir(scratch.allocator());
        TEST_CHECK(cwd_res.is_ok() && !cwd_res.value().empty());
        auto exe_res = fs_exe_path(scratch.allocator());
        TEST_CHECK(exe_res.is_ok() && !exe_res.value().empty());
        // Earlier allocations in `scratch` must remain untouched
        TEST_CHECK(norm_in_scratch.as_ref() == "a/c/d/e/f");
        TEST_CHECK(scratch_sv == "Scratch-backed format: ok 12.5%");
    }
}

void test_review_regressions() {
    // 1. bit_ceil overflow safety (no shift-by-64 UB)
    TEST_CHECK(bit_ceil((u64{1} << 63) + 1ULL) == 0ULL);
    TEST_CHECK(bit_ceil(u64{1} << 63) == (u64{1} << 63));

    // 2. format_f64_fixed large magnitudes (1e15), -0.0, carry propagation, and rounding
    TEST_CHECK(format_fixed<64>("%.6f", 1e15).as_ref() == "1000000000000000.000000");
    TEST_CHECK(format_fixed<64>("%.2f", -0.0).as_ref() == "-0.00");
    TEST_CHECK(format_fixed<64>("%.2f", 9.999).as_ref() == "10.00");
    TEST_CHECK(format_fixed<64>("%.2f", 0.009).as_ref() == "0.01");
    TEST_CHECK(format_fixed<64>("%.2f", -0.0001).as_ref() == "-0.00");
    TEST_CHECK(format_fixed<64>("%.2f", 12.345).as_ref() == "12.35");
    TEST_CHECK(format_fixed<64>("%.2f", 1.015).as_ref() == "1.01");
    TEST_CHECK(format_fixed<64>("%.0f", 2.5).as_ref() == "2");
    TEST_CHECK(format_fixed<64>("%.0f", 3.5).as_ref() == "4");

    // 3. Arena high alignment & ArenaTemp destructor rewind
    {
        Arena arena(256 * 1024);
        void* p1 = arena.alloc(3, 1);
        void* p64 = arena.alloc(64, 64);
        void* p256 = arena.alloc(128, 256);
        keel::unused(p1);
        TEST_CHECK((reinterpret_cast<usize>(p64) & 63u) == 0);
        TEST_CHECK((reinterpret_cast<usize>(p256) & 255u) == 0);

        TrackedObj::live_count = 0;
        {
            ArenaTemp tmp = arena.begin_temp();
            TrackedObj* o1 = arena.create<TrackedObj>(10);
            MutArrayRef<TrackedObj> arr = arena.create_slice<TrackedObj>(3);
            TEST_CHECK(o1->value == 10 && arr.size() == 3);
            TEST_CHECK(TrackedObj::live_count == 4);
        }
        TEST_CHECK(TrackedObj::live_count == 0);
    }

    // 4. Self-aliasing on reallocation across Array, SmallArray, Ring, SmallRing, HashMap, Pool
    {
        Array<i32> arr;
        for (i32 i = 0; i < 8; ++i) arr.push_back(i + 10);
        arr.emplace_back(arr[0]); // triggers capacity 8 -> 16 reallocation while reading arr[0]
        TEST_CHECK(arr.size() == 9 && arr[8] == 10);
        arr.append(arr); // self-append across reallocation
        TEST_CHECK(arr.size() == 18 && arr[9] == 10 && arr[17] == 10);
        arr.resize(40, arr[2]);
        TEST_CHECK(arr.size() == 40 && arr[39] == 12);

        SmallArray<i32, 4> sarr;
        for (i32 i = 0; i < 4; ++i) sarr.push_back(i + 1);
        sarr.append(sarr); // inline -> heap self-append
        TEST_CHECK(sarr.size() == 8 && sarr[0] == 1 && sarr[4] == 1 && sarr[7] == 4);
        sarr.resize(20, sarr[3]);
        TEST_CHECK(sarr.size() == 20 && sarr[19] == 4);

        SmallRing<i32, 2> sring;
        sring.push_back(11);
        sring.push_back(22);
        sring.emplace_back(sring[0]); // inline -> heap self-aliasing emplace_back
        sring.emplace_front(sring.back());
        TEST_CHECK(sring.size() == 4 && sring.front() == 11 && sring.back() == 11);

        Ring<i32> ring;
        for (i32 i = 0; i < 8; ++i) ring.push_back(i + 100);
        ring.emplace_back(ring[0]); // 8 -> 16 grow reading ring[0]
        TEST_CHECK(ring.size() == 9 && ring.back() == 100);

        Pool<i32> pool;
        Handle<i32> first_h{};
        for (i32 i = 0; i < 8; ++i) {
            Handle<i32> h = pool.emplace(i + 50);
            if (i == 0) first_h = h;
        }
        Handle<i32> aliased_h = pool.emplace(*pool.get(first_h)); // 8 -> 16 grow reading slot 0
        TEST_CHECK(pool.get(aliased_h) != nullptr && *pool.get(aliased_h) == 50);
    }

    // 5. HashMap::clone with 0-arg .clone() value (FixedArray), move-only keel::sort, and move-only LruCache
    {
        HashMap<i32, FixedArray<i32, 4>> fmap;
        FixedArray<i32, 4> fa;
        fa.push_back(7);
        fa.push_back(9);
        fmap.put(1, keel::move(fa));
        auto fmap_copy = fmap.clone();
        const auto* got = fmap_copy.get(1);
        TEST_CHECK(got != nullptr && got->size() == 2 && (*got)[0] == 7 && (*got)[1] == 9);

        Array<String> words;
        const char* raw[] = {"delta", "alpha", "charlie", "bravo", "echo", "foxtrot", "golf", "hotel", "india",
                             "juliet", "kilo", "lima", "mike", "november", "oscar", "papa", "quebec", "romeo"};
        for (const char* w : raw) words.push_back(String::from(w));
        keel::sort(words, [](const String& a, const String& b) { return a.as_ref() < b.as_ref(); });
        TEST_CHECK(words[0] == "alpha" && words[1] == "bravo" && words[words.size() - 1] == "romeo");

        LruCache<String, i32, 3> lru;
        lru.put(String::from("one"), 1);
        lru.put(String::from("two"), 2);
        lru.put(String::from("three"), 3);
        TEST_CHECK(lru.get(StringRef("one")) != nullptr && *lru.get(StringRef("one")) == 1);
        lru.put(String::from("four"), 4); // evicts "two"
        TEST_CHECK(!lru.contains(StringRef("two")));
        TEST_CHECK(lru.peek(StringRef("one")) != nullptr && *lru.peek(StringRef("four")) == 4);
    }

    // 6. RTree degenerate zero-thickness point/segment boxes & high NodeCap traversal
    {
        RTree<u32, f32, 2, 64> rtree;
        Array<RTreeItem<u32, f32, 2>> items;
        // Zero-thickness point at (5, 5) and horizontal segment (0, 10)-(10, 10)
        items.push_back({100u, RTreeBox<f32, 2>::from_xywh(5.0f, 5.0f, 0.0f, 0.0f)});
        items.push_back({101u, RTreeBox<f32, 2>::from_xywh(0.0f, 10.0f, 10.0f, 0.0f)});
        for (u32 i = 0; i < 600; ++i) {
            const f32 x = as<f32>(i % 30);
            const f32 y = as<f32>(i / 30);
            items.push_back({i + 1000u, RTreeBox<f32, 2>::from_xywh(x, y, 0.5f, 0.5f)});
        }
        rtree.build(items);
        Array<u32> hits;
        rtree.query_box(RTreeBox<f32, 2>::from_xywh(5.0f, 5.0f, 0.0f, 0.0f), hits);
        bool found_point = false;
        for (u32 id : hits) {
            if (id == 100u) found_point = true;
        }
        TEST_CHECK(found_point);

        rtree.query_box(RTreeBox<f32, 2>::from_xywh(-10.0f, -10.0f, 110.0f, 110.0f), hits);
        TEST_CHECK(hits.size() == items.size());
    }

    // 7. Hybrid printf/brace formatter edge cases: JSON braces with printf, alignment, positional indices, format_into append
    {
        TEST_CHECK(format("{ \"id\": %d, \"ok\": %s }", 42, true) == "{ \"id\": 42, \"ok\": true }");
        TEST_CHECK(format("{1} -> {0:.2f}", 3.5, "gain") == "gain -> 3.50");
        TEST_CHECK(format("[{:>8.1f}] [{:<6}] [{:*^6}]", 12.34, "abc", "hi") == "[    12.3] [abc   ] [**hi**]");

        FixedString<32> fs("A=");
        format_into(fs, "{}", 10);
        format_into(fs, ", B={}", 20);
        TEST_CHECK(fs == "A=10, B=20");

        char cbuf[64];
        const StringRef mName("October_extra", 7);
        const StringRef titleStr = format_buf(cbuf, "%.*s %04d", as<i32>(mName.size()), mName.data(), 2026);
        TEST_CHECK(titleStr == "October 2026");
        TEST_CHECK(format("%*d", 5, 42) == "   42");
    }
}

constexpr i32 constexpr_triple(i32 x) noexcept { return x * 3; }

i32 plain_increment(i32 x) { return x + 1; }

void test_four_tier_symmetry_and_purity() {
    // 1. Move-only invariants on ArenaArray<T>, Optional<String>, and Result<String>
    static_assert(IsTriviallyDestructible<ArenaArray<i32>>);
    static_assert(!IsConstructible<ArenaArray<i32>, const ArenaArray<i32>&>);
    static_assert(!IsConstructible<Optional<String>, const Optional<String>&>);
    static_assert(!IsConstructible<Result<String>, const Result<String>&>);
    static_assert(IsTriviallyCopyable<Optional<i32>>);
    static_assert(IsTriviallyCopyable<Result<i32>>);

    // 2. Complete 4-tier Function family: FunctionRef, FixedFunction, SmallFunction, Function
    {
        constexpr FunctionRef<i32(i32)> c_ref(&constexpr_triple);
        static_assert(c_ref(7) == 21);
        TEST_CHECK(c_ref(9) == 27);

        // Free function & noexcept function pointer by lvalue (must not dangle or warn under -Wpedantic)
        auto make_fn_ref = [](i32 (*fp)(i32) noexcept) -> FunctionRef<i32(i32)> {
            return FunctionRef<i32(i32)>(fp);
        };
        FunctionRef<i32(i32)> nx_ref = make_fn_ref(&constexpr_triple);
        TEST_CHECK(nx_ref && nx_ref(5) == 15);
        FunctionRef<i32(i32)> null_fp_ref = make_fn_ref(nullptr);
        TEST_CHECK(!null_fp_ref && null_fp_ref == nullptr);

        FunctionRef<i32(i32)> direct_free_ref(plain_increment);
        TEST_CHECK(direct_free_ref(41) == 42);

        // Empty owning Functions passed to FunctionRef become empty FunctionRef
        Function<i32(i32)> empty_dyn;
        SmallFunction<i32(i32), 16> empty_small;
        FixedFunction<i32(i32), 16> empty_fixed;
        TEST_CHECK(FunctionRef<i32(i32)>(empty_dyn).empty());
        TEST_CHECK(FunctionRef<i32(i32)>(empty_small).empty());
        TEST_CHECK(FunctionRef<i32(i32)>(empty_fixed).empty());

        // Move-only String capture in FixedFunction, SmallFunction, and Function
        FixedFunction<usize(), 64> f_fixed([s = String("fixed_move_only")]() noexcept { return s.size(); });
        TEST_CHECK(f_fixed() == 15);

        Arena fn_arena(256 * 1024);
        const usize mark0 = fn_arena.used();
        SmallFunction<i32(i32), 16> f_small([bias = 10](i32 x) noexcept { return x + bias; }, fn_arena.allocator());
        TEST_CHECK(f_small.is_inline() && fn_arena.used() == mark0);
        TEST_CHECK(f_small(5) == 15);

        // Spill SmallFunction (> 16 bytes) into fn_arena, preserving custom allocator across assignment!
        struct BigCapture {
            u64 a = 10, b = 20, c = 30, d = 40;
            i32 operator()(i32 x) const noexcept { return as<i32>(a + b + c + d) + x; }
        };
        f_small = BigCapture{};
        TEST_CHECK(!f_small.is_inline() && fn_arena.used() > mark0);
        TEST_CHECK(f_small(7) == 107);
        SmallFunction<i32(i32), 16> f_small_moved = keel::move(f_small);
        TEST_CHECK(f_small.empty() && !f_small_moved.is_inline() && f_small_moved(3) == 103);

        // Over-aligned capture in SmallFunction automatically spills with proper alignment
        struct alignas(64) OverAlignedCallable {
            i32 v = 99;
            char pad[60]{};
            i32 operator()() const noexcept {
                return ((reinterpret_cast<usize>(this) & 63u) == 0) ? v : -1;
            }
        };
        SmallFunction<i32(), 64> f_aligned(OverAlignedCallable{}, fn_arena.allocator());
        TEST_CHECK(!f_aligned.is_inline() && f_aligned() == 99);

        // Pure 3-pointer Function<Sig> backed by Arena
        const usize mark_dyn = fn_arena.used();
        Function<StringRef()> f_dyn(fn_arena.allocator());
        TEST_CHECK(f_dyn.empty() && fn_arena.used() == mark_dyn);
        f_dyn = [msg = String("arena_fn", fn_arena.allocator())]() noexcept -> StringRef { return msg.as_ref(); };
        TEST_CHECK(!f_dyn.empty() && fn_arena.used() > mark_dyn && f_dyn() == "arena_fn");
    }

    // 3. String / SmallString / FixedString symmetry & UTF-8 codepoint-safe clamping
    {
        String s("  alpha_beta  ");
        TEST_CHECK(s.trim() == "alpha_beta");
        s.assign(s.trim()); // self-aliasing assign!
        TEST_CHECK(s == "alpha_beta" && s.front() == 'a' && s.back() == 'a');
        TEST_CHECK(s.starts_with("alpha") && s.ends_with("beta") && s.contains('_'));
        s.reserve(128);
        s.shrink_to_fit();
        TEST_CHECK(s.capacity() == s.size() && s == "alpha_beta");

        SmallString<16> sm("0123456789abcdef_heap");
        TEST_CHECK(!sm.is_inline());
        sm.assign("tiny");
        sm.shrink_to_fit();
        TEST_CHECK(sm.is_inline() && sm == "tiny" && sm.front() == 't' && sm.back() == 'y');

        // UTF-8 safe truncation on FixedString & format_fixed
        // "Привет" is 6 * 2 = 12 bytes; buffer_size = 6 => max_size = 5 bytes => clamps cleanly to 4 bytes ("Пр")
        FixedString<6> fs_cyr("Привет");
        TEST_CHECK(fs_cyr.size() == 4 && fs_cyr == "Пр" && utf8_validate(fs_cyr.as_ref()));

        // "Hi🚀" is 2 + 4 = 6 bytes; buffer_size = 6 => max_size = 5 bytes => clamps cleanly to 2 bytes ("Hi")
        FixedString<6> fs_emoji("Hi🚀");
        TEST_CHECK(fs_emoji.size() == 2 && fs_emoji == "Hi" && utf8_validate(fs_emoji.as_ref()));
        FixedString<7> fs_emoji_fit("Hi🚀");
        TEST_CHECK(fs_emoji_fit.size() == 6 && fs_emoji_fit == "Hi🚀");

        FixedString<6> fmt_utf8 = format_fixed<6>("Hi🚀");
        TEST_CHECK(fmt_utf8 == "Hi" && utf8_validate(fmt_utf8.as_ref()));

        // Explicit non-truncating try_* API on FixedString
        FixedString<8> fs_try;
        TEST_CHECK(fs_try.try_assign("12345"));
        TEST_CHECK(!fs_try.try_append("678")); // 5 + 3 > 7 -> rejected without partial mutation!
        TEST_CHECK(fs_try == "12345");
        TEST_CHECK(fs_try.try_append("67") && fs_try.full() && !fs_try.try_push_back('8'));
    }

    // 4. Nested move-only .clone() & shrink_to_fit across Array, SmallArray, FixedArray, Ring, ArenaArray, Optional
    {
        Array<String> names;
        names.push_back(String("charlie"));
        names.push_back(String("alpha"));
        names.push_back(String("bravo"));
        keel::sort(names); // Uses String::operator< directly!
        Array<String> names_copy = names.clone();
        TEST_CHECK(names_copy.size() == 3 && names_copy[0] == "alpha" && names_copy[2] == "charlie");

        SmallArray<String, 2> s_names;
        s_names.push_back(String("one"));
        s_names.push_back(String("two"));
        s_names.push_back(String("three"));
        TEST_CHECK(!s_names.is_inline());
        SmallArray<String, 2> s_names_copy = s_names.clone();
        TEST_CHECK(s_names_copy.size() == 3 && s_names_copy[2] == "three");
        s_names.pop_back();
        s_names.shrink_to_fit();
        TEST_CHECK(s_names.is_inline() && s_names.size() == 2 && s_names[1] == "two");

        const i32 init_vals[] = {10, 20, 30};
        FixedArray<i32, 4> fa = FixedArray<i32, 4>::from(init_vals);
        TEST_CHECK(fa.size() == 3 && !fa.try_append(init_vals) && fa.try_emplace_back(40) && fa.full());

        SmallRing<String, 2> sr;
        sr.push_back(String("r1"));
        sr.push_back(String("r2"));
        sr.push_back(String("r3"));
        TEST_CHECK(!sr.is_inline());
        SmallRing<String, 2> sr_copy = sr.clone();
        TEST_CHECK(sr_copy.size() == 3 && sr_copy.front() == "r1" && sr_copy.back() == "r3");
        sr.pop_front();
        sr.shrink_to_fit();
        TEST_CHECK(sr.is_inline() && sr.size() == 2 && sr.front() == "r2" && sr.back() == "r3");

        Arena a1(256 * 1024);
        Arena a2(256 * 1024);
        ArenaArray<String> aa(a1);
        aa.push_back(String("arena_s1", a1.allocator()));
        aa.push_back(String("arena_s2", a1.allocator()));
        ArenaArray<String> aa_cloned = aa.clone(&a2);
        TEST_CHECK(aa_cloned.size() == 2 && aa_cloned[0] == "arena_s1" && aa_cloned[1] == "arena_s2");
        TEST_CHECK(aa_cloned[0].allocator() == a2.allocator());

        Optional<String> opt_s(String("opt_owned"));
        Optional<String> opt_s_clone = opt_s.clone();
        TEST_CHECK(opt_s_clone.has_value() && *opt_s_clone == "opt_owned");
    }
}

struct PolyBase {
    inline static i32 constructed = 0;
    inline static i32 destroyed = 0;
    PolyBase() noexcept { ++constructed; }
    PolyBase(const PolyBase&) noexcept { ++constructed; }
    PolyBase(PolyBase&&) noexcept { ++constructed; }
    PolyBase& operator=(const PolyBase&) noexcept = default;
    PolyBase& operator=(PolyBase&&) noexcept = default;
    virtual ~PolyBase() noexcept { ++destroyed; }
    virtual i32 kind() const noexcept = 0;
};

struct PolyDerived final : PolyBase {
    i32 payload = 0;
    f64 extra = 0.0; // Larger sizeof than PolyBase to verify exact Derived deallocation size
    explicit PolyDerived(i32 p) noexcept : payload(p), extra(as<f64>(p) * 2.0) {}
    i32 kind() const noexcept override { return payload; }
};

enum class SampleByteEnum : u8 { Alpha = 1, Beta = 2 };

SourceLocation capture_loc(SourceLocation loc = SourceLocation::current()) noexcept { return loc; }

i32 sum_array_ref(ArrayRef<i32> vals) noexcept {
    i32 total = 0;
    for (i32 v : vals) total += v;
    return total;
}

void test_stage1_primitives() {
    // 1. Extended traits, SourceLocation, and TypeId
    static_assert(IsSigned<i32> && IsSigned<f32> && !IsSigned<u32> && !IsSigned<bool>);
    static_assert(IsUnsigned<u32> && IsUnsigned<bool> && !IsUnsigned<i32> && !IsUnsigned<f64>);
    static_assert(IsSame<UnderlyingType<SampleByteEnum>, u8>);
    static_assert(IsBaseOf<PolyBase, PolyDerived> && !IsBaseOf<PolyDerived, PolyBase>);
    static_assert(IsConvertible<PolyDerived*, PolyBase*> && !IsConvertible<PolyBase*, PolyDerived*>);
    static_assert(IsConvertible<i32, f64> && IsTriviallyCopyable<Optional<i32>>);

    const SourceLocation loc_a = capture_loc();
    const SourceLocation loc_b = capture_loc();
    TEST_CHECK(loc_a.line() > 0 && loc_b.line() > loc_a.line());
    TEST_CHECK(!StringRef(loc_a.file_name()).empty());

    TEST_CHECK(type_id<i32>() == type_id<const i32&>());
    TEST_CHECK(type_id<i32>() != type_id<u32>());
    HashMap<TypeId, i32> tid_map;
    tid_map.put(type_id<PolyBase>(), 11);
    tid_map.put(type_id<PolyDerived>(), 22);
    TEST_CHECK(*tid_map.get(type_id<PolyBase>()) == 11);
    TEST_CHECK(*tid_map.get(type_id<PolyDerived>()) == 22);

    // 2. StaticArray<T, N> & ArrayRef(initializer_list)
    constexpr StaticArray<i32, 4> kStatic = {10, 20, 30, 40};
    static_assert(kStatic.size() == 4 && kStatic[2] == 30 && IsTriviallyCopyable<StaticArray<i32, 4>>);
    TEST_CHECK(sum_array_ref(kStatic) == 100);
    TEST_CHECK(sum_array_ref({1, 2, 3, 4, 5}) == 15);
    TEST_CHECK(sum_array_ref({}) == 0);

    // 3. Optional converting & std::optional zero-header interop
    Optional<StringRef> opt_sr = "hello";
    TEST_CHECK(opt_sr.has_value() && opt_sr == "hello");
    opt_sr = "world";
    TEST_CHECK(*opt_sr == "world");
    Optional<f32> opt_f = 12;
    TEST_CHECK(opt_f.has_value() && *opt_f == 12.0f);
#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
    std::optional<i32> std_opt = 77; // keel-lint: ignore
    Optional<f32> from_std = std_opt;
    TEST_CHECK(from_std.has_value() && *from_std == 77.0f);
    std::optional<i32> std_empty = std::nullopt; // keel-lint: ignore
    Optional<i32> from_std_empty = std_empty;
    TEST_CHECK(!from_std_empty.has_value());
#endif

    // 4. UniquePtr & Arc with polymorphic upcast & LruCache
    PolyBase::destroyed = 0;
    {
        UniquePtr<PolyBase> up = make_unique<PolyDerived>(42);
        TEST_CHECK(up && up->kind() == 42);
        Arc<const PolyBase> arc1 = keel::move(up);
        TEST_CHECK(!up && arc1 && arc1->kind() == 42 && arc1.use_count() == 1);
    }
    TEST_CHECK(PolyBase::destroyed == 1);

    PolyBase::destroyed = 0;
    {
        LruCache<u64, Arc<const PolyBase>, 4> cache;
        Arc<PolyDerived> d = make_arc<PolyDerived>(99);
        Arc<const PolyBase> base_arc = d;
        TEST_CHECK(base_arc.use_count() == 2);
        cache.put(1, base_arc);
        TEST_CHECK(base_arc.use_count() == 3);
        d.reset();
        base_arc.reset();
        const Arc<const PolyBase>* found = cache.get(1);
        TEST_CHECK(found != nullptr && (*found)->kind() == 99 && (*found)->kind() == 99);
    }
    TEST_CHECK(PolyBase::destroyed == 1);

    // 5. StringSink across String, SmallString, FixedString (and std::string)
    {
        String dyn("init");
        SmallString<16> sm("small");
        FixedString<7> fx("fix");

        StringSink s_dyn(dyn);
        StringSink s_sm(sm);
        StringSink s_fx(fx);

        TEST_CHECK(s_dyn.as_ref() == "init" && s_dyn.max_size() == kInvalidIndex);
        TEST_CHECK(s_fx.as_ref() == "fix" && s_fx.max_size() == 6);

        s_dyn.assign("updated dynamic string");
        s_sm.assign("updated small string exceeding inline");
        s_fx.assign("Hi🚀overflow");
        TEST_CHECK(dyn == "updated dynamic string");
        TEST_CHECK(sm == "updated small string exceeding inline");
        TEST_CHECK(fx == "Hi🚀" && utf8_validate(fx.as_ref()));

        s_dyn.clear();
        TEST_CHECK(dyn.empty());

#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
        std::string std_s = "std_before"; // keel-lint: ignore
        StringSink s_std(std_s);
        TEST_CHECK(s_std.as_ref() == "std_before");
        s_std.assign("std_after");
        TEST_CHECK(std_s == "std_after");
#endif
    }

    // 6. Monotonic clock & sleep
    const u64 t0 = monotonic_ns();
    sleep_us(50);
    const u64 t1 = monotonic_ns();
    TEST_CHECK(t0 > 0 && t1 > t0);
    TEST_CHECK(format("%d Hz", 439.7) == "440 Hz");
    TEST_CHECK(format("%u LEDs", 12.0f) == "12 LEDs");
    TEST_CHECK(format("%o", 64u) == "100");

    // 7. Zero-heap C++ Exception (`keel::Exception : public std::exception`)
#if KEEL_HAS_EXCEPTIONS
    {
        bool caughtStd = false;
        try {
            throw Exception::with_error(
                Error{ErrorCode::NotFound, 2}, "Asset '{}' missing at offset {}", "icons/play.svg", 42
            );
        } catch (const std::exception& e) {
            caughtStd = (StringRef(e.what()) == "Asset 'icons/play.svg' missing at offset 42");
        }
        TEST_CHECK(caughtStd);

        bool caughtKeel = false;
        try {
            throw Exception(ErrorCode::PermissionDenied);
        } catch (const Exception& ex) {
            caughtKeel = (ex.code() == ErrorCode::PermissionDenied && !ex.message().empty());
        }
        TEST_CHECK(caughtKeel);

        // Verify UTF-8 safe clamping on overlong exception messages and noexcept copyability
        static_assert(__is_nothrow_constructible(Exception, const Exception&));
        char longUtf8[320];
        for (usize i = 0; i < 300; i += 2) {
            longUtf8[i] = static_cast<char>(0xD0);     // 'Я' = D0 AF (2-byte UTF-8)
            longUtf8[i + 1] = static_cast<char>(0xAF);
        }
        longUtf8[300] = '\0';
        const Exception clampedEx(longUtf8);
        TEST_CHECK(clampedEx.message().size() <= Exception::kMaxMessageBytes);
        TEST_CHECK(utf8_validate(clampedEx.message()));
    }
#endif
}

void test_complex() {
    static_assert(sizeof(c32) == 8 && alignof(c32) == 4);
    static_assert(sizeof(c64) == 16 && alignof(c64) == 8);
    static_assert(IsSame<c32, Complex<f32>>);
    static_assert(IsSame<c64, Complex<f64>>);

    // Constexpr arithmetic & helpers
    constexpr c64 a(3.0, 4.0);
    constexpr c64 b(1.0, -2.0);
    constexpr c64 sum = a + b;
    constexpr c64 diff = a - b;
    constexpr c64 prod = a * b; // (3 + 4i)(1 - 2i) = 11 - 2i
    constexpr c64 quot = prod / b;
    static_assert(sum == c64(4.0, 2.0));
    static_assert(diff == c64(2.0, 6.0));
    static_assert(prod == c64(11.0, -2.0));
    static_assert(conj(a) == c64(3.0, -4.0));
    static_assert(norm_sq(a) == 25.0);
    TEST_CHECK(keel::abs(quot.re - a.re) < 1e-15 && keel::abs(quot.im - a.im) < 1e-15);

    // Scalar mixed operations & equality
    TEST_CHECK((a + 2.0) == c64(5.0, 4.0));
    TEST_CHECK((2.0 + a) == c64(5.0, 4.0));
    TEST_CHECK((2.0 - a) == c64(-1.0, -4.0));
    TEST_CHECK((a * 0.5) == c64(1.5, 2.0));
    TEST_CHECK((0.5 * a) == c64(1.5, 2.0));
    TEST_CHECK((a / 2.0) == c64(1.5, 2.0));
    const c64 inv_i = 1.0 / c64(0.0, 1.0);
    TEST_CHECK(keel::abs(inv_i.re) < 1e-15 && keel::abs(inv_i.im + 1.0) < 1e-15);
    const f64 dyn_two = 2.0;
    const c64 pure_real_div = a / c64(dyn_two, 0.0);
    const c64 pure_imag_div = a / c64(0.0, dyn_two);
    TEST_CHECK(pure_real_div == c64(1.5, 2.0));
    TEST_CHECK(pure_imag_div == c64(2.0, -1.5));
    TEST_CHECK(c64(5.0, 0.0) == 5.0 && 5.0 == c64(5.0, 0.0) && a != 3.0);

    // Smith's overflow-safe division for extreme magnitudes
    const c64 huge1(3.0e200, 4.0e200);
    const c64 huge2(1.0e200, -2.0e200);
    const c64 huge_q = huge1 / huge2; // (3+4i)/(1-2i) = (3-8 + (6+4)i)/5 = -1 + 2i
    TEST_CHECK(keel::abs(huge_q.re - (-1.0)) < 1e-14 && keel::abs(huge_q.im - 2.0) < 1e-14);

    // Widening c32 -> c64 (implicit) and narrowing c64 -> c32 (explicit)
    const c32 z32(1.5f, -2.5f);
    const c64 z64_from_32 = z32;
    const c32 z32_back = static_cast<c32>(z64_from_32);
    TEST_CHECK(z64_from_32 == c64(1.5, -2.5));
    TEST_CHECK(z32_back == z32);
    static_assert(IsConvertible<c32, c64>);
    static_assert(!IsConvertible<c64, c32>);

    // Transcendentals: abs, arg, polar
    TEST_CHECK(keel::abs(keel::abs(a) - 5.0) < 1e-15);
    TEST_CHECK(keel::abs(keel::abs(c32(3.0f, 4.0f)) - 5.0f) < 1e-6f);
    const c64 p = polar(2.0, keel::atan2(4.0, 3.0));
    TEST_CHECK(keel::abs(keel::abs(p) - 2.0) < 1e-15);
    TEST_CHECK(keel::abs(keel::arg(p) - keel::arg(a)) < 1e-15);

    // HashMap & -0.0 normalization
    HashMap<c64, i32> cmap;
    cmap.put(c64(0.0, -0.0), 77);
    const i32* cfound = cmap.get(c64(-0.0, 0.0));
    TEST_CHECK(cfound != nullptr && *cfound == 77);

#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
    // Implicit std::complex conversion & zero-copy span/ref interop
    std::complex<f64> sc(2.25, -4.5); // keel-lint: ignore
    c64 kc = sc;
    std::complex<f64> sc2 = kc; // keel-lint: ignore
    TEST_CHECK(kc == c64(2.25, -4.5) && sc2 == sc);

    std::vector<std::complex<f64>> svec = {{1.0, 2.0}, {3.0, 4.0}}; // keel-lint: ignore
    MutArrayRef<c64> mref = as_mut_complex_ref(std::span<std::complex<f64>>(svec)); // keel-lint: ignore
    TEST_CHECK(mref.size() == 2 && mref[0] == c64(1.0, 2.0));
    mref[1] = c64(9.0, -1.0);
    TEST_CHECK(svec[1] == std::complex<f64>(9.0, -1.0)); // keel-lint: ignore

    ArrayRef<c64> cref = as_complex_ref(std::span<const std::complex<f64>>(svec)); // keel-lint: ignore
    auto cspan = to_std_complex_span(cref);
    TEST_CHECK(cspan.size() == 2 && cspan[1] == std::complex<f64>(9.0, -1.0)); // keel-lint: ignore

    // Verify all complex elementary & inverse trig/hyperbolic functions against std::complex<double>
    const c64 samples[] = {
        c64(0.7, 1.1),
        c64(-1.3, 0.4),
        c64(-0.8, -1.7),
        c64(2.1, -0.6),
    };
    auto close_c64 = [](c64 k, std::complex<f64> s) { // keel-lint: ignore
        return keel::abs(k.re - s.real()) < 1e-13 && keel::abs(k.im - s.imag()) < 1e-13;
    };
    for (c64 z : samples) {
        const std::complex<f64> sz = z; // keel-lint: ignore
        TEST_CHECK(close_c64(keel::exp(z), std::exp(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::log(z), std::log(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::log10(z), std::log10(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::sqrt(z), std::sqrt(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::pow(z, c64(0.5, -0.25)), std::pow(sz, std::complex<f64>(0.5, -0.25)))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::pow(z, 1.5), std::pow(sz, 1.5))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::pow(2.5, z), std::pow(2.5, sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::sin(z), std::sin(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::cos(z), std::cos(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::tan(z), std::tan(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::sinh(z), std::sinh(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::cosh(z), std::cosh(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::tanh(z), std::tanh(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::asin(z), std::asin(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::acos(z), std::acos(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::atan(z), std::atan(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::asinh(z), std::asinh(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::acosh(z), std::acosh(sz))); // keel-lint: ignore
        TEST_CHECK(close_c64(keel::atanh(z), std::atanh(sz))); // keel-lint: ignore
    }
    // Overflow-safe sqrt for extreme magnitude 3e300 + 4e300i -> sqrt(4e300) + i*sqrt(1e300) = 2e150 + 1e150i
    const c64 extreme_root = keel::sqrt(c64(3.0e300, 4.0e300));
    TEST_CHECK(keel::abs(extreme_root.re - 2.0e150) < 1.0e136 && keel::abs(extreme_root.im - 1.0e150) < 1.0e136);
#endif
}

void test_math() {
    // 1. Constants & angles (constexpr)
    static_assert(approx_eq(deg_to_rad(180.0), kPi, 1e-15));
    static_assert(approx_eq(rad_to_deg(kHalfPiF), 90.0f, 1e-5f));
    static_assert(approx_eq(kTau, 2.0 * kPi, 1e-15));

    // 2. Numeric limits (constexpr)
    static_assert(Limits<i8>::kMin == -128 && Limits<i8>::kMax == 127);
    static_assert(Limits<u8>::kMin == 0 && Limits<u8>::kMax == 255);
    static_assert(Limits<i32>::kMin == -2147483647 - 1 && Limits<i32>::kMax == 2147483647);
    static_assert(Limits<u32>::kMin == 0u && Limits<u32>::kMax == 4294967295u);
    static_assert(Limits<f32>::kLowest < -3.4e38f && Limits<f32>::kMax > 3.4e38f);
    static_assert(is_inf(Limits<f32>::infinity()) && !is_finite(Limits<f32>::infinity()));
    static_assert(is_nan(Limits<f32>::quiet_nan()) && !is_finite(Limits<f32>::quiet_nan()));
    static_assert(is_inf(Limits<f64>::infinity()) && is_nan(Limits<f64>::quiet_nan()));
    static_assert(is_finite(0.0f) && is_finite(-123.456));

    // 3. abs, sign, sqr (including -0.0 sign-bit clear and signed min safety)
    static_assert(keel::abs(-42) == 42 && keel::abs(0) == 0);
    static_assert(__builtin_bit_cast(u32, keel::abs(-0.0f)) == 0u);
    static_assert(__builtin_bit_cast(u64, keel::abs(-0.0)) == 0ULL);
    static_assert(sqr(-5) == 25 && approx_eq(sqr(-1.5f), 2.25f));
    static_assert(sign(-9) == -1 && sign(0) == 0 && sign(9) == 1);
    static_assert(sign(-0.25f) == -1.0f && sign(0.0f) == 0.0f && sign(0.25f) == 1.0f);
    TEST_CHECK(keel::abs(c32(3.0f, 4.0f)) == 5.0f); // Coexists cleanly with complex abs

    // 4. Exact UB-free integer rounding (including 0.5 - ulp predecessor & saturation)
    constexpr f64 kPredHalf = __builtin_bit_cast(f64, 0x3FDFFFFFFFFFFFFFULL); // 0.49999999999999994
    static_assert(round_i32(kPredHalf) == 0 && round_i64(kPredHalf) == 0);
    static_assert(round_i32(-kPredHalf) == 0 && round_i64(-kPredHalf) == 0);
    static_assert(round_i32(0.5f) == 1 && round_i32(-0.5f) == -1);
    static_assert(round_i64(2.5) == 3 && round_i64(-2.5) == -3);
    static_assert(round_i64(4503599627370497.0) == 4503599627370497LL);
    static_assert(round_i32(Limits<f32>::quiet_nan()) == 0);
    static_assert(round_i32(1e20) == Limits<i32>::kMax && round_i32(-1e20) == Limits<i32>::kMin);
    static_assert(round_u32(-3.7f) == 0u && round_u32(254.6f) == 255u && round_u32(1e20) == Limits<u32>::kMax);
    static_assert(floor_i32(-0.1f) == -1 && floor_i32(2.9f) == 2);
    static_assert(ceil_i32(0.1f) == 1 && ceil_i32(-2.9f) == -2);

    // 5. IEEE-754 signbit, copysign, fmin, fmax, trunc, floor, ceil, round, fract, is_integer (constexpr + runtime)
    constexpr f32 kPredHalfF = __builtin_bit_cast(f32, 0x3EFFFFFFu); // 0.49999997f
    static_assert(!keel::signbit(0.0f) && keel::signbit(-0.0f));
    static_assert(!keel::signbit(0.0) && keel::signbit(-0.0));
    static_assert(keel::signbit(keel::copysign(1.0f, -0.0f)) && !keel::signbit(keel::copysign(-1.0f, 0.0f)));
    static_assert(keel::signbit(keel::copysign(1.0, -0.0)) && !keel::signbit(keel::copysign(-1.0, 0.0)));
    static_assert(keel::fmin(2.0f, 5.0f) == 2.0f && keel::fmax(2.0f, 5.0f) == 5.0f);
    static_assert(keel::fmin(Limits<f64>::quiet_nan(), 3.0) == 3.0 && keel::fmax(3.0, Limits<f64>::quiet_nan()) == 3.0);
    static_assert(keel::signbit(keel::fmin(-0.0, 0.0)) && !keel::signbit(keel::fmax(-0.0, 0.0)));

    static_assert(keel::trunc(2.9f) == 2.0f && keel::trunc(-2.9f) == -2.0f);
    static_assert(keel::signbit(keel::trunc(-0.5f)) && keel::trunc(-0.5f) == 0.0f);
    static_assert(keel::trunc(2.9) == 2.0 && keel::trunc(-2.9) == -2.0);
    static_assert(keel::signbit(keel::trunc(-0.5)) && keel::trunc(-0.5) == 0.0);
    static_assert(keel::trunc(1e20) == 1e20 && keel::is_inf(keel::trunc(Limits<f64>::infinity())));
    static_assert(keel::is_nan(keel::trunc(Limits<f64>::quiet_nan())));

    static_assert(keel::floor(2.9f) == 2.0f && keel::floor(-2.1f) == -3.0f && keel::floor(-2.0f) == -2.0f);
    static_assert(keel::signbit(keel::floor(-0.0f)) && keel::floor(-0.5f) == -1.0f);
    static_assert(keel::floor(2.9) == 2.0 && keel::floor(-2.1) == -3.0 && keel::floor(1e20) == 1e20);
    static_assert(keel::ceil(2.1f) == 3.0f && keel::ceil(-2.9f) == -2.0f);
    static_assert(keel::signbit(keel::ceil(-0.5f)) && keel::ceil(-0.5f) == 0.0f);
    static_assert(keel::ceil(2.1) == 3.0 && keel::ceil(-2.9) == -2.0 && keel::ceil(1e20) == 1e20);

    static_assert(keel::round(kPredHalfF) == 0.0f && keel::round(-kPredHalfF) == 0.0f && keel::signbit(keel::round(-kPredHalfF)));
    static_assert(keel::round(kPredHalf) == 0.0 && keel::round(-kPredHalf) == 0.0 && keel::signbit(keel::round(-kPredHalf)));
    static_assert(keel::round(0.5f) == 1.0f && keel::round(-0.5f) == -1.0f);
    static_assert(keel::round(2.5) == 3.0 && keel::round(-2.5) == -3.0);
    static_assert(approx_eq(keel::fract(3.25), 0.25, 1e-15) && approx_eq(keel::fract(-0.25), 0.75, 1e-15));
    static_assert(keel::is_integer(0.0) && keel::is_integer(-42.0) && keel::is_integer(1e20));
    static_assert(!keel::is_integer(1.5) && !keel::is_integer(Limits<f64>::infinity()) && !keel::is_integer(Limits<f64>::quiet_nan()));
    static_assert(keel::is_integer(1e10f) && !keel::is_integer(1.25f));

    // Runtime verification of rounding (exercises hardware-builtin branch on GCC/Clang)
    volatile f64 rv_neg = -2.3;
    volatile f64 rv_big = 1e20;
    volatile f32 rvf = -0.5f;
    TEST_CHECK(keel::floor(rv_neg) == -3.0 && keel::ceil(rv_neg) == -2.0 && keel::trunc(rv_neg) == -2.0);
    TEST_CHECK(keel::round(rv_neg) == -2.0 && keel::floor(rv_big) == 1e20 && keel::is_integer(rv_big));
    TEST_CHECK(!keel::is_integer(rv_neg) && keel::floor(rvf) == -1.0f && keel::ceil(rvf) == 0.0f && keel::signbit(keel::ceil(rvf)));
    TEST_CHECK(keel::fmin(rv_neg, 1.0) == -2.3 && keel::fmax(rv_neg, 1.0) == 1.0);

    // 6. Elementary scalar math (f32 / f64, symmetric with complex.h)
    TEST_CHECK(approx_eq(keel::sqrt(9.0f), 3.0f, 1e-6f) && approx_eq(keel::sqrt(9.0), 3.0, 1e-14));
    TEST_CHECK(approx_eq(keel::cbrt(27.0f), 3.0f, 1e-5f) && approx_eq(keel::cbrt(-27.0), -3.0, 1e-14));
    TEST_CHECK(approx_eq(keel::hypot(3.0f, 4.0f), 5.0f, 1e-6f) && approx_eq(keel::hypot(3.0, 4.0), 5.0, 1e-14));
    TEST_CHECK(approx_eq(keel::pow(2.0f, 10.0f), 1024.0f, 1e-4f) && approx_eq(keel::pow(2.0, 10.0), 1024.0, 1e-12));
    TEST_CHECK(approx_eq(keel::fma(2.0f, 3.0f, 4.0f), 10.0f, 1e-6f) && approx_eq(keel::fma(2.0, 3.0, 4.0), 10.0, 1e-14));
    TEST_CHECK(approx_eq(keel::fmod(5.5f, 2.0f), 1.5f, 1e-6f) && approx_eq(keel::fmod(5.5, 2.0), 1.5, 1e-14));
    TEST_CHECK(approx_eq(keel::remainder(5.5f, 2.0f), -0.5f, 1e-6f) && approx_eq(keel::remainder(5.5, 2.0), -0.5, 1e-14));

    TEST_CHECK(approx_eq(keel::exp(1.0f), kEF, 1e-5f) && approx_eq(keel::exp(1.0), kE, 1e-14));
    TEST_CHECK(approx_eq(keel::exp2(8.0f), 256.0f, 1e-4f) && approx_eq(keel::exp2(8.0), 256.0, 1e-12));
    TEST_CHECK(approx_eq(keel::expm1(0.0), 0.0, 1e-15) && approx_eq(keel::expm1(1e-7f), 1e-7f, 1e-12f));
    TEST_CHECK(approx_eq(keel::log(kEF), 1.0f, 1e-5f) && approx_eq(keel::log(kE), 1.0, 1e-14));
    TEST_CHECK(approx_eq(keel::log2(256.0f), 8.0f, 1e-5f) && approx_eq(keel::log2(256.0), 8.0, 1e-14));
    TEST_CHECK(approx_eq(keel::log10(1000.0f), 3.0f, 1e-5f) && approx_eq(keel::log10(1000.0), 3.0, 1e-14));
    TEST_CHECK(approx_eq(keel::log1p(0.0), 0.0, 1e-15) && approx_eq(keel::log1p(1e-7f), 1e-7f, 1e-12f));

    TEST_CHECK(approx_eq(keel::sin(kHalfPiF), 1.0f, 1e-6f) && approx_eq(keel::sin(kHalfPi), 1.0, 1e-14));
    TEST_CHECK(approx_eq(keel::cos(kPiF), -1.0f, 1e-6f) && approx_eq(keel::cos(kPi), -1.0, 1e-14));
    TEST_CHECK(approx_eq(keel::tan(kPiF * 0.25f), 1.0f, 1e-5f) && approx_eq(keel::tan(kPi * 0.25), 1.0, 1e-14));
    TEST_CHECK(approx_eq(keel::asin(1.0f), kHalfPiF, 1e-5f) && approx_eq(keel::asin(1.0), kHalfPi, 1e-14));
    TEST_CHECK(approx_eq(keel::acos(-1.0f), kPiF, 1e-5f) && approx_eq(keel::acos(-1.0), kPi, 1e-14));
    TEST_CHECK(approx_eq(keel::atan(1.0f), kPiF * 0.25f, 1e-5f) && approx_eq(keel::atan(1.0), kPi * 0.25, 1e-14));
    TEST_CHECK(approx_eq(keel::atan2(1.0f, 1.0f), kPiF * 0.25f, 1e-5f) && approx_eq(keel::atan2(1.0, -1.0), 3.0 * kPi * 0.25, 1e-14));

    TEST_CHECK(approx_eq(keel::sinh(0.0f), 0.0f, 1e-6f) && approx_eq(keel::cosh(0.0), 1.0, 1e-14));
    TEST_CHECK(approx_eq(keel::tanh(0.0), 0.0, 1e-14) && approx_eq(keel::asinh(keel::sinh(1.2)), 1.2, 1e-14));
    TEST_CHECK(approx_eq(keel::acosh(keel::cosh(1.5f)), 1.5f, 1e-5f) && approx_eq(keel::atanh(keel::tanh(0.5)), 0.5, 1e-14));

    i32 exp_f = 0;
    i32 exp_d = 0;
    const f32 mf = keel::frexp(12.0f, &exp_f);
    const f64 md = keel::frexp(12.0, &exp_d);
    TEST_CHECK(approx_eq(mf, 0.75f, 1e-6f) && exp_f == 4 && approx_eq(keel::ldexp(mf, exp_f), 12.0f, 1e-6f));
    TEST_CHECK(approx_eq(md, 0.75, 1e-14) && exp_d == 4 && approx_eq(keel::ldexp(md, exp_d), 12.0, 1e-14));
    f32 ipf = 0.0f;
    f64 ipd = 0.0;
    TEST_CHECK(approx_eq(keel::modf(3.75f, &ipf), 0.75f, 1e-6f) && ipf == 3.0f);
    TEST_CHECK(approx_eq(keel::modf(-3.75, &ipd), -0.75, 1e-14) && ipd == -3.0);

    // 7. Interpolation & smoothstep
    static_assert(approx_eq(lerp(10.0f, 20.0f, 0.25f), 12.5f));
    static_assert(approx_eq(inverse_lerp(10.0f, 20.0f, 15.0f), 0.5f));
    static_assert(inverse_lerp(5.0f, 5.0f, 5.0f) == 0.0f);
    static_assert(approx_eq(remap(5.0f, 0.0f, 10.0f, 100.0f, 200.0f), 150.0f));
    static_assert(smoothstep(0.0f, 1.0f, -1.0f) == 0.0f && smoothstep(0.0f, 1.0f, 2.0f) == 1.0f);
    static_assert(approx_eq(smoothstep(0.0, 10.0, 5.0), 0.5, 1e-15));
    static_assert(smoothstep(2.0f, 2.0f, 1.0f) == 0.0f && smoothstep(2.0f, 2.0f, 2.0f) == 1.0f);
    TEST_CHECK(round_i32(123.6f) == 124 && floor_i64(-4.01) == -5 && ceil_i64(4.01) == 5);

    // 8. sincos, sinpi/cospi, degree trig & angle wrapping (f32 / f64)
    f64 sd = 0.0, cd = 0.0;
    f32 sf = 0.0f, cf = 0.0f;
    keel::sincos(0.7, sd, cd);
    keel::sincos(0.7f, sf, cf);
    TEST_CHECK(approx_eq(sd, keel::sin(0.7), 1e-15) && approx_eq(cd, keel::cos(0.7), 1e-15));
    TEST_CHECK(approx_eq(sf, keel::sin(0.7f), 1e-6f) && approx_eq(cf, keel::cos(0.7f), 1e-6f));

    TEST_CHECK(keel::sinpi(0.0) == 0.0 && !keel::signbit(keel::sinpi(1.0)) && keel::sinpi(1.0) == 0.0);
    TEST_CHECK(keel::sinpi(-1.0) == 0.0 && keel::signbit(keel::sinpi(-1.0)));
    TEST_CHECK(keel::sinpi(0.5) == 1.0 && keel::sinpi(-0.5) == -1.0);
    TEST_CHECK(keel::cospi(0.0) == 1.0 && keel::cospi(1.0) == -1.0);
    TEST_CHECK(keel::cospi(0.5) == 0.0 && !keel::signbit(keel::cospi(-0.5)) && keel::cospi(-0.5) == 0.0);
    TEST_CHECK(approx_eq(keel::sinpi(1.0 / 6.0), 0.5, 1e-15) && approx_eq(keel::cospi(1.0 / 3.0), 0.5, 1e-15));
    TEST_CHECK(keel::sinpi(1e20) == 0.0 && keel::cospi(1e20) == 1.0);
    TEST_CHECK(keel::is_nan(keel::sinpi(kInf)) && keel::is_nan(keel::cospi(kInf)));
    TEST_CHECK(keel::sinpi(0.5f) == 1.0f && keel::cospi(0.5f) == 0.0f);

    TEST_CHECK(keel::sind(0.0) == 0.0 && keel::sind(180.0) == 0.0 && keel::sind(-180.0) == 0.0);
    TEST_CHECK(keel::sind(90.0) == 1.0 && keel::sind(-90.0) == -1.0 && keel::sind(270.0) == -1.0 && keel::sind(-270.0) == 1.0);
    TEST_CHECK(keel::cosd(0.0) == 1.0 && keel::cosd(180.0) == -1.0 && keel::cosd(90.0) == 0.0 && keel::cosd(270.0) == 0.0);
    TEST_CHECK(keel::tand(0.0) == 0.0 && keel::tand(45.0) == 1.0 && keel::tand(-45.0) == -1.0);
    TEST_CHECK(keel::is_inf(keel::tand(90.0)) && keel::tand(90.0) > 0.0 && keel::tand(-90.0) < 0.0);
    TEST_CHECK(keel::asind(1.0) == 90.0 && keel::asind(-1.0) == -90.0 && keel::acosd(-1.0) == 180.0 && keel::atand(1.0) == 45.0);
    TEST_CHECK(approx_eq(keel::atan2d(1.0, 1.0), 45.0, 1e-14) && approx_eq(keel::atan2d(1.0f, 0.0f), 90.0f, 1e-5f));
    TEST_CHECK(keel::sind(180.0f) == 0.0f && keel::cosd(90.0f) == 0.0f);

    TEST_CHECK(approx_eq(keel::wrap_to_180(190.0), -170.0, 1e-12) && keel::wrap_to_180(180.0) == 180.0 && keel::wrap_to_180(-180.0) == -180.0);
    TEST_CHECK(keel::wrap_to_360(360.0) == 360.0 && keel::wrap_to_360(0.0) == 0.0 && approx_eq(keel::wrap_to_360(-10.0), 350.0, 1e-12));
    TEST_CHECK(approx_eq(keel::wrap_to_pi(kPi + 0.5), -kPi + 0.5, 1e-14) && keel::wrap_to_2pi(kTau) == kTau);
}

struct CountingUpstream {
    usize live_blocks = 0;
    usize live_bytes = 0;
    usize total_allocs = 0;

    Allocator make_allocator() noexcept {
        return Allocator{
            .alloc = [](void* ctx, usize size, usize align) noexcept -> void* {
                auto* self = static_cast<CountingUpstream*>(ctx);
                void* p = default_allocator()->try_alloc_bytes(size, align);
                if (p) {
                    ++self->live_blocks;
                    self->live_bytes += size;
                    ++self->total_allocs;
                }
                return p;
            },
            .realloc = [](void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept -> void* {
                auto* self = static_cast<CountingUpstream*>(ctx);
                void* p = default_allocator()->try_realloc_bytes(ptr, old_size, new_size, align);
                if (p) {
                    if (!ptr) ++self->live_blocks;
                    self->live_bytes = self->live_bytes - old_size + new_size;
                }
                return p;
            },
            .free = [](void* ctx, void* ptr, usize size, usize align) noexcept {
                auto* self = static_cast<CountingUpstream*>(ctx);
                if (ptr) {
                    --self->live_blocks;
                    self->live_bytes -= size;
                    default_allocator()->free_bytes(ptr, size, align);
                }
            },
            .ctx = this,
        };
    }
};

void test_step0_memory_and_arena_spillover() {
    // 1. Non-aborting try_alloc* on failing allocator + kSimdAlign helpers
    bool oom_called = false;
    set_oom_handler([](usize, usize, void* ud) { *static_cast<bool*>(ud) = true; }, &oom_called);

    Allocator fail_alloc{
        .alloc = [](void*, usize, usize) noexcept -> void* { return nullptr; },
        .realloc = [](void*, void*, usize, usize, usize) noexcept -> void* { return nullptr; },
        .free = [](void*, void*, usize, usize) noexcept {},
        .ctx = nullptr,
    };
    TEST_CHECK(fail_alloc.try_alloc_bytes(128, kSimdAlign) == nullptr);
    TEST_CHECK(fail_alloc.try_realloc_bytes(nullptr, 0, 128, kSimdAlign) == nullptr);
    TEST_CHECK(fail_alloc.try_alloc_array<f64>(16) == nullptr);
    TEST_CHECK(fail_alloc.try_alloc_aligned_array<f64>(16) == nullptr);
    TEST_CHECK(fail_alloc.try_alloc_array<u64>((Limits<usize>::kMax) / sizeof(u64) + 1) == nullptr);
    TEST_CHECK(!oom_called);

    f64* simd_buf = default_allocator()->alloc_aligned_array<f64>(64, kSimdAlign);
    TEST_CHECK(simd_buf != nullptr);
    TEST_CHECK((reinterpret_cast<usize>(simd_buf) & (kSimdAlign - 1)) == 0);
    default_allocator()->free_aligned_array(simd_buf, 64, kSimdAlign);

    set_oom_handler(nullptr, nullptr);

    // 2. Arena spillover (giant exact block + primary slab continuation + bump-chunk exhaustion + nested ArenaTemp)
    CountingUpstream upstream_stats{};
    Allocator upstream = upstream_stats.make_allocator();
    TrackedObj::live_count = 0;
    {
        // Reserve 128 KiB (2 commit granules) so initial offset < 64 KiB leaves > 64 KiB remaining on primary slab
        Arena arena(128 * 1024, &upstream);
        TEST_CHECK(arena.reserved() == 128 * 1024);
        TEST_CHECK(arena.upstream_allocator() == &upstream);

        auto base_slice = arena.zero_slice<u8>(16 * 1024);
        TEST_CHECK(base_slice.size() == 16 * 1024 && base_slice[0] == 0 && base_slice[16383] == 0);
        TEST_CHECK(arena.used() == 16 * 1024 && arena.overflow_used() == 0);
        TEST_CHECK(upstream_stats.live_blocks == 0);

        {
            ArenaTemp t1 = arena.begin_temp();
            // Giant 512 KiB allocation exceeds 128 KiB slab while > 64 KiB remains -> immutable OverflowBlock
            auto giant = t1.alloc_slice<u8>(512 * 1024, kSimdAlign);
            TEST_CHECK(giant.size() == 512 * 1024);
            TEST_CHECK((reinterpret_cast<usize>(giant.data()) & (kSimdAlign - 1)) == 0);
            mem_set(giant.data(), 0xAB, giant.size());
            TEST_CHECK(upstream_stats.live_blocks == 1);
            TEST_CHECK(arena.overflow_used() == 512 * 1024);

            // Small allocation still bumps on the primary slab (does NOT waste remaining slab!)
            auto small_after_giant = t1.alloc_slice<u8>(8 * 1024);
            TEST_CHECK(small_after_giant.size() == 8 * 1024);
            TEST_CHECK(upstream_stats.live_blocks == 1);
            TEST_CHECK(arena.overflow_used() == 512 * 1024);

            TrackedObj* outer_obj = arena.create<TrackedObj>(111);
            TEST_CHECK(outer_obj->value == 111 && TrackedObj::live_count == 1);

            const usize mark_before_t2 = arena.used();
            {
                ArenaTemp t2 = arena.begin_temp();
                // Exhaust remaining primary slab -> transitions to >= 1 MiB overflow bump chunk
                auto exhaust = t2.alloc_slice<u8>(120 * 1024);
                TEST_CHECK(exhaust.size() == 120 * 1024);
                TEST_CHECK(upstream_stats.live_blocks == 2);

                // Grow ArenaArray inside the overflow bump chunk (exercises try_extend on bump chunk)
                ArenaArray<i64> bump_arr(t2, 8);
                for (i64 i = 0; i < 2048; ++i) {
                    bump_arr.push_back(i * 7);
                }
                TEST_CHECK(bump_arr.size() == 2048 && bump_arr[2047] == 2047 * 7);
                TEST_CHECK(upstream_stats.live_blocks == 2);

                const f64 src_vals[4] = {1.5, -2.5, 3.25, 8.0};
                auto copied = t2.copy_slice<f64>(ArrayRef<f64>(src_vals, 4), kSimdAlign);
                TEST_CHECK((reinterpret_cast<usize>(copied.data()) & (kSimdAlign - 1)) == 0);
                TEST_CHECK(copied[0] == 1.5 && copied[3] == 8.0);

                TrackedObj* inner_obj = arena.create<TrackedObj>(222);
                TEST_CHECK(inner_obj->value == 222 && TrackedObj::live_count == 2);
            }
            // Inner temp rewound: bump chunk freed, inner dtor ran, giant block & outer_obj intact
            TEST_CHECK(TrackedObj::live_count == 1 && outer_obj->value == 111);
            TEST_CHECK(giant[0] == 0xAB && giant[512 * 1024 - 1] == 0xAB);
            TEST_CHECK(upstream_stats.live_blocks == 1);
            TEST_CHECK(arena.used() == mark_before_t2);
        }

        // Outer temp rewound: giant block freed, outer dtor ran, back to 16 KiB on primary slab
        TEST_CHECK(TrackedObj::live_count == 0);
        TEST_CHECK(upstream_stats.live_blocks == 0 && upstream_stats.live_bytes == 0);
        TEST_CHECK(upstream_stats.total_allocs == 2);
        TEST_CHECK(arena.overflow_used() == 0 && arena.used() == 16 * 1024);

        arena.reset();
        TEST_CHECK(arena.used() == 0);
    }
    TEST_CHECK(upstream_stats.live_blocks == 0 && upstream_stats.live_bytes == 0);

    // 3. Failing upstream on exhausted arena returns nullptr from try_alloc / Arena::allocator() without aborting
    Arena tiny_arena(64 * 1024, &fail_alloc);
    void* ok_slab = tiny_arena.try_alloc(32 * 1024, 16);
    TEST_CHECK(ok_slab != nullptr);
    void* oom_spill = tiny_arena.allocator()->try_alloc_bytes(128 * 1024, kSimdAlign);
    TEST_CHECK(oom_spill == nullptr);

    // 4. Scratch overload disambiguation (get_scratch(), get_scratch(nullptr), get_scratch(Allocator*))
    ArenaTemp s_null = get_scratch(nullptr);
    ArenaTemp s_conflict = get_scratch(s_null.allocator());
    TEST_CHECK(&s_null.arena() != &s_conflict.arena());
}

constexpr bool verify_constexpr_checked_and_sat() {
    const auto sum32 = checked_add<i32>(100, 200);
    if (!sum32 || *sum32 != 300) return false;
    if (checked_add<i32>(Limits<i32>::kMax, 1)) return false;
    if (checked_add<i32>(Limits<i32>::kMin, -1)) return false;

    if (checked_sub<u32>(5u, 6u)) return false;
    const auto diff_u32 = checked_sub<u32>(10u, 4u);
    if (!diff_u32 || *diff_u32 != 6u) return false;

    if (checked_mul<i64>(Limits<i64>::kMin, -1)) return false;
    const auto prod64 = checked_mul<i64>(-123456, 789);
    if (!prod64 || *prod64 != -123456LL * 789LL) return false;

    if (sat_add<u8>(250, 20) != 255) return false;
    if (sat_sub<u8>(5, 20) != 0) return false;
    if (sat_add<i8>(120, 20) != 127) return false;
    if (sat_add<i8>(-120, -20) != -128) return false;
    if (sat_sub<i8>(-120, 20) != -128) return false;
    if (sat_sub<i8>(120, -20) != 127) return false;
    if (sat_mul<i16>(1000, 100) != Limits<i16>::kMax) return false;
    if (sat_mul<i16>(-1000, 100) != Limits<i16>::kMin) return false;
    if (sat_mul<u16>(1000, 100) != Limits<u16>::kMax) return false;

    if (sat_cast<u8>(-5) != 0 || sat_cast<u8>(300) != 255 || sat_cast<u8>(42) != 42) return false;
    if (sat_cast<i8>(200) != 127 || sat_cast<i8>(-200) != -128) return false;
    if (sat_cast<i64>(Limits<u64>::kMax) != Limits<i64>::kMax) return false;

    if (round_sat<u8>(-3.2) != 0 || round_sat<u8>(254.6) != 255 || round_sat<u8>(1e9) != 255) return false;
    if (round_sat<i8>(-129.0) != -128 || round_sat<i8>(126.5) != 127 || round_sat<i8>(-0.5) != -1) return false;
    if (round_sat<i16>(Limits<f64>::quiet_nan()) != 0) return false;
    if (round_sat<i32>(Limits<f64>::infinity()) != Limits<i32>::kMax) return false;
    if (round_sat<i32>(-Limits<f64>::infinity()) != Limits<i32>::kMin) return false;

    return true;
}

void test_step0_checked_sat_and_endian() {
    static_assert(verify_constexpr_checked_and_sat());
    TEST_CHECK(verify_constexpr_checked_and_sat());

    TEST_CHECK(!checked_mul<usize>(Limits<usize>::kMax, 2).has_value());
    const auto prod_sz = checked_mul<usize>(1024, 2048);
    TEST_CHECK(prod_sz.has_value() && *prod_sz == 2097152);

    // Unaligned little-endian and big-endian load/store
    u8 buf[16]{};
    write_le16(buf + 1, 0x1234u);
    TEST_CHECK(buf[1] == 0x34u && buf[2] == 0x12u && read_le16(buf + 1) == 0x1234u);

    write_be16(buf + 1, 0x1234u);
    TEST_CHECK(buf[1] == 0x12u && buf[2] == 0x34u && read_be16(buf + 1) == 0x1234u);

    write_le32(buf + 3, 0xDEADBEEFu);
    TEST_CHECK(buf[3] == 0xEFu && buf[6] == 0xDEu && read_le32(buf + 3) == 0xDEADBEEFu);

    write_be32(buf + 3, 0xDEADBEEFu);
    TEST_CHECK(buf[3] == 0xDEu && buf[6] == 0xEFu && read_be32(buf + 3) == 0xDEADBEEFu);

    constexpr u64 kVal64 = 0x0123456789ABCDEFULL;
    write_le64(buf + 5, kVal64);
    TEST_CHECK(buf[5] == 0xEFu && buf[12] == 0x01u && read_le64(buf + 5) == kVal64);

    write_be64(buf + 5, kVal64);
    TEST_CHECK(buf[5] == 0x01u && buf[12] == 0xEFu && read_be64(buf + 5) == kVal64);
}

void test_stage0_fs_thread_pool_and_array_init() {
    // 1. Array / SmallArray / FixedArray initializer_list & (count, 0) disambiguation
    static_assert(!IsCopyConstructible<String>);
    static_assert(IsCopyConstructible<i32>);
    Array<String> empty_move_only{};
    TEST_CHECK(empty_move_only.empty());

    Array<i32> arr_il = {10, 20, 30, 40};
    TEST_CHECK(arr_il.size() == 4 && arr_il[0] == 10 && arr_il[3] == 40);
    SmallArray<i32, 2> sarr_il = {1, 2, 3};
    TEST_CHECK(sarr_il.size() == 3 && !sarr_il.is_inline() && sarr_il[2] == 3);
    FixedArray<i32, 4> farr_il = {7, 8, 9};
    TEST_CHECK(farr_il.size() == 3 && farr_il[1] == 8);

    // 2. PathBuf, path_append, multi-part path_join, fs_is_dir/file, fs_absolute, fs_realpath, fs_walk_dir, fs_remove_all
    PathBuf pbuf("alpha\\beta");
    path_append(pbuf, "gamma\\delta");
    TEST_CHECK(pbuf == "alpha/beta/gamma/delta");
    path_append(pbuf, pbuf.substr(0, 5)); // self-aliasing append
    TEST_CHECK(pbuf == "alpha/beta/gamma/delta/alpha");

    String j3 = path_join("root", "sub\\dir", "leaf.txt");
    TEST_CHECK(j3 == "root/sub/dir/leaf.txt");
    String j4 = path_join("/var", "tmp", "keel", "out.bin");
    TEST_CHECK(j4 == "/var/tmp/keel/out.bin");

    auto tmp_res = fs_temp_dir();
    TEST_CHECK(tmp_res.is_ok());
    String base_dir = path_join(*tmp_res, "keel_stage0_fs_test");
    TEST_CHECK(fs_remove_all(base_dir).is_ok()); // idempotent on non-existent path
    TEST_CHECK(fs_remove_all(base_dir).is_ok());

    String sub_a = path_join(base_dir, "a", "nested");
    String sub_b = path_join(base_dir, "b");
    String outside_dir = path_join(*tmp_res, "keel_stage0_outside_target");
    TEST_CHECK(fs_remove_all(outside_dir).is_ok());
    TEST_CHECK(fs_create_dirs(sub_a).is_ok());
    TEST_CHECK(fs_create_dirs(sub_b).is_ok());
    TEST_CHECK(fs_create_dirs(outside_dir).is_ok());

    String f1 = path_join(sub_a, "one.txt");
    String f2 = path_join(sub_b, "two.txt");
    String outside_file = path_join(outside_dir, "keep.txt");
    TEST_CHECK(fs_write_text(f1, "hello").is_ok());
    TEST_CHECK(fs_write_text(f2, "world").is_ok());
    TEST_CHECK(fs_write_text(outside_file, "survive").is_ok());

    TEST_CHECK(fs_is_dir(base_dir) && !fs_is_file(base_dir));
    TEST_CHECK(fs_is_file(f1) && !fs_is_dir(f1));
    TEST_CHECK(!fs_is_dir(path_join(base_dir, "missing")) && !fs_is_file(path_join(base_dir, "missing")));

    auto abs_rel = fs_absolute("relative_test_dir/../leaf.txt");
    TEST_CHECK(abs_rel.is_ok() && path_is_absolute(*abs_rel) && abs_rel->ends_with("/leaf.txt"));

    auto rp = fs_realpath(f1);
    TEST_CHECK(rp.is_ok() && path_is_absolute(*rp) && rp->ends_with("/one.txt"));

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
    String sym_dir = path_join(base_dir, "link_to_outside");
    TEST_CHECK(::symlink(outside_dir.c_str(), sym_dir.c_str()) == 0);
#endif

    usize walk_files = 0;
    usize walk_dirs = 0;
    TEST_CHECK(fs_walk_dir(base_dir, [&](const DirEntry& e) -> bool {
        if (e.is_file) ++walk_files;
        if (e.is_dir) ++walk_dirs;
        return true;
    }).is_ok());
    TEST_CHECK(walk_files == 2); // Must NOT traverse into `link_to_outside` (`keep.txt`)!
    TEST_CHECK(walk_dirs >= 3);

    usize early_count = 0;
    TEST_CHECK(fs_walk_dir(base_dir, [&](const DirEntry&) -> bool {
        ++early_count;
        return false;
    }).is_ok());
    TEST_CHECK(early_count == 1);

    TEST_CHECK(fs_remove_all(base_dir).is_ok());
    TEST_CHECK(!fs_exists(base_dir));
    TEST_CHECK(fs_is_file(outside_file)); // Symlink target survived!
    TEST_CHECK(fs_remove_all(outside_dir).is_ok());

    // 3. ThreadPool & parallel_for (custom allocator, max_workers, nested dispatch, exception safety)
    TEST_CHECK(hardware_concurrency() >= 1);

    CountingUpstream tp_stats{};
    Allocator tp_alloc = tp_stats.make_allocator();
    {
        ThreadPool pool(4, &tp_alloc);
        constexpr usize kN = 50000;
        Array<u64> out(kN, 0);

        pool.run(kN, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) {
                out[i] = as<u64>(i) * 3ULL + 1ULL;
            }
        });
        for (usize i = 0; i < kN; ++i) {
            if (out[i] != as<u64>(i) * 3ULL + 1ULL) {
                TEST_CHECK(false);
                break;
            }
        }

        // Nested dispatch inside a worker chunk must run inline without deadlocking + max_workers cap
        pool.run(64, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) {
                u64 inner_sum = 0;
                pool.run(16, [&](usize ib, usize ie) {
                    for (usize j = ib; j < ie; ++j) inner_sum += j;
                });
                out[i] = inner_sum;
            }
        }, 2);
        TEST_CHECK(out[0] == 120 && out[63] == 120);

        // Edge cases: count < num_workers and count == 0
        pool.run(2, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) out[i] = 999;
        });
        TEST_CHECK(out[0] == 999 && out[1] == 999);
        pool.run(0, [&](usize, usize) { TEST_CHECK(false); });

#if KEEL_HAS_EXCEPTIONS
        bool caught_caller = false;
        try {
            pool.run(1024, [&](usize b, usize) {
                if (b == 0) throw Exception("chunk0_boom");
            });
        } catch (const Exception& ex) {
            caught_caller = (ex.message() == "chunk0_boom");
        }
        TEST_CHECK(caught_caller);

        if (pool.num_workers() > 1) {
            bool caught_worker = false;
            try {
                pool.run(1024, [&](usize b, usize) {
                    if (b > 0) throw Exception("worker_boom");
                });
            } catch (const Exception& ex) {
                caught_worker = (ex.message() == "worker_boom");
            }
            TEST_CHECK(caught_worker);
        }
#endif
    }
    TEST_CHECK(tp_stats.live_blocks == 0 && tp_stats.live_bytes == 0);

    // Global parallel_for below and above threshold
    Array<u32> pf_buf(4096, 0);
    parallel_for(pf_buf.size(), 8192, [&](usize b, usize e) {
        for (usize i = b; i < e; ++i) pf_buf[i] = 1u;
    });
    TEST_CHECK(pf_buf[0] == 1u && pf_buf[4095] == 1u);

    parallel_for(pf_buf.size(), 64, [&](usize b, usize e) {
        for (usize i = b; i < e; ++i) pf_buf[i] = as<u32>(i * 2);
    }, 4);
    TEST_CHECK(pf_buf[0] == 0u && pf_buf[4095] == 8190u);
}

void test_env_process_and_dynlib() {
    // 1. Environment variables (env_get / env_get_or_empty / env_has / env_set / env_unset)
    const char* kKey = "KEEL_TEST_ENV_VAR_9F3A";
    TEST_CHECK(env_unset(kKey).is_ok());
    TEST_CHECK(!env_has(kKey));
    TEST_CHECK(!env_get(kKey).has_value());
    TEST_CHECK(env_get_or_empty(kKey).empty());

    // Invalid names rejected
    TEST_CHECK(env_set("", "x").code == ErrorCode::InvalidArgument);
    TEST_CHECK(env_set("BAD=NAME", "x").code == ErrorCode::InvalidArgument);
    TEST_CHECK(env_unset("").code == ErrorCode::InvalidArgument);
    TEST_CHECK(env_unset("BAD=NAME").code == ErrorCode::InvalidArgument);

    // Non-empty value with custom allocator tracking
    CountingUpstream env_stats{};
    Allocator env_alloc = env_stats.make_allocator();
    {
        TEST_CHECK(env_set(kKey, "hello_keel_42").is_ok());
        TEST_CHECK(env_has(kKey));
        Optional<String> v = env_get(kKey, &env_alloc);
        TEST_CHECK(v.has_value() && *v == "hello_keel_42");
        String v2 = env_get_or_empty(kKey, &env_alloc);
        TEST_CHECK(v2 == "hello_keel_42");

        // Distinguish explicitly empty value "" from unset (kNullOpt)
        TEST_CHECK(env_set(kKey, "").is_ok());
        TEST_CHECK(env_has(kKey));
        Optional<String> empty_v = env_get(kKey, &env_alloc);
        TEST_CHECK(empty_v.has_value() && empty_v->empty());

        TEST_CHECK(env_unset(kKey).is_ok());
        TEST_CHECK(!env_has(kKey));
        TEST_CHECK(!env_get(kKey, &env_alloc).has_value());
    }
    TEST_CHECK(env_stats.live_blocks == 0 && env_stats.live_bytes == 0);

    // 2. Process execution (process_which / process_run / process_run_shell)
#if !defined(__EMSCRIPTEN__)
#if defined(_WIN32)
    TEST_CHECK(process_which("cmd").has_value());
#else
    Optional<String> sh_path = process_which("sh");
    TEST_CHECK(sh_path.has_value() && !sh_path->empty());
    TEST_CHECK(!process_which("keel_definitely_nonexistent_cmd_987654").has_value());
    TEST_CHECK(!process_which("-v").has_value());
    TEST_CHECK(!process_which("").has_value());

    // Direct argv execution without shell (spaces & metacharacters stay literal)
    {
        const StringRef argv[] = {"/bin/sh", "-c", "printf '%s' \"$1\"", "sh", "a b; echo injected"};
        Result<ProcessOutput> r = process_run(ArrayRef<StringRef>(argv, 5));
        TEST_CHECK(r.is_ok() && r->ok());
        TEST_CHECK(r->stdout_text == "a b; echo injected");
        TEST_CHECK(r->stderr_text.empty());
    }

    // Separate stdout vs stderr capture, plus merge_stderr
    {
        Result<ProcessOutput> sep = process_run_shell("printf out_msg; printf err_msg >&2");
        TEST_CHECK(sep.is_ok() && sep->ok());
        TEST_CHECK(sep->stdout_text == "out_msg");
        TEST_CHECK(sep->stderr_text == "err_msg");

        ProcessOptions merged_opts;
        merged_opts.merge_stderr = true;
        Result<ProcessOutput> mrg = process_run_shell("printf out_msg; printf err_msg >&2", merged_opts);
        TEST_CHECK(mrg.is_ok() && mrg->ok());
        TEST_CHECK(mrg->stdout_text.contains("out_msg"));
        TEST_CHECK(mrg->stdout_text.contains("err_msg"));
        TEST_CHECK(mrg->stderr_text.empty());
    }

    // Non-zero exit code + child env override + cwd + max_output_bytes cap
    {
        const ProcessEnvVar child_env[] = {{"KEEL_CHILD_ONLY_VAR", "child_val_77"}};
        ProcessOptions opts;
        opts.env = ArrayRef<ProcessEnvVar>(child_env, 1);
        opts.cwd = "/tmp";
        Result<ProcessOutput> r = process_run_shell("printf '%s|%s' \"$KEEL_CHILD_ONLY_VAR\" \"$(pwd -P)\"; exit 7", opts);
        TEST_CHECK(r.is_ok() && !r->ok() && r->exit_code == 7);
        TEST_CHECK(r->stdout_text.starts_with("child_val_77|"));
        TEST_CHECK(!env_has("KEEL_CHILD_ONLY_VAR")); // Parent env untouched

        ProcessOptions cap_opts;
        cap_opts.max_output_bytes = 5;
        Result<ProcessOutput> capped = process_run_shell("printf '0123456789abcdef'", cap_opts);
        TEST_CHECK(capped.is_ok() && capped->ok());
        TEST_CHECK(capped->stdout_text == "01234");
    }

    // Nonexistent program returns NotFound error
    {
        const StringRef bad_argv[] = {"keel_definitely_nonexistent_binary_987654"};
        Result<ProcessOutput> r = process_run(ArrayRef<StringRef>(bad_argv, 1));
        TEST_CHECK(r.is_err() && r.error().code == ErrorCode::NotFound);
    }
#endif

    // 3. DynLib (dlopen / LoadLibraryW wrapper)
    TEST_CHECK(!dynlib_extension().empty());
    {
        Result<DynLib> empty_res = DynLib::open("", DynLibFlags::Local);
        TEST_CHECK(empty_res.is_err() && empty_res.error().code == ErrorCode::InvalidArgument);

        Result<DynLib> bad_res = DynLib::open("/nonexistent/keel_missing_lib_987654.so", DynLibFlags::Local);
        TEST_CHECK(bad_res.is_err());

#if defined(__linux__)
        Result<DynLib> libm = DynLib::open("libm.so.6", DynLibFlags::Local | DynLibFlags::Lazy);
        TEST_CHECK(libm.is_ok() && libm->is_open());
        using CosFn = f64 (*)(f64);
        CosFn cos_fn = libm->symbol<CosFn>("cos");
        TEST_CHECK(cos_fn != nullptr);
        if (cos_fn) {
            TEST_CHECK(cos_fn(0.0) == 1.0);
        }
        TEST_CHECK(libm->symbol_raw("keel_nonexistent_sym_987654") == nullptr);

        // Move semantics & close
        DynLib moved = keel::move(*libm);
        TEST_CHECK(!libm->is_open() && moved.is_open());
        moved.close();
        TEST_CHECK(!moved.is_open());
#endif
    }

    // 4. process_memory_info() & process_rss_bytes()
    {
        const ProcessMemoryInfo mem = process_memory_info();
        const u64 rss = process_rss_bytes();
#if defined(__linux__) || defined(__APPLE__) || defined(_WIN32)
        TEST_CHECK(mem.rss_bytes > 0 && mem.rss_bytes < (1ULL << 44));
        TEST_CHECK(mem.private_bytes > 0 && mem.private_bytes <= mem.rss_bytes + (64ULL << 20));
        TEST_CHECK(mem.commit_bytes > 0 && mem.commit_bytes < (1ULL << 48));
        TEST_CHECK(rss > 0 && rss < (1ULL << 44));
#else
        keel::unused(mem, rss);
#endif
    }
#endif
}

void test_md_ref_layouts() {
    // 1. Row-major (LayoutRight default) vs Column-major (LayoutLeft / ColMdRef)
    {
        // Column-major 2x3 matrix:
        //   [10  30  50]
        //   [20  40  60]
        // Memory: [10, 20, 30, 40, 50, 60]
        f64 buf[6] = {10.0, 20.0, 30.0, 40.0, 50.0, 60.0};
        ColMdRef<f64, 2> colView(ArrayRef<f64>(buf, 6), 2, 3);
        TEST_CHECK(colView && !colView.empty());
        TEST_CHECK(colView.is_col_major() && !colView.is_row_major());
        TEST_CHECK(colView.extent(0) == 2 && colView.extent(1) == 3 && colView.size() == 6);
        TEST_CHECK(colView.stride(0) == 1 && colView.stride(1) == 2);
        TEST_CHECK(colView(0, 0) == 10.0 && colView(1, 0) == 20.0);
        TEST_CHECK(colView(0, 1) == 30.0 && colView(1, 1) == 40.0);
        TEST_CHECK(colView(0, 2) == 50.0 && colView(1, 2) == 60.0);

        // Contiguous column extraction (Rank == 2, LayoutLeft)
        ArrayRef<f64> c1 = colView.col(1);
        TEST_CHECK(c1.size() == 2 && c1[0] == 30.0 && c1[1] == 40.0);

        // subview & slice along outermost axis (columns for LayoutLeft)
        ColMdRef<f64, 1> sub2 = colView.subview(2);
        TEST_CHECK(sub2.extent(0) == 2 && sub2(0) == 50.0 && sub2(1) == 60.0);
        ColMdRef<f64, 2> sl = colView.slice(1, 2);
        TEST_CHECK(sl.extent(0) == 2 && sl.extent(1) == 2);
        TEST_CHECK(sl(0, 0) == 30.0 && sl(1, 1) == 60.0);

        // Strided conversion & zero-copy transpose between LayoutLeft <-> LayoutRight
        StridedMdRef<f64, 2> st = colView.strided();
        TEST_CHECK(st.stride(0) == 1 && st.stride(1) == 2);
        TEST_CHECK(!st.is_contiguous<LayoutRight>() && st.is_contiguous<LayoutLeft>());
        ColMdRef<f64, 2> backCol = st.as_contiguous<LayoutLeft>();
        TEST_CHECK(backCol == colView);
        TEST_CHECK(!st.as_contiguous<LayoutRight>());

        StridedMdRef<f64, 2> stT = st.transpose();
        TEST_CHECK(stT.extent(0) == 3 && stT.extent(1) == 2);
        TEST_CHECK(stT.is_contiguous<LayoutRight>() && !stT.is_contiguous<LayoutLeft>());
        MdRef<f64, 2> rowT = stT.as_contiguous<LayoutRight>();
        TEST_CHECK(rowT && rowT.is_row_major());
        TEST_CHECK(rowT(0, 0) == 10.0 && rowT(0, 1) == 20.0 && rowT(2, 1) == 60.0);
        TEST_CHECK(rowT.row(1)[0] == 30.0 && rowT.row(1)[1] == 40.0);
    }

    // 2. Mutable LayoutLeft 3D volume: rows x cols x pages (page = outermost axis)
    {
        i32 vol[24]{};
        MutColMdRef<i32, 3> mv(MutArrayRef<i32>(vol, 24), 2, 3, 4);
        TEST_CHECK(mv.stride(0) == 1 && mv.stride(1) == 2 && mv.stride(2) == 6);
        for (usize p = 0; p < 4; ++p) {
            for (usize c = 0; c < 3; ++c) {
                for (usize r = 0; r < 2; ++r) {
                    mv(r, c, p) = as<i32>(p * 100 + c * 10 + r);
                }
            }
        }
        TEST_CHECK(vol[0] == 0 && vol[1] == 1 && vol[2] == 10 && vol[6] == 100 && vol[23] == 321);
        MutColMdRef<i32, 2> page2 = mv.subview(2);
        TEST_CHECK(page2.extent(0) == 2 && page2.extent(1) == 3);
        TEST_CHECK(page2(1, 2) == 221);
        page2.col(0)[1] = 999;
        TEST_CHECK(mv(1, 0, 2) == 999);

        MutStridedMdRef<i32, 3> msv = mv.strided();
        TEST_CHECK(msv.is_contiguous<LayoutLeft>() && !msv.is_contiguous<LayoutRight>());
        TEST_CHECK(msv.as_contiguous<LayoutLeft>().data() == vol);
    }

    // 3. Constexpr verification for LayoutLeft & 2D/3D/1D aliases + ArrayRef helpers
    static constexpr i32 kData[6] = {1, 2, 3, 4, 5, 6};
    constexpr ArrayRef<i32> kArr(kData);
    static_assert(kArr.first(2)[0] == 1 && kArr.first(2)[1] == 2 && kArr.first(2).size() == 2);
    static_assert(kArr.last(2)[0] == 5 && kArr.last(2)[1] == 6 && kArr.last(2).size() == 2);
    static_assert(kArr.drop_front(2)[0] == 3 && kArr.drop_front(2).size() == 4);
    static_assert(kArr.drop_back(2).back() == 4 && kArr.drop_back(2).size() == 4);
    static_assert(kArr.size_bytes() == 6 * sizeof(i32));
    constexpr MatRef<i32> kCol(ArrayRef<i32>(kData, 6), 2, 3);
    static_assert(kCol.rows() == 2 && kCol.cols() == 3);
    static_assert(kCol(0, 0) == 1 && kCol(1, 0) == 2 && kCol(0, 2) == 5 && kCol(1, 2) == 6);
    static constexpr i32 kVolData[8] = {10, 11, 20, 21, 30, 31, 40, 41};
    constexpr VolRef<i32> kVol(ArrayRef<i32>(kVolData, 8), 2, 2, 2);
    static_assert(kVol(0, 0, 0) == 10 && kVol(1, 0, 0) == 11 && kVol(0, 1, 0) == 20 && kVol(1, 1, 1) == 41);
    constexpr RowVolRef<i32> kRowVol(ArrayRef<i32>(kVolData, 8), 2, 2, 2);
    static_assert(kRowVol(0, 0, 1) == 11 && kRowVol(1, 0, 0) == 30);

    {
        u32 mutBuf[4] = {0x01020304u, 0x05060708u, 0x090A0B0Cu, 0x0D0E0F10u};
        MutArrayRef<u32> mr(mutBuf);
        TEST_CHECK(mr.first(2).size() == 2 && mr.last(2)[0] == 0x090A0B0Cu);
        TEST_CHECK(mr.drop_front()[0] == 0x05060708u && mr.drop_back().size() == 3);
        TEST_CHECK(mr.size_bytes() == 16);
        ByteRef roBytes = mr.as_bytes();
        MutByteRef rwBytes = mr.as_mut_bytes();
        TEST_CHECK(roBytes.size() == 16 && rwBytes.size() == 16 && roBytes.data() == rwBytes.data());
        rwBytes[0] ^= 0xFFu;
        TEST_CHECK(roBytes[0] == rwBytes[0]);
    }
    static_assert(kCol.col(1)[0] == 3 && kCol.col(1)[1] == 4);
    static_assert(kCol.row(0)(0) == 1 && kCol.row(0)(1) == 3 && kCol.row(0)(2) == 5);
    static_assert(kCol.row(1)(0) == 2 && kCol.row(1)(1) == 4 && kCol.row(1)(2) == 6);
    static_assert(kCol.submatrix(0, 1, 2, 2)(1, 1) == 6);
    static_assert(kCol.diag()(0) == 1 && kCol.diag()(1) == 4 && kCol.diag().size() == 2);
    static_assert(kCol.diag(1)(0) == 3 && kCol.diag(1)(1) == 6 && kCol.diag(1).size() == 2);
    static_assert(kCol.diag(-1)(0) == 2 && kCol.diag(-1).size() == 1);
    static_assert(kCol.diag(5).empty() && kCol.diag(-5).empty());
    static_assert(kCol.strided().transpose().as_contiguous<LayoutRight>()(2, 1) == 6);
    constexpr StridedVecRef<i32> kSv(ArrayRef<i32>(kData, 6), 3, 2);
    static_assert(kSv.size() == 3 && kSv(0) == 1 && kSv(1) == 3 && kSv(2) == 5);

    {
        i32 m_buf[12] = {};
        MutMatRef<i32> mm(MutArrayRef<i32>(m_buf, 12), 3, 4);
        mm.diag().fill(7);
        mm.diag(1).fill(9);
        mm.diag(-1).fill(-3);
        TEST_CHECK(mm(0, 0) == 7 && mm(1, 1) == 7 && mm(2, 2) == 7);
        TEST_CHECK(mm(0, 1) == 9 && mm(1, 2) == 9 && mm(2, 3) == 9);
        TEST_CHECK(mm(1, 0) == -3 && mm(2, 1) == -3);
        mm.submatrix(1, 2, 2, 2).fill(42);
        TEST_CHECK(mm(1, 2) == 42 && mm(2, 2) == 42 && mm(1, 3) == 42 && mm(2, 3) == 42);
        mm.row(0).fill(11);
        TEST_CHECK(mm(0, 0) == 11 && mm(0, 1) == 11 && mm(0, 2) == 11 && mm(0, 3) == 11);

        MutRowMatRef<i32> rm(MutArrayRef<i32>(m_buf, 12), 3, 4);
        rm.col(3).fill(55);
        TEST_CHECK(rm(0, 3) == 55 && rm(1, 3) == 55 && rm(2, 3) == 55);
        TEST_CHECK(rm.as_ref().col(3)(2) == 55);

        // Strided views must never decay to contiguous ArrayRef / MutArrayRef, while contiguous 1D/2D views convert to StridedMdRef
        static_assert(!detail::ConvertibleTo<StridedVecRef<i32>, ArrayRef<i32>>);
        static_assert(!detail::ConvertibleTo<MutStridedVecRef<i32>, ArrayRef<i32>>);
        static_assert(!detail::ConvertibleTo<MutStridedVecRef<i32>, MutArrayRef<i32>>);
        static_assert(detail::ConvertibleTo<ArrayRef<i32>, StridedVecRef<i32>>);
        static_assert(detail::ConvertibleTo<MutArrayRef<i32>, StridedVecRef<i32>>);
        static_assert(detail::ConvertibleTo<MutArrayRef<i32>, MutStridedVecRef<i32>>);
        static_assert(detail::ConvertibleTo<MutMatRef<i32>, StridedMatRef<i32>>);
        StridedMatRef<i32> sm_from_mut = mm;
        StridedVecRef<i32> sv_from_arr = ArrayRef<i32>(m_buf, 4);
        TEST_CHECK(sm_from_mut.rows() == 3 && sm_from_mut.cols() == 4 && sv_from_arr.size() == 4 && sv_from_arr.stride(0) == 1);
    }

    // 4. ErrorCode 1.0 extensions & bounds-checked utf8_encode(u32, MutStringRef)
    TEST_CHECK(!error_message(ErrorCode::Singular).empty());
    TEST_CHECK(!error_message(ErrorCode::NotConverged).empty());
    TEST_CHECK(!error_message(ErrorCode::VerificationFailed).empty());
    TEST_CHECK(!error_message(ErrorCode::Cancelled).empty());
    char u8_small[2]{};
    char u8_ok[4]{};
    TEST_CHECK(utf8_encode(0x0416u, u8_small) == 2u);
    TEST_CHECK(utf8_encode(0x20ACu, u8_small) == 0u); // 3-byte codepoint safely rejected on 2-byte buffer
    TEST_CHECK(utf8_encode(0x1F600u, u8_ok) == 4u);
}

void test_process_time_memory_trim_and_ascii() {
    // 1. process_cpu_time_ns() should be monotonic and non-zero on native desktop OSes
    const u64 cpu0 = process_cpu_time_ns();
    volatile u64 sink = 0;
    u64 cpu1 = cpu0;
    for (i32 attempt = 0; attempt < 64 && cpu1 == 0; ++attempt) {
        for (u64 i = 0; i < 500000ULL; ++i) {
            sink += i * 3ULL;
        }
        cpu1 = process_cpu_time_ns();
    }
    keel::unused(sink);
#if defined(__EMSCRIPTEN__)
    TEST_CHECK(cpu0 == 0 && cpu1 == 0);
#else
    TEST_CHECK(cpu1 >= cpu0 && cpu1 > 0);
#endif

    // 2. memory_trim() should be safe to call before and after heap allocations
    {
        Array<u8> tmp;
        tmp.resize(1024u * 1024u);
    }
    memory_trim();

    // 3. wall_clock_ns(), local_time(), utc_time()
    const i64 wall_ns = wall_clock_ns();
    TEST_CHECK(wall_ns > 1577836800000000000LL); // After 2020-01-01 UTC
    TEST_CHECK(wall_clock_sec() == wall_ns / 1000000000LL || wall_clock_sec() >= 1577836800LL);

    const CalendarTime loc = local_time();
    TEST_CHECK(loc.year >= 2020 && loc.year <= 2200);
    TEST_CHECK(loc.month >= 1 && loc.month <= 12);
    TEST_CHECK(loc.day >= 1 && loc.day <= 31);
    TEST_CHECK(loc.hour >= 0 && loc.hour <= 23);
    TEST_CHECK(loc.minute >= 0 && loc.minute <= 59);
    TEST_CHECK(loc.second >= 0 && loc.second <= 59);
    TEST_CHECK(loc.millisecond >= 0 && loc.millisecond <= 999);
    TEST_CHECK(loc.day_of_week >= 0 && loc.day_of_week <= 6);
    TEST_CHECK(loc.day_of_year >= 1 && loc.day_of_year <= 366);

    const CalendarTime utc = utc_time();
    TEST_CHECK(utc.year >= 2020 && utc.year <= 2200);
    TEST_CHECK(utc.month >= 1 && utc.month <= 12);
    TEST_CHECK(utc.day >= 1 && utc.day <= 31);
    TEST_CHECK(utc.day_of_week >= 0 && utc.day_of_week <= 6);
    TEST_CHECK(utc.day_of_year >= 1 && utc.day_of_year <= 366);

    // 4. Constexpr ASCII helpers (including negative char safety)
    static_assert(is_ascii_digit('0') && is_ascii_digit('9') && !is_ascii_digit('a'));
    static_assert(is_ascii_hex_digit('a') && is_ascii_hex_digit('F') && !is_ascii_hex_digit('g'));
    static_assert(is_ascii_upper('A') && !is_ascii_upper('a'));
    static_assert(is_ascii_lower('z') && !is_ascii_lower('Z'));
    static_assert(is_ascii_alpha('M') && is_ascii_alpha('m') && !is_ascii_alpha('5'));
    static_assert(is_ascii_alnum('9') && is_ascii_alnum('K') && !is_ascii_alnum('_'));
    static_assert(is_ascii_space(' ') && is_ascii_space('\t') && is_ascii_space('\n') && !is_ascii_space('x'));
    static_assert(is_ascii_blank(' ') && is_ascii_blank('\t') && !is_ascii_blank('\n'));
    static_assert(is_ascii_cntrl('\0') && is_ascii_cntrl('\n') && is_ascii_cntrl('\x7F') && !is_ascii_cntrl(' '));
    static_assert(is_ascii_print(' ') && is_ascii_print('~') && !is_ascii_print('\x7F') && !is_ascii_print('\n'));
    static_assert(is_ascii_graph('!') && is_ascii_graph('~') && !is_ascii_graph(' ') && !is_ascii_graph('\n'));
    static_assert(is_ascii_punct('!') && is_ascii_punct('_') && !is_ascii_punct('A') && !is_ascii_punct(' '));
    static_assert(!is_ascii_digit(static_cast<char>(-1)) && !is_ascii_alpha(static_cast<char>(-128)));
    static_assert(!is_ascii_print(static_cast<char>(-1)) && !is_ascii_cntrl(static_cast<char>(-1)));
    static_assert(to_ascii_lower('A') == 'a' && to_ascii_lower('z') == 'z' && to_ascii_lower('7') == '7');
    static_assert(to_ascii_upper('a') == 'A' && to_ascii_upper('Z') == 'Z' && to_ascii_upper('!') == '!');
}

void test_user_dirs_and_process_lock() {
    // 1. User & executable directories
    auto exe = fs_exe_path();
    TEST_CHECK(exe.is_ok() && !exe->empty());
    auto exe_dir = fs_exe_dir();
    TEST_CHECK(exe_dir.is_ok() && !exe_dir->empty());
    if (exe.is_ok() && exe_dir.is_ok()) {
        TEST_CHECK(exe_dir->as_ref() == path_dirname(exe->as_ref()));
    }

    auto home = fs_home_dir();
    TEST_CHECK(home.is_ok() && !home->empty() && path_is_absolute(home->as_ref()));
    auto cfg = fs_config_dir();
    TEST_CHECK(cfg.is_ok() && !cfg->empty() && path_is_absolute(cfg->as_ref()));
    auto data = fs_data_dir();
    TEST_CHECK(data.is_ok() && !data->empty() && path_is_absolute(data->as_ref()));
    auto cache = fs_cache_dir();
    TEST_CHECK(cache.is_ok() && !cache->empty() && path_is_absolute(cache->as_ref()));

    // 2. fs_set_current_dir round-trip
    auto orig_cwd = fs_current_dir();
    auto tmp_dir = fs_temp_dir();
    TEST_CHECK(orig_cwd.is_ok() && tmp_dir.is_ok());
    if (orig_cwd.is_ok() && tmp_dir.is_ok()) {
        TEST_CHECK(fs_set_current_dir(StringRef{}).code == ErrorCode::InvalidArgument);
        TEST_CHECK(fs_set_current_dir(tmp_dir->as_ref()).is_ok());
        TEST_CHECK(fs_set_current_dir(orig_cwd->as_ref()).is_ok());
        auto restored = fs_current_dir();
        TEST_CHECK(restored.is_ok() && restored->as_ref() == orig_cwd->as_ref());
    }

    // 3. process_id() & ProcessLock exclusive single-instance locking
    const u64 pid = process_id();
    TEST_CHECK(pid > 0);

    TEST_CHECK(ProcessLock::try_acquire(StringRef{}).error().code == ErrorCode::InvalidArgument);

    const String app_id = format("keel.test.single_instance.{}", pid);
#if defined(__EMSCRIPTEN__)
    TEST_CHECK(ProcessLock::try_acquire(app_id.as_ref()).error().code == ErrorCode::NotSupported);
#else
    auto lock1 = ProcessLock::try_acquire(app_id.as_ref());
    TEST_CHECK(lock1.is_ok() && lock1->is_locked() && static_cast<bool>(*lock1));

    // Second acquisition while held must fail with AlreadyExists
    auto lock2 = ProcessLock::try_acquire(app_id.as_ref());
    TEST_CHECK(lock2.is_err() && lock2.error().code == ErrorCode::AlreadyExists);

    // Move transfer preserves lock without unlocking
    ProcessLock moved = keel::move(*lock1);
    TEST_CHECK(!lock1->is_locked() && moved.is_locked());
    auto lock3 = ProcessLock::try_acquire(app_id.as_ref());
    TEST_CHECK(lock3.is_err() && lock3.error().code == ErrorCode::AlreadyExists);

    // Distinct IDs that sanitize to the same prefix must not collide
    const String slash_id = format("keel/test/{}", pid);
    const String under_id = format("keel_test_{}", pid);
    auto lock_slash = ProcessLock::try_acquire(slash_id.as_ref());
    auto lock_under = ProcessLock::try_acquire(under_id.as_ref());
    TEST_CHECK(lock_slash.is_ok() && lock_under.is_ok());
    lock_slash->release();
    lock_under->release();

    // Release unlocks immediately so re-acquire succeeds
    moved.release();
    TEST_CHECK(!moved.is_locked());
    auto lock4 = ProcessLock::try_acquire(app_id.as_ref());
    TEST_CHECK(lock4.is_ok() && lock4->is_locked());
    lock4->release();
#endif

    // 4. Platform convention constants, fs_create_temp_dir, fs_set_mtime_now, dynlib_path_from_address, stack remaining
#if defined(_WIN32)
    static_assert(fs_native_sep() == '\\');
    static_assert(fs_path_list_sep() == ';');
    static_assert(fs_line_ending() == "\r\n");
    static_assert(process_exe_extension() == ".exe");
#else
    static_assert(fs_native_sep() == '/');
    static_assert(fs_path_list_sep() == ':');
    static_assert(fs_line_ending() == "\n");
    static_assert(process_exe_extension() == "");
#endif

    // fs_create_temp_dir & fs_set_mtime_now
    TEST_CHECK(fs_create_temp_dir("bad/prefix").error().code == ErrorCode::InvalidArgument);
    auto tdir1 = fs_create_temp_dir("keel_td_");
    auto tdir2 = fs_create_temp_dir("keel_td_");
    TEST_CHECK(tdir1.is_ok() && tdir2.is_ok());
    if (tdir1.is_ok() && tdir2.is_ok()) {
        TEST_CHECK(fs_is_dir(tdir1->as_ref()));
        TEST_CHECK(fs_is_dir(tdir2->as_ref()));
        TEST_CHECK(tdir1->as_ref() != tdir2->as_ref());

        const String fpath = path_join(tdir1->as_ref(), "stamp.txt");
        TEST_CHECK(fs_write_text(fpath.as_ref(), "hello").is_ok());
        TEST_CHECK(fs_set_mtime_now(fpath.as_ref()).is_ok());
        TEST_CHECK(fs_set_mtime_now(StringRef{}).code == ErrorCode::InvalidArgument);

        TEST_CHECK(fs_remove_all(tdir1->as_ref()).is_ok());
        TEST_CHECK(fs_remove_all(tdir2->as_ref()).is_ok());
    }

    // dynlib_path_from_address
    TEST_CHECK(dynlib_path_from_address(nullptr).error().code == ErrorCode::InvalidArgument);
    auto self_mod = dynlib_path_from_address(reinterpret_cast<const void*>(&test_user_dirs_and_process_lock));
#if defined(__EMSCRIPTEN__)
    TEST_CHECK(self_mod.is_err() && self_mod.error().code == ErrorCode::NotSupported);
#else
    TEST_CHECK(self_mod.is_ok() && !self_mod->empty() && fs_is_file(self_mod->as_ref()));
#endif

    // thread_stack_remaining_bytes
    const Optional<usize> rem_stack = thread_stack_remaining_bytes();
    TEST_CHECK(rem_stack.has_value() && *rem_stack > 16u * 1024u);
}

void test_arithmetic_casts() {
    // constexpr & runtime as<To>
    static_assert(as<f64>(42) == 42.0);
    static_assert(as<u8>(0x1234u & 0xFFu) == u8{0x34});
    static_assert(as<i32>(usize{7}) == 7);
    enum class TestEnum : u8 { kZero = 0, kOne = 1, kSeven = 7 };
    enum class SignedEnum : i8 { kNeg = -2, kZero = 0, kPos = 3 };
    static_assert(to_underlying(TestEnum::kSeven) == u8{7});
    static_assert(as<usize>(TestEnum::kSeven) == usize{7});
    static_assert(from_underlying<TestEnum>(u8{7}) == TestEnum::kSeven);
    static_assert(from_underlying<TestEnum>(i32{7}) == TestEnum::kSeven);
    static_assert(from_underlying<SignedEnum>(i32{-2}) == SignedEnum::kNeg);
    static_assert((DynLibFlags::Global | DynLibFlags::Lazy) == from_underlying<DynLibFlags>(u32{3}));
    // try_enum<E> — explicit & deduced E, signed/unsigned underlying, boundary & out-of-range cases
    static_assert(try_enum<TestEnum>(0, TestEnum::kZero, TestEnum::kSeven) == TestEnum::kZero);
    static_assert(try_enum<TestEnum>(7, TestEnum::kZero, TestEnum::kSeven) == TestEnum::kSeven);
    static_assert(try_enum(u64{1}, TestEnum::kZero, TestEnum::kSeven) == TestEnum::kOne);
    static_assert(!try_enum<TestEnum>(-1, TestEnum::kZero, TestEnum::kSeven).has_value());
    static_assert(!try_enum<TestEnum>(8, TestEnum::kZero, TestEnum::kSeven).has_value());
    static_assert(!try_enum<TestEnum>(300, TestEnum::kZero, TestEnum::kSeven).has_value());
    static_assert(try_enum(i64{-2}, SignedEnum::kNeg, SignedEnum::kPos) == SignedEnum::kNeg);
    static_assert(try_enum(i64{3}, SignedEnum::kNeg, SignedEnum::kPos) == SignedEnum::kPos);
    static_assert(!try_enum(i64{-3}, SignedEnum::kNeg, SignedEnum::kPos).has_value());
    static_assert(!try_enum(i64{4}, SignedEnum::kNeg, SignedEnum::kPos).has_value());
    static_assert(!try_enum(u64{1000}, SignedEnum::kNeg, SignedEnum::kPos).has_value());
    static_assert(!try_enum(i32{1}, TestEnum::kSeven, TestEnum::kZero).has_value()); // inverted bounds
    // Reject bool / floating-point inputs at compile time
    constexpr auto can_from_underlying = []<typename T>(T v) { return requires { from_underlying<TestEnum>(v); }; };
    constexpr auto can_try_enum = []<typename T>(T v) {
        return requires { try_enum<TestEnum>(v, TestEnum::kZero, TestEnum::kSeven); };
    };
    static_assert(can_from_underlying(i32{0}));
    static_assert(!can_from_underlying(true));
    static_assert(!can_from_underlying(1.0));
    static_assert(can_try_enum(i32{0}));
    static_assert(!can_try_enum(true));
    static_assert(!can_try_enum(1.0));
    TEST_CHECK(from_underlying<TestEnum>(usize{7}) == TestEnum::kSeven);
    TEST_CHECK(try_enum(i32{-2}, SignedEnum::kNeg, SignedEnum::kPos) == SignedEnum::kNeg);
    TEST_CHECK(!try_enum(i32{999}, SignedEnum::kNeg, SignedEnum::kPos).has_value());
#if defined(__SIZEOF_INT128__)
    static_assert(as<u64>(as<__uint128_t>(u64{10}) * as<__uint128_t>(u64{20})) == u64{200});
#endif
    TEST_CHECK(as<f64>(usize{10}) / as<f64>(usize{4}) == 2.5);

    // constexpr & runtime narrow<To>
    static_assert(narrow<usize>(i64{123}) == usize{123});
    static_assert(narrow<i8>(i32{-128}) == i8{-128});
    static_assert(narrow<i8>(i32{127}) == i8{127});
    static_assert(narrow<u8>(u32{255}) == u8{255});
    static_assert(narrow<i32>(f64{-100.0}) == -100);
    TEST_CHECK(narrow<u16>(usize{65535}) == u16{65535});
    TEST_CHECK(narrow<f32>(f64{1.5}) == 1.5f);

    // try_narrow<To> — valid & out-of-range cases
    static_assert(try_narrow<u8>(i32{255}).has_value());
    static_assert(!try_narrow<u8>(i32{256}).has_value());
    static_assert(!try_narrow<u8>(i32{-1}).has_value());
    static_assert(!try_narrow<usize>(i64{-1}).has_value());
    static_assert(try_narrow<i8>(u32{127}).has_value());
    static_assert(!try_narrow<i8>(u32{128}).has_value());
    TEST_CHECK(!try_narrow<i32>(Limits<f64>::quiet_nan()).has_value());
    TEST_CHECK(!try_narrow<i32>(Limits<f64>::infinity()).has_value());
    TEST_CHECK(!try_narrow<i64>(9223372036854775808.0).has_value()); // 2^63 must be rejected
    TEST_CHECK(try_narrow<i64>(-9223372036854775808.0).has_value());
    TEST_CHECK(!try_narrow<u64>(18446744073709551616.0).has_value()); // 2^64 must be rejected
    TEST_CHECK(!try_narrow<u64>(-1.0).has_value());
    TEST_CHECK(!try_narrow<f32>(1e100).has_value());
    TEST_CHECK(try_narrow<f32>(Limits<f64>::infinity()).has_value());

    // saturate<To>
    static_assert(saturate<u8>(i32{-50}) == u8{0});
    static_assert(saturate<u8>(i32{300}) == u8{255});
    static_assert(saturate<i8>(i32{-500}) == i8{-128});
    static_assert(saturate<i8>(u32{500}) == i8{127});
    static_assert(saturate<u8>(f64{-10.5}) == u8{0});
    static_assert(saturate<u8>(f64{999.9}) == u8{255});
    static_assert(saturate<u8>(f64{42.9}) == u8{42});
    TEST_CHECK(saturate<i32>(Limits<f64>::quiet_nan()) == 0);
    TEST_CHECK(saturate<i64>(Limits<f64>::infinity()) == Limits<i64>::kMax);
    TEST_CHECK(saturate<i64>(-Limits<f64>::infinity()) == Limits<i64>::kMin);
    TEST_CHECK(saturate<u64>(Limits<f64>::infinity()) == Limits<u64>::kMax);
    TEST_CHECK(saturate<u64>(-5.0) == u64{0});
    TEST_CHECK(saturate<f32>(1e100) == Limits<f32>::kMax);
    TEST_CHECK(saturate<f32>(-1e100) == Limits<f32>::kLowest);
    TEST_CHECK(is_nan(saturate<f32>(Limits<f64>::quiet_nan())));
}

void test_tier1_platform_primitives() {
    // 1. Atomic file writes
    TEST_CHECK(fs_write_text_atomic(StringRef{}, "x").code == ErrorCode::InvalidArgument);
    auto tdir = fs_create_temp_dir("keel_tier1_");
    TEST_CHECK(tdir.is_ok());
    if (tdir.is_ok()) {
        const String cfg_path = path_join(tdir->as_ref(), "config.dat");
        TEST_CHECK(fs_write_text_atomic(cfg_path.as_ref(), "version=1\n").is_ok());
        auto read1 = fs_read_text(cfg_path.as_ref());
        TEST_CHECK(read1.is_ok() && read1->as_ref() == "version=1\n");

        // Atomic overwrite with different length
        TEST_CHECK(fs_write_text_atomic(cfg_path.as_ref(), "version=2;atomic=true\n").is_ok());
        auto read2 = fs_read_text(cfg_path.as_ref());
        TEST_CHECK(read2.is_ok() && read2->as_ref() == "version=2;atomic=true\n");

        // Atomic empty write
        const String empty_path = path_join(tdir->as_ref(), "empty.dat");
        TEST_CHECK(fs_write_file_atomic(empty_path.as_ref(), ArrayRef<u8>{}).is_ok());
        auto read_empty = fs_read_file(empty_path.as_ref());
        TEST_CHECK(read_empty.is_ok() && read_empty->empty());

        // Nonexistent parent directory fails cleanly
        const String bad_path = path_join(path_join(tdir->as_ref(), "no_such_dir").as_ref(), "x.bin");
        TEST_CHECK(fs_write_text_atomic(bad_path.as_ref(), "fail").is_err());

        // Verify no leftover temp files in directory
        usize tmp_leftovers = 0;
        TEST_CHECK(fs_walk_dir(tdir->as_ref(), [&](const DirEntry& ent) {
            if (ent.name.contains(".keel_tmp_")) {
                ++tmp_leftovers;
            }
            return true;
        }).is_ok());
        TEST_CHECK(tmp_leftovers == 0);

        // 2. Memory-mapped files (MappedFile)
        TEST_CHECK(MappedFile::open(StringRef{}).error().code == ErrorCode::InvalidArgument);
        TEST_CHECK(MappedFile::open(bad_path.as_ref()).error().code == ErrorCode::NotFound);

        auto ro_map = MappedFile::open(cfg_path.as_ref(), MapMode::ReadOnly);
        TEST_CHECK(ro_map.is_ok() && ro_map->is_open() && static_cast<bool>(*ro_map));
        if (ro_map.is_ok()) {
            TEST_CHECK(ro_map->mode() == MapMode::ReadOnly);
            TEST_CHECK(ro_map->text() == "version=2;atomic=true\n");
            TEST_CHECK(ro_map->mutable_data() == nullptr);
            TEST_CHECK(ro_map->mutable_bytes().empty());
            TEST_CHECK(ro_map->flush().is_ok());

            // Move semantics
            MappedFile moved = keel::move(*ro_map);
            TEST_CHECK(!ro_map->is_open() && moved.is_open());
            TEST_CHECK(moved.text() == "version=2;atomic=true\n");
            moved.close();
            TEST_CHECK(!moved.is_open() && moved.data() == nullptr && moved.size() == 0);
        }

        // ReadWrite mapping + in-place mutation + flush
        {
            auto rw_map = MappedFile::open(cfg_path.as_ref(), MapMode::ReadWrite);
            TEST_CHECK(rw_map.is_ok() && rw_map->is_open() && rw_map->mutable_data() != nullptr);
            if (rw_map.is_ok()) {
                u8* p = rw_map->mutable_data();
                p[0] = as<u8>('V');
                TEST_CHECK(rw_map->flush().is_ok());
            }
        }
        auto read_mut = fs_read_text(cfg_path.as_ref());
        TEST_CHECK(read_mut.is_ok() && read_mut->as_ref() == "Version=2;atomic=true\n");

        // CopyOnWrite mapping: in-memory mutation must NOT alter the file on disk
        {
            auto cow_map = MappedFile::open(cfg_path.as_ref(), MapMode::CopyOnWrite);
            TEST_CHECK(cow_map.is_ok() && cow_map->is_open() && cow_map->mode() == MapMode::CopyOnWrite);
            if (cow_map.is_ok()) {
                u8* p = cow_map->mutable_data();
                TEST_CHECK(p != nullptr && cow_map->mutable_bytes().size() == cow_map->size());
                p[0] = as<u8>('X');
                TEST_CHECK(cow_map->text().starts_with("Xersion=2"));
                TEST_CHECK(cow_map->flush().is_ok()); // no-op for CopyOnWrite
            }
        }
        auto read_after_cow = fs_read_text(cfg_path.as_ref());
        TEST_CHECK(read_after_cow.is_ok() && read_after_cow->as_ref() == "Version=2;atomic=true\n");

        // open_create non-empty + 0-byte mapping
        const String created_path = path_join(tdir->as_ref(), "created.bin");
        {
            auto cmap = MappedFile::open_create(created_path.as_ref(), 16);
            TEST_CHECK(cmap.is_ok() && cmap->is_open() && cmap->size() == 16);
            if (cmap.is_ok()) {
                MutArrayRef<u8> dst = cmap->mutable_bytes();
                for (usize i = 0; i < dst.size(); ++i) {
                    dst[i] = as<u8>(0x30u + i);
                }
                TEST_CHECK(cmap->flush().is_ok());
            }
        }
        auto verify_created = MappedFile::open(created_path.as_ref(), MapMode::ReadOnly);
        TEST_CHECK(verify_created.is_ok() && verify_created->size() == 16 && verify_created->bytes()[15] == 0x3Fu);

        const String zero_path = path_join(tdir->as_ref(), "zero.bin");
        auto zmap = MappedFile::open_create(zero_path.as_ref(), 0);
        TEST_CHECK(zmap.is_ok() && zmap->is_open() && zmap->empty() && zmap->data() == nullptr);
        auto zopen = MappedFile::open(zero_path.as_ref(), MapMode::ReadOnly);
        TEST_CHECK(zopen.is_ok() && zopen->is_open() && zopen->empty() && zopen->data() == nullptr);

        TEST_CHECK(fs_remove_all(tdir->as_ref()).is_ok());
    }

    // 3. OS cryptographic entropy
    TEST_CHECK(os_random_bytes(MutArrayRef<u8>{}).is_ok());
    u8 rand_buf[64]{};
    TEST_CHECK(os_random_bytes(MutArrayRef<u8>(rand_buf, sizeof(rand_buf))).is_ok());
    bool any_nonzero = false;
    bool any_diff = false;
    for (usize i = 0; i < sizeof(rand_buf); ++i) {
        if (rand_buf[i] != 0) any_nonzero = true;
        if (rand_buf[i] != rand_buf[0]) any_diff = true;
    }
    TEST_CHECK(any_nonzero && any_diff);

    auto r64_a = os_random_u64();
    auto r64_b = os_random_u64();
    auto r32 = os_random_u32();
    TEST_CHECK(r64_a.is_ok() && r64_b.is_ok() && r32.is_ok());
    if (r64_a.is_ok() && r64_b.is_ok()) {
        TEST_CHECK(*r64_a != *r64_b);
    }

    // 4. Synchronization primitives & Thread
    const u64 main_tid = thread_id();
    TEST_CHECK(main_tid != 0);
    thread_yield();
    thread_set_name("keel_test_main");

    {
        Mutex mtx;
        TEST_CHECK(mtx.try_lock());
        mtx.unlock();
        {
            LockGuard<Mutex> lg(mtx);
        }
        {
            UniqueLock<Mutex> ul(mtx);
            TEST_CHECK(ul.owns_lock() && ul.mutex() == &mtx);
            ul.unlock();
            TEST_CHECK(!ul.owns_lock());
            ul.lock();
            TEST_CHECK(ul.owns_lock());
            UniqueLock<Mutex> ul2 = keel::move(ul);
            TEST_CHECK(!ul.owns_lock() && ul2.owns_lock());
        }
    }

    TEST_CHECK(Thread::spawn(Function<void()>{}).error().code == ErrorCode::InvalidArgument);

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
    {
        Mutex counter_mtx;
        u64 counter = 0;
        u64 worker_tid = 0;
        Array<Thread> workers;
        for (i32 t = 0; t < 4; ++t) {
            auto th = Thread::spawn(
                [&counter_mtx, &counter, &worker_tid, t]() {
                    if (t == 0) {
                        LockGuard<Mutex> g(counter_mtx);
                        worker_tid = thread_id();
                    }
                    for (i32 i = 0; i < 2000; ++i) {
                        LockGuard<Mutex> g(counter_mtx);
                        ++counter;
                    }
                },
                "keel_worker");
            TEST_CHECK(th.is_ok() && th->joinable());
            if (th.is_ok()) {
                workers.push_back(keel::move(*th));
            }
        }
        for (usize i = 0; i < workers.size(); ++i) {
            workers[i].join();
            TEST_CHECK(!workers[i].joinable());
        }
        TEST_CHECK(counter == 8000ULL);
        TEST_CHECK(worker_tid != 0 && worker_tid != main_tid);
    }

    // CondVar timeout & producer-consumer wakeup (testing UniqueLock<Mutex> overload)
    {
        Mutex cv_mtx;
        CondVar cv;
        bool ready = false;
        {
            UniqueLock<Mutex> lk(cv_mtx);
            TEST_CHECK(!cv.wait_for_ms(lk, 5, [&ready]() { return ready; }));
        }
        auto producer = Thread::spawn([&cv_mtx, &cv, &ready]() {
            sleep_ms(10);
            {
                LockGuard<Mutex> g(cv_mtx);
                ready = true;
            }
            cv.notify_one();
        });
        TEST_CHECK(producer.is_ok());
        {
            UniqueLock<Mutex> lk(cv_mtx);
            TEST_CHECK(cv.wait_for_ms(lk, 2000, [&ready]() { return ready; }));
            TEST_CHECK(ready && lk.owns_lock());
        }
        // Scope-exit auto-join in ~Thread()
    }

    // SharedMutex, LockGuard, UniqueLock, & SharedLock: tags (kDeferLock, kTryToLock, kAdoptLock) + concurrency
    {
#if defined(_WIN32)
        static_assert(sizeof(Mutex) == sizeof(void*));
        static_assert(sizeof(CondVar) == sizeof(void*));
        static_assert(sizeof(SharedMutex) == sizeof(void*));
#endif
        Mutex tag_mu;
        {
            UniqueLock<Mutex> deferred(tag_mu, kDeferLock);
            TEST_CHECK(!deferred.owns_lock() && deferred.mutex() == &tag_mu);
            TEST_CHECK(deferred.try_lock() && deferred.owns_lock());

            UniqueLock<Mutex> failed_try(tag_mu, kTryToLock);
            TEST_CHECK(!failed_try.owns_lock());

            Mutex* raw_mu = deferred.release();
            TEST_CHECK(raw_mu == &tag_mu && !deferred.owns_lock() && deferred.mutex() == nullptr);
            LockGuard<Mutex> adopted(*raw_mu, kAdoptLock);
        }
        {
            UniqueLock<Mutex> ok_try(tag_mu, kTryToLock);
            TEST_CHECK(ok_try.owns_lock());
            Mutex* raw_mu = ok_try.release();
            UniqueLock<Mutex> adopted_u(*raw_mu, kAdoptLock);
            TEST_CHECK(adopted_u.owns_lock());
        }

        SharedMutex rw;
        {
            SharedLock<SharedMutex> r1(rw);
            SharedLock<SharedMutex> r2(rw, kTryToLock);
            TEST_CHECK(r1.owns_lock() && r2.owns_lock());
            // Move transfer + release/adopt of SharedLock
            SharedLock<SharedMutex> r3 = keel::move(r2);
            TEST_CHECK(!r2.owns_lock() && r3.owns_lock());
            SharedMutex* raw_rw = r3.release();
            TEST_CHECK(raw_rw == &rw && !r3.owns_lock());
            SharedLock<SharedMutex> r4(*raw_rw, kAdoptLock);
            TEST_CHECK(r4.owns_lock());

            UniqueLock<SharedMutex> w_fail(rw, kTryToLock);
            TEST_CHECK(!w_fail.owns_lock());
        }
        {
            UniqueLock<SharedMutex> w_hold(rw, kDeferLock);
            TEST_CHECK(!w_hold.owns_lock());
            w_hold.lock();
            TEST_CHECK(w_hold.owns_lock());
            SharedLock<SharedMutex> r_fail(rw, kTryToLock);
            TEST_CHECK(!r_fail.owns_lock());
        }
        u64 shared_val = 42;
        u64 reader_sum = 0;
        Mutex sum_mtx;
        Event writer_done(true, false);
        auto writer = Thread::spawn([&]() {
            LockGuard<SharedMutex> w(rw);
            shared_val = 100;
            writer_done.set();
        });
        TEST_CHECK(writer.is_ok());
        TEST_CHECK(writer_done.wait_for_ms(2000));
        Array<Thread> readers;
        for (i32 i = 0; i < 4; ++i) {
            auto rth = Thread::spawn([&]() {
                SharedLock<SharedMutex> r(rw);
                const u64 v = shared_val;
                LockGuard<Mutex> sg(sum_mtx);
                reader_sum += v;
            });
            TEST_CHECK(rth.is_ok());
            if (rth.is_ok()) readers.push_back(keel::move(*rth));
        }
        for (usize i = 0; i < readers.size(); ++i) readers[i].join();
        TEST_CHECK(reader_sum == 400ULL);
    }

    // Event: manual-reset and auto-reset
    {
        Event manual_ev(true, false);
        TEST_CHECK(!manual_ev.is_set());
        TEST_CHECK(!manual_ev.wait_for_ms(5));
        auto sig_th = Thread::spawn([&manual_ev]() {
            sleep_ms(5);
            manual_ev.set();
        });
        TEST_CHECK(sig_th.is_ok());
        TEST_CHECK(manual_ev.wait_for_ms(2000));
        TEST_CHECK(manual_ev.is_set());
        TEST_CHECK(manual_ev.wait_for_ms(1)); // still set because manual-reset
        manual_ev.reset();
        TEST_CHECK(!manual_ev.is_set());

        Event auto_ev(false, false);
        auto_ev.set();
        TEST_CHECK(auto_ev.wait_for_ms(100));
        TEST_CHECK(!auto_ev.is_set()); // consumed by wait
        TEST_CHECK(!auto_ev.wait_for_ms(5));
    }
#endif

    // 5. System & hardware info
    static_assert(!sys_os_name().empty());
    static_assert(!sys_cpu_arch().empty());
    TEST_CHECK(sys_cpu_count() >= 1u && sys_cpu_count() == hardware_concurrency());
    const usize ps = sys_page_size();
    TEST_CHECK(ps >= 4096u && (ps & (ps - 1u)) == 0u);
    const u64 total_ram = sys_total_ram_bytes();
    const u64 avail_ram = sys_available_ram_bytes();
#if !defined(__EMSCRIPTEN__)
    TEST_CHECK(total_ram > 0ULL);
    TEST_CHECK(avail_ram <= total_ram);
#else
    keel::unused(total_ram, avail_ram);
#endif
    const String os_ver = sys_os_version();
    TEST_CHECK(!os_ver.empty());
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
    // Verify strict POSIX LC_ALL precedence over LANG
    {
        const Optional<String> prev_lc_all = env_get("LC_ALL");
        TEST_CHECK(env_set("LC_ALL", "C").is_ok());
        TEST_CHECK(sys_locale().as_ref() == "C");
        if (prev_lc_all.has_value()) {
            keel::discard(env_set("LC_ALL", prev_lc_all->as_ref()));
        } else {
            keel::discard(env_unset("LC_ALL"));
        }
    }
#endif
    const String loc = sys_locale();
    keel::unused(loc);
}

void test_tier2_platform_primitives() {
    // 1. Atomic<T> + CountingSemaphore + OnceFlag / call_once
    {
        enum class AtomState : u8 { Idle = 0, Running = 1, Done = 2 };
        Atomic<u32> a32{10u};
        TEST_CHECK(a32.load() == 10u);
        TEST_CHECK(a32.fetch_add(5u) == 10u && a32.load() == 15u);
        TEST_CHECK(a32.fetch_sub(3u) == 15u && a32.load() == 12u);
        TEST_CHECK(a32.fetch_or(0x10u) == 12u && a32.load() == 28u);
        TEST_CHECK(a32.fetch_and(0x0Fu) == 28u && a32.load() == 12u);
        TEST_CHECK(a32.fetch_xor(0x05u) == 12u && a32.load() == 9u);
        TEST_CHECK(++a32 == 10u && a32++ == 10u && a32.load() == 11u);
        TEST_CHECK(--a32 == 10u && a32-- == 10u && a32.load() == 9u);

        u32 expected = 5u;
        TEST_CHECK(!a32.compare_exchange_strong(expected, 99u) && expected == 9u);
        TEST_CHECK(a32.compare_exchange_strong(expected, 99u) && a32.load() == 99u);
        TEST_CHECK(a32.exchange(0u) == 99u && a32.load() == 0u);

        Atomic<bool> abool{false};
        TEST_CHECK(!abool.load());
        abool.store(true, MemoryOrder::Release);
        TEST_CHECK(abool.load(MemoryOrder::Acquire));

        Atomic<AtomState> aenum{AtomState::Idle};
        TEST_CHECK(aenum.exchange(AtomState::Running) == AtomState::Idle);
        TEST_CHECK(aenum.load() == AtomState::Running);

        i32 arr[4] = {10, 20, 30, 40};
        static_assert(Atomic<u32>::is_always_lock_free);
        static constinit Atomic<i32*> g_constinit_null_ptr{nullptr};
        TEST_CHECK(g_constinit_null_ptr.load() == nullptr);
        Atomic<i32*> aptr{&arr[0]};
        TEST_CHECK(aptr.fetch_add(2) == &arr[0] && aptr.load() == &arr[2]);
        TEST_CHECK(aptr.fetch_sub(1) == &arr[2] && *aptr.load() == 20);
        atomic_thread_fence(MemoryOrder::SeqCst);

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
        // Multi-threaded lock-free atomic counter
        Atomic<u64> mt_cnt{0ULL};
        Array<Thread> threads;
        for (i32 t = 0; t < 4; ++t) {
            auto th = Thread::spawn([&mt_cnt]() {
                for (i32 i = 0; i < 5000; ++i) {
                    keel::discard(mt_cnt.fetch_add(1ULL, MemoryOrder::Relaxed));
                }
            });
            TEST_CHECK(th.is_ok());
            if (th.is_ok()) threads.push_back(keel::move(*th));
        }
        for (usize i = 0; i < threads.size(); ++i) threads[i].join();
        TEST_CHECK(mt_cnt.load() == 20000ULL);

        // CountingSemaphore (including overflow saturation safety)
        {
            CountingSemaphore sat_sem(Limits<i64>::kMax - 1);
            sat_sem.release(100);
            TEST_CHECK(sat_sem.try_acquire());
        }
        CountingSemaphore sem(0);
        TEST_CHECK(!sem.try_acquire());
        TEST_CHECK(!sem.try_acquire_for_ms(5));
        sem.release(2);
        TEST_CHECK(sem.try_acquire());
        TEST_CHECK(sem.try_acquire());
        TEST_CHECK(!sem.try_acquire());
        auto releaser = Thread::spawn([&sem]() {
            sleep_ms(10);
            sem.release(1);
        });
        TEST_CHECK(releaser.is_ok());
        TEST_CHECK(sem.try_acquire_for_ms(2000));

        // OnceFlag + call_once (4-byte constexpr, trivially destructible, noexcept propagation, contention & retry)
        static_assert(sizeof(OnceFlag) == sizeof(u32) && alignof(OnceFlag) == alignof(u32));
        static_assert(IsTriviallyDestructible<OnceFlag>);
        constexpr OnceFlag kConstexprOnce;
        keel::unused(kConstexprOnce);

        OnceFlag uncontended_once;
        static_assert(noexcept(call_once(uncontended_once, []() noexcept {})));
        u32 fast_val = 0u;
        call_once(uncontended_once, [&fast_val]() noexcept { fast_val += 7u; });
        call_once(uncontended_once, [&fast_val]() noexcept { fast_val += 100u; });
        TEST_CHECK(uncontended_once.is_done() && fast_val == 7u);

        OnceFlag once;
        Atomic<u32> init_calls{0u};
        Array<Thread> once_threads;
        for (i32 t = 0; t < 8; ++t) {
            auto th = Thread::spawn([&once, &init_calls]() {
                call_once(once, [&init_calls]() {
                    sleep_ms(10);
                    keel::discard(init_calls.fetch_add(1u));
                });
            });
            TEST_CHECK(th.is_ok());
            if (th.is_ok()) once_threads.push_back(keel::move(*th));
        }
        for (usize i = 0; i < once_threads.size(); ++i) once_threads[i].join();
        TEST_CHECK(once.is_done() && init_calls.load() == 1u);

#if KEEL_HAS_EXCEPTIONS
        OnceFlag retry_once;
        Atomic<u32> attempts{0u};
        Atomic<u32> committed_val{0u};
        Atomic<u32> caught_count{0u};
        Array<Thread> retry_threads;
        for (i32 t = 0; t < 6; ++t) {
            auto th = Thread::spawn([&]() {
                for (;;) {
                    try {
                        call_once(retry_once, [&]() {
                            const u32 a = attempts.fetch_add(1u) + 1u;
                            sleep_ms(5);
                            if (a == 1u) {
                                throw i32{42};
                            }
                            committed_val.store(99u);
                        });
                        break;
                    } catch (i32) {
                        keel::discard(caught_count.fetch_add(1u));
                    }
                }
                TEST_CHECK(retry_once.is_done() && committed_val.load() == 99u);
            });
            TEST_CHECK(th.is_ok());
            if (th.is_ok()) retry_threads.push_back(keel::move(*th));
        }
        for (usize i = 0; i < retry_threads.size(); ++i) retry_threads[i].join();
        TEST_CHECK(retry_once.is_done() && attempts.load() == 2u && caught_count.load() == 1u &&
                   committed_val.load() == 99u);
#endif
#endif
    }

    // 2. IO/FS additions: pread/pwrite, File::lock, temp_file, disk_space, symlinks, CLI TTY
    {
        keel::discard(is_tty(StdStream::Stdout));
        keel::discard(terminal_size(StdStream::Stdout));
        keel::discard(terminal_enable_ansi());
        TEST_CHECK(stdin_read(MutArrayRef<u8>{}).is_ok());

        auto tf = fs_create_temp_file("keel_tf_");
        TEST_CHECK(tf.is_ok() && tf->file.is_open() && !tf->path.empty());
        if (tf.is_ok()) {
            const u8 a[5] = {'h', 'e', 'l', 'l', 'o'};
            const u8 b[5] = {'w', 'o', 'r', 'l', 'd'};
            auto pw1 = tf->file.pwrite(0, ByteRef(a, 5));
            auto pw2 = tf->file.pwrite(5, ByteRef(b, 5));
            TEST_CHECK(pw1.is_ok() && *pw1 == 5 && pw2.is_ok() && *pw2 == 5);

            u8 rbuf[5]{};
            auto pr = tf->file.pread(5, MutByteRef(rbuf, 5));
            TEST_CHECK(pr.is_ok() && *pr == 5 && StringRef(reinterpret_cast<const char*>(rbuf), 5) == "world");

            // ByteReader: MemoryReader + FileReader (read_at, read_exact, EOF, contiguous_view)
            {
                const u8 mem_src[10] = {'h', 'e', 'l', 'l', 'o', 'w', 'o', 'r', 'l', 'd'};
                MemoryReader mr(mem_src);
                TEST_CHECK(mr.size() == 10ULL && mr.contiguous_view().size() == 10u);
                u8 mbuf[6]{};
                auto mr1 = mr.read_at(3ULL, MutArrayRef<u8>(mbuf, 4));
                TEST_CHECK(mr1.is_ok() && *mr1 == 4u && StringRef(reinterpret_cast<const char*>(mbuf), 4) == "lowo");
                auto mr2 = mr.read_at(8ULL, MutArrayRef<u8>(mbuf, 6));
                TEST_CHECK(mr2.is_ok() && *mr2 == 2u && StringRef(reinterpret_cast<const char*>(mbuf), 2) == "ld");
                TEST_CHECK(mr.read_exact(8ULL, MutArrayRef<u8>(mbuf, 3)).code == ErrorCode::EndOfFile);
                TEST_CHECK(mr.read_exact(2ULL, MutArrayRef<u8>(mbuf, 3)).is_ok());

                auto fr_res = FileReader::open(tf->path.as_ref());
                TEST_CHECK(fr_res.is_ok());
                if (fr_res.is_ok()) {
                    FileReader fr = keel::move(*fr_res);
                    TEST_CHECK(fr.is_open() && fr.size() == 10ULL && fr.contiguous_view().empty());
                    u8 fbuf[6]{};
                    auto fr1 = fr.read_at(0ULL, MutArrayRef<u8>(fbuf, 5));
                    TEST_CHECK(fr1.is_ok() && *fr1 == 5u && StringRef(reinterpret_cast<const char*>(fbuf), 5) == "hello");
                    auto fr2 = fr.read_at(7ULL, MutArrayRef<u8>(fbuf, 6));
                    TEST_CHECK(fr2.is_ok() && *fr2 == 3u && StringRef(reinterpret_cast<const char*>(fbuf), 3) == "rld");
                    auto fr_eof = fr.read_at(100ULL, MutArrayRef<u8>(fbuf, 4));
                    TEST_CHECK(fr_eof.is_ok() && *fr_eof == 0u);
                    TEST_CHECK(fr.read_exact(8ULL, MutArrayRef<u8>(fbuf, 3)).code == ErrorCode::EndOfFile);
                    TEST_CHECK(fr.read_exact(5ULL, MutArrayRef<u8>(fbuf, 5)).is_ok());
                }
            }

#if !defined(__EMSCRIPTEN__)
            // Advisory file locks across two open handles to the same file
            auto f2 = File::open(tf->path.as_ref(), FileMode::ReadWrite);
            TEST_CHECK(f2.is_ok());
            if (f2.is_ok()) {
                TEST_CHECK(tf->file.try_lock(FileLockMode::Exclusive).is_ok());
                const Error conflict = f2->try_lock(FileLockMode::Exclusive);
                TEST_CHECK(conflict.code == ErrorCode::WouldBlock);
                TEST_CHECK(tf->file.unlock().is_ok());

                // Shared locks can coexist
                TEST_CHECK(tf->file.try_lock(FileLockMode::Shared).is_ok());
                TEST_CHECK(f2->try_lock(FileLockMode::Shared).is_ok());
                TEST_CHECK(f2->unlock().is_ok());
                TEST_CHECK(tf->file.unlock().is_ok());
            }
#endif
            const String tf_path = tf->path.clone();
            TEST_CHECK(tf->file.close().is_ok());
            TEST_CHECK(fs_remove(tf_path.as_ref()).is_ok());
        }

        auto tdir = fs_create_temp_dir("keel_tier2_");
        TEST_CHECK(tdir.is_ok());
        if (tdir.is_ok()) {
#if !defined(__EMSCRIPTEN__)
            auto ds = fs_disk_space(tdir->as_ref());
            TEST_CHECK(ds.is_ok() && ds->total_bytes > 0ULL && ds->available_bytes <= ds->total_bytes);

            // Symlinks
            const String target = path_join(tdir->as_ref(), "target.txt");
            const String link = path_join(tdir->as_ref(), "link.txt");
            TEST_CHECK(fs_write_text(target.as_ref(), "symdata").is_ok());
            const Error sym_err = fs_create_symlink(target.as_ref(), link.as_ref());
            if (sym_err.is_ok()) {
                TEST_CHECK(fs_is_symlink(link.as_ref()));
                TEST_CHECK(!fs_is_symlink(target.as_ref()));
                auto read_link = fs_read_symlink(link.as_ref());
                TEST_CHECK(read_link.is_ok() && read_link->as_ref() == target.as_ref());
            }
#endif
            // 3. FileWatcher (Linux inotify / Win32 ReadDirectoryChangesW / macOS kqueue)
#if !defined(__EMSCRIPTEN__)
            auto watcher = FileWatcher::create();
            TEST_CHECK(watcher.is_ok() && watcher->is_open());
            if (watcher.is_ok()) {
                TEST_CHECK(watcher->watch_dir(tdir->as_ref(), true).is_ok());
                const String watched_file = path_join(tdir->as_ref(), "hot.txt");
                TEST_CHECK(fs_write_text(watched_file.as_ref(), "v1").is_ok());

                bool saw_event = false;
                for (i32 tries = 0; tries < 10 && !saw_event; ++tries) {
                    TEST_CHECK(watcher->poll(100, [&](const WatchEvent& ev) {
                        if (ev.path.ends_with("hot.txt")) {
                            saw_event = true;
                            return false;
                        }
                        return true;
                    }).is_ok());
                }
                TEST_CHECK(saw_event);

                // Lossless early-stop test: create 2 files, return false after first event, verify second is delivered
                const String f_a = path_join(tdir->as_ref(), "batch_a.txt");
                const String f_b = path_join(tdir->as_ref(), "batch_b.txt");
                TEST_CHECK(fs_write_text(f_a.as_ref(), "a").is_ok());
                TEST_CHECK(fs_write_text(f_b.as_ref(), "b").is_ok());
                bool saw_a = false;
                bool saw_b = false;
                for (i32 tries = 0; tries < 10 && !(saw_a && saw_b); ++tries) {
                    TEST_CHECK(watcher->poll(100, [&](const WatchEvent& ev) {
                        if (ev.path.ends_with("batch_a.txt")) {
                            saw_a = true;
                            return false; // stop early mid-batch
                        }
                        if (ev.path.ends_with("batch_b.txt")) {
                            saw_b = true;
                            return false;
                        }
                        return true;
                    }).is_ok());
                }
                TEST_CHECK(saw_a && saw_b);

                TEST_CHECK(watcher->unwatch_dir(tdir->as_ref()).is_ok());
                watcher->close();
                TEST_CHECK(!watcher->is_open());
            }
#endif
            TEST_CHECK(fs_remove_all(tdir->as_ref()).is_ok());
        }
    }

    // 4. Processes & CLI: stdin_data, timeout_ms, ChildProcess, process_args, interrupt handler
    {
        process_install_interrupt_handler();
        process_reset_interrupt();
        TEST_CHECK(!process_interrupt_requested());

#if !defined(__EMSCRIPTEN__)
        auto args = process_args();
        TEST_CHECK(args.is_ok() && !args->empty() && !(*args)[0].empty());

#if !defined(_WIN32)
        // Pipe stdin_data into `cat`
        {
            ProcessOptions opts{};
            opts.stdin_data = "hello-via-stdin\n";
            const StringRef argv[1] = {"cat"};
            auto res = process_run(ArrayRef<StringRef>(argv, 1), opts);
            TEST_CHECK(res.is_ok() && res->ok() && res->stdout_text.as_ref() == "hello-via-stdin\n");
        }
        // Timeout kills long-running child promptly
        {
            ProcessOptions opts{};
            opts.timeout_ms = 80;
            const StringRef argv[2] = {"sleep", "5"};
            auto res = process_run(ArrayRef<StringRef>(argv, 2), opts);
            TEST_CHECK(res.is_err() && res.error().code == ErrorCode::TimedOut);
        }
        // ChildProcess async spawn / try_wait / wait_for_ms / kill / wait
        {
            const StringRef argv_fast[1] = {"true"};
            auto cp_fast = ChildProcess::spawn(ArrayRef<StringRef>(argv_fast, 1));
            TEST_CHECK(cp_fast.is_ok() && cp_fast->valid() && cp_fast->pid() > 0);
            if (cp_fast.is_ok()) {
                auto ec = cp_fast->wait();
                TEST_CHECK(ec.is_ok() && *ec == 0);
            }

            const StringRef argv_slow[2] = {"sleep", "5"};
            auto cp_slow = ChildProcess::spawn(ArrayRef<StringRef>(argv_slow, 2));
            TEST_CHECK(cp_slow.is_ok() && cp_slow->valid());
            if (cp_slow.is_ok()) {
                auto tw = cp_slow->try_wait();
                TEST_CHECK(tw.is_ok() && !tw->has_value());
                auto wf = cp_slow->wait_for_ms(20);
                TEST_CHECK(wf.is_err() && wf.error().code == ErrorCode::TimedOut);
                TEST_CHECK(cp_slow->kill().is_ok());
                auto ec = cp_slow->wait();
                TEST_CHECK(ec.is_ok() && *ec != 0);
            }
        }
#endif
#endif
    }
}

void test_string_icase_math_and_algo() {
    // StringRef / String / SmallString case-insensitive helpers & is_one_of
    {
        constexpr StringRef m("Bicubic");
        static_assert(m.equals_ignore_ascii_case("bicubic"));
        static_assert(m.is_one_of_ignore_ascii_case({"bicubic", "cubic"}));
        static_assert(!m.is_one_of_ignore_ascii_case({"nearest", "bilinear"}));
        static_assert(m.is_one_of({"Bicubic", "Cubic"}));
        static_assert(!m.is_one_of({"bicubic", "cubic"}));
        static_assert(m.starts_with_ignore_ascii_case("bi"));
        static_assert(m.ends_with_ignore_ascii_case("CUBIC"));
        static_assert(m.contains_ignore_ascii_case("CUB"));
        static_assert(m.find_ignore_ascii_case("CUB") == 2);
        static_assert(m.compare_ignore_ascii_case("bicubic") == 0);
        static_assert(StringRef("alpha").compare_ignore_ascii_case("BETA") < 0);

        constexpr StringRef kOpts[] = {"full", "same", "valid"};
        static_assert(StringRef("SAME").is_one_of_ignore_ascii_case(ArrayRef<StringRef>(kOpts)));
        static_assert(!StringRef("SAME").is_one_of(ArrayRef<StringRef>(kOpts)));

        String s = String::from("BiCuBiC");
        TEST_CHECK(s.equals_ignore_ascii_case("bicubic"));
        TEST_CHECK(s.is_one_of_ignore_ascii_case({"bicubic", "cubic"}));
        TEST_CHECK(s.starts_with_ignore_ascii_case("BI"));
        TEST_CHECK(s.ends_with_ignore_ascii_case("bic"));
        TEST_CHECK(s.contains_ignore_ascii_case("cub"));
        s.to_ascii_lower_in_place();
        TEST_CHECK(s == "bicubic");
        s.to_ascii_upper_in_place();
        TEST_CHECK(s == "BICUBIC");

        SmallString<16> ss("ShortG");
        TEST_CHECK(ss.is_one_of_ignore_ascii_case({"short", "shortg", "longg"}));
        ss.to_ascii_lower_in_place();
        TEST_CHECK(ss == "shortg");
    }

    // Extended math constants
    {
        TEST_CHECK(keel::abs(keel::kSqrtPi * keel::kSqrtPi - keel::kPi) < 1e-15);
        TEST_CHECK(keel::abs(keel::kSqrtPi * keel::kInvSqrtPi - 1.0) < 1e-15);
        TEST_CHECK(keel::abs(keel::kSqrt2Pi * keel::kSqrt2Pi - keel::kTau) < 1e-14);
        TEST_CHECK(keel::abs(keel::kSqrt2Pi * keel::kInvSqrt2Pi - 1.0) < 1e-15);
        TEST_CHECK(keel::abs(keel::kEulerGamma - 0.57721566490153286) < 1e-15);
    }

    // algo.h: for_each, transform, iota, all_of, any_of, none_of, find, find_if, count, count_if
    {
        Array<i32> a;
        a.resize(5);
        keel::iota(a, i32{1});
        TEST_CHECK(a[0] == 1 && a[4] == 5);

        keel::for_each(a, [](i32& x) { x *= 2; });
        TEST_CHECK(a[0] == 2 && a[4] == 10);

        i32 sum = 0;
        const Array<i32>& ca = a;
        keel::for_each(ca, [&](i32 x) { sum += x; });
        TEST_CHECK(sum == 30);

        Array<i32> b;
        b.resize(5);
        keel::transform(ca, [](i32 x) { return x + 1; }, b);
        TEST_CHECK(b[0] == 3 && b[4] == 11);

        TEST_CHECK(keel::all_of(b, [](i32 x) { return (x % 2) == 1; }));
        TEST_CHECK(keel::any_of(b, [](i32 x) { return x == 7; }));
        TEST_CHECK(keel::none_of(b, [](i32 x) { return x < 0; }));
        TEST_CHECK(keel::find(b, 7) == 2);
        TEST_CHECK(keel::find(b, 99) == kInvalidIndex);
        TEST_CHECK(keel::find_if(b, [](i32 x) { return x > 8; }) == 3);
        TEST_CHECK(keel::count(ArrayRef<i32>(b), 7) == 1);
        TEST_CHECK(keel::count_if(ArrayRef<i32>(b), [](i32 x) { return x >= 7; }) == 3);

        String txt = String::from("AbC");
        keel::for_each(txt, [](char& c) { c = to_ascii_lower(c); });
        TEST_CHECK(txt == "abc");
    }

    // bit_cast, low_bits_mask, bulk copy/move/zero/equal, extended math (erf/erfc/tgamma/lgamma/nextafter/nearbyint/rint/fdim)
    {
        static_assert(keel::bit_cast<u32>(1.0f) == 0x3F800000u);
        static_assert(keel::bit_cast<f32>(0x3F800000u) == 1.0f);
        static_assert(keel::low_bits_mask<u64>(0) == 0ULL);
        static_assert(keel::low_bits_mask<u64>(8) == 0xFFULL);
        static_assert(keel::low_bits_mask<u64>(64) == Limits<u64>::kMax);
        static_assert(keel::low_bits_mask<u64>(99) == Limits<u64>::kMax);
        static_assert(keel::low_bits_mask<u32>(32) == Limits<u32>::kMax);
        static_assert(keel::is_nan(keel::kNaN) && keel::is_nan(keel::kNaNF));
        static_assert(keel::is_inf(keel::kInf) && keel::is_inf(keel::kInfF));
        static_assert(!keel::is_nan(i32{42}) && !keel::is_inf(i32{42}) && keel::is_finite(i32{42}));

        Array<f64> src;
        src.resize(4);
        src[0] = 1.5; src[1] = 2.5; src[2] = 3.5; src[3] = 4.5;
        Array<f64> dst;
        dst.resize(4);
        keel::copy(src, dst);
        TEST_CHECK(keel::equal_n(dst.data(), src.data(), 4));
        keel::move_n(dst.data(), 3, dst.data() + 1);
        TEST_CHECK(dst[0] == 1.5 && dst[1] == 1.5 && dst[2] == 2.5 && dst[3] == 3.5);
        keel::zero(dst);
        TEST_CHECK(dst[0] == 0.0 && dst[3] == 0.0);

        // Guard bytes == 0 with nullptr (must not UB)
        keel::copy_n<f64>(nullptr, 0, nullptr);
        keel::move_n<f64>(nullptr, 0, nullptr);
        keel::zero_n<f64>(nullptr, 0);
        TEST_CHECK(keel::equal_n<f64>(nullptr, nullptr, 0));

        TEST_CHECK(keel::abs(keel::erf(0.0)) < 1e-15);
        TEST_CHECK(keel::abs(keel::erfc(0.0) - 1.0) < 1e-15);
        TEST_CHECK(keel::abs(keel::tgamma(5.0) - 24.0) < 1e-12);
        TEST_CHECK(keel::abs(keel::lgamma(5.0) - keel::log(24.0)) < 1e-12);
        TEST_CHECK(keel::nextafter(1.0, 2.0) > 1.0);
        TEST_CHECK(keel::nearbyint(2.4) == 2.0);
        TEST_CHECK(keel::rint(2.6) == 3.0);
        TEST_CHECK(keel::fdim(5.0, 2.0) == 3.0 && keel::fdim(2.0, 5.0) == 0.0);
    }
}

void test_pair_and_tuple() {
    // Pair: aggregate init, CTAD, make_pair, structured binding, comparisons, get
    {
        keel::Pair<i32, f64> p{42, 3.5};
        TEST_CHECK(p.first == 42 && p.second == 3.5);
        auto [a, b] = p;
        TEST_CHECK(a == 42 && b == 3.5);
        TEST_CHECK(keel::get<0>(p) == 42 && keel::get<1>(p) == 3.5);

        auto p2 = keel::make_pair(10, keel::String("hi"));
        TEST_CHECK(p2.first == 10 && p2.second == "hi");
        auto moved_str = keel::get<1>(keel::move(p2));
        TEST_CHECK(moved_str == "hi");

        keel::Pair<i32, i32> lo{1, 2};
        keel::Pair<i32, i32> hi{1, 3};
        TEST_CHECK(lo == lo && lo != hi && lo < hi && lo <= hi && hi > lo && hi >= lo);

        // emplace_back into keel::Array
        keel::Array<keel::Pair<i32, keel::String>> arr;
        arr.emplace_back(7, keel::String("seven"));
        arr.push_back(keel::make_pair(8, keel::String("eight")));
        TEST_CHECK(arr.size() == 2 && arr[0].first == 7 && arr[0].second == "seven");
        TEST_CHECK(arr[1].first == 8 && arr[1].second == "eight");
    }

    // Tuple: aggregate init, structured bindings, make_tuple, get, tie, ignore, comparisons
    {
        auto fn3 = []() -> keel::Tuple<i32, keel::String, f64> {
            return keel::make_tuple(1, keel::String("abc"), 2.5);
        };
        auto [x, s, y] = fn3();
        TEST_CHECK(x == 1 && s == "abc" && y == 2.5);

        auto t3 = fn3();
        TEST_CHECK(keel::TupleSize<decltype(t3)> == 3);
        TEST_CHECK(keel::get<0>(t3) == 1 && keel::get<1>(t3) == "abc" && keel::get<2>(t3) == 2.5);
        keel::String moved = keel::get<1>(keel::move(t3));
        TEST_CHECK(moved == "abc");

        i32 tx = 0;
        keel::String ts;
        f64 ty = 0.0;
        keel::tie(tx, ts, ty) = fn3();
        TEST_CHECK(tx == 1 && ts == "abc" && ty == 2.5);

        f64 ty2 = 0.0;
        keel::tie(keel::ignore, keel::ignore, ty2) = keel::make_tuple(9, keel::String("z"), 9.25);
        TEST_CHECK(ty2 == 9.25);

        // tie from Pair
        i32 pa = 0;
        f64 pb = 0.0;
        keel::tie(pa, pb) = keel::make_pair(5, 6.5);
        TEST_CHECK(pa == 5 && pb == 6.5);

        // lexicographical comparisons via tie
        i32 v1 = 1, v2 = 2, v3 = 3;
        i32 w1 = 1, w2 = 2, w3 = 4;
        TEST_CHECK(keel::tie(v1, v2, v3) < keel::tie(w1, w2, w3));
        TEST_CHECK(keel::tie(w1, w2, w3) > keel::tie(v1, v2, v3));
        TEST_CHECK(keel::tie(v1, v2, v3) == keel::make_tuple(1, 2, 3));

        // 10-element tuple (arity check)
        auto t10 = keel::make_tuple(0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
        auto [e0, e1, e2, e3, e4, e5, e6, e7, e8, e9] = t10;
        TEST_CHECK(e0 == 0 && e5 == 5 && e9 == 9);
        TEST_CHECK(keel::get<9>(t10) == 9);
    }
}

void test_extended_algorithms() {
    // initializer_list min/max
    TEST_CHECK(keel::min({5, 2, 9, -3, 4}) == -3);
    TEST_CHECK(keel::max({5, 2, 9, -3, 4}) == 9);

    // stable_sort: verify stability on 100 elements with duplicate keys + move-only/string payload
    {
        struct Item {
            i32 key;
            i32 orig_idx;
            keel::String tag;
        };
        keel::Array<Item> items;
        for (i32 i = 0; i < 100; ++i) {
            items.push_back(Item{(i * 7) % 10, i, keel::String("x")});
        }
        keel::stable_sort(items.begin(), items.end(),
                          [](const Item& a, const Item& b) { return a.key < b.key; });
        for (usize i = 1; i < items.size(); ++i) {
            TEST_CHECK(items[i - 1].key <= items[i].key);
            if (items[i - 1].key == items[i].key) {
                TEST_CHECK(items[i - 1].orig_idx < items[i].orig_idx);
            }
        }
    }

    // constexpr stable_sort (exercises in-place rotation merge fallback)
    {
        constexpr auto sorted_ok = []() {
            i32 a[24] = {9, 1, 8, 2, 7, 3, 6, 4, 5, 0, 9, 1, 8, 2, 7, 3, 6, 4, 5, 0, 3, 3, 2, 1};
            keel::stable_sort(a, a + 24);
            for (usize i = 1; i < 24; ++i) {
                if (a[i - 1] > a[i]) return false;
            }
            return a[0] == 0 && a[23] == 9;
        }();
        static_assert(sorted_ok);
        TEST_CHECK(sorted_ok);
    }

    // nth_element & partial_sort
    {
        keel::Array<i32> a;
        for (i32 i = 0; i < 64; ++i) a.push_back((i * 37 + 13) % 64);
        keel::nth_element(a.begin(), a.begin() + 25, a.end());
        TEST_CHECK(a[25] == 25);
        for (usize i = 0; i < 25; ++i) TEST_CHECK(a[i] <= 25);
        for (usize i = 26; i < 64; ++i) TEST_CHECK(a[i] >= 25);

        keel::Array<i32> b;
        for (i32 i = 0; i < 64; ++i) b.push_back((i * 37 + 13) % 64);
        keel::partial_sort(b.begin(), b.begin() + 10, b.end());
        for (i32 i = 0; i < 10; ++i) TEST_CHECK(b[as<usize>(i)] == i);
    }

    // heap operations
    {
        keel::Array<i32> h;
        for (i32 v : {4, 1, 9, 3, 7, 2, 8}) {
            h.push_back(v);
            keel::push_heap(h.begin(), h.end());
        }
        TEST_CHECK(h[0] == 9);
        keel::pop_heap(h.begin(), h.end());
        TEST_CHECK(h.back() == 9);
        h.pop_back();
        TEST_CHECK(h[0] == 8);
    }

    // pointer-range copy, fill, fill_n, iota, reverse, unique, remove_if, replace, min/max_element, find, count, equal
    {
        keel::Array<i32> v(6, 0);
        keel::iota(v.begin(), v.end(), 1);
        TEST_CHECK(keel::accumulate(v.begin(), v.end(), 0) == 21);
        keel::reverse(v.begin(), v.end());
        TEST_CHECK(v[0] == 6 && v[5] == 1);
        TEST_CHECK(*keel::min_element(v.begin(), v.end()) == 1);
        TEST_CHECK(*keel::max_element(v.begin(), v.end()) == 6);
        TEST_CHECK(keel::find(v.begin(), v.end(), 4) == v.begin() + 2);
        TEST_CHECK(keel::count(v.begin(), v.end(), 4) == 1);

        keel::Array<i32> dst(6, 0);
        keel::copy(v.begin(), v.end(), dst.begin());
        TEST_CHECK(keel::equal(v.begin(), v.end(), dst.begin()));

        keel::fill_n(dst.begin(), 3, 9);
        TEST_CHECK(dst[0] == 9 && dst[2] == 9 && dst[3] == 3);
        keel::replace(dst.begin(), dst.end(), 9, 7);
        TEST_CHECK(keel::count(dst.begin(), dst.end(), 7) == 3);

        auto* uend = keel::unique(dst.begin(), dst.end());
        TEST_CHECK(uend - dst.begin() == 4 && dst[0] == 7 && dst[1] == 3);

        auto* rend = keel::remove_if(dst.begin(), uend, [](i32 x) { return x % 2 == 0; });
        TEST_CHECK(rend - dst.begin() == 3);
    }

    // next_permutation / prev_permutation
    {
        i32 p[3] = {1, 2, 3};
        i32 perms = 0;
        do { ++perms; } while (keel::next_permutation(p, p + 3));
        TEST_CHECK(perms == 6 && p[0] == 1 && p[2] == 3);

        i32 q[3] = {3, 2, 1};
        i32 rperms = 0;
        do { ++rperms; } while (keel::prev_permutation(q, q + 3));
        TEST_CHECK(rperms == 6 && q[0] == 3 && q[2] == 1);
    }

    // lower_bound / upper_bound pointer-range
    {
        const i32 s[5] = {1, 2, 2, 4, 5};
        TEST_CHECK(keel::lower_bound(s, s + 5, 2) == s + 1);
        TEST_CHECK(keel::upper_bound(s, s + 5, 2) == s + 3);
        TEST_CHECK(keel::binary_search(s, s + 5, 4));
        TEST_CHECK(!keel::binary_search(s, s + 5, 3));
    }

    // gcd / lcm
    {
        TEST_CHECK(keel::gcd(48, 18) == 6);
        TEST_CHECK(keel::gcd(-48, 18) == 6);
        TEST_CHECK(keel::gcd(0, 7) == 7);
        TEST_CHECK(keel::lcm(12, 18) == 36);
        TEST_CHECK(keel::lcm(0, 18) == 0);
        TEST_CHECK(keel::gcd(usize{100}, usize{75}) == 25);
    }

    // MutStringRef buffer formatters (number.h + format.h)
    {
        char cbuf[64];
        TEST_CHECK(keel::format_i64_to(-42, cbuf) == "-42");
        TEST_CHECK(keel::format_i64_to(255, 16, true, cbuf) == "FF");
        TEST_CHECK(keel::format_u64_to(255u, 16, false, cbuf) == "ff");
        TEST_CHECK(keel::format_f64_to(3.5, cbuf) == "3.5");
        TEST_CHECK(keel::format_f32_to(1.25f, cbuf) == "1.25");
        TEST_CHECK(keel::format_f64_fixed_to(3.14159, 2, cbuf) == "3.14");
        TEST_CHECK(keel::format_f64_general_to(1234.5, 5, cbuf) == "1234.5");
        TEST_CHECK(keel::format_f64_scientific_to(100.0, 2, true, cbuf) == "1.00E+02");

        // Works with StaticArray<char, N>, Array<char>, and MutStringRef slices
        keel::StaticArray<char, 32> sbuf{};
        TEST_CHECK(keel::format_i64_to(123456, sbuf) == "123456");
        TEST_CHECK(keel::format_buf(sbuf, "v={}", 7) == "v=7");

        keel::Array<char> abuf(32, '\0');
        TEST_CHECK(keel::format_buf(abuf, "{}={}", "k", 9) == "k=9");

        const keel::FormatArg vargs[] = {keel::FormatArg(42)};
        TEST_CHECK(keel::vformat_buf(keel::MutStringRef(cbuf), "n={}", keel::ArrayRef<keel::FormatArg>(vargs, 1)) ==
                   "n=42");

        // Explicit (char*, usize) overload remains unambiguous
        const usize n = keel::format_buf(cbuf, sizeof(cbuf), "raw={}", 5);
        TEST_CHECK(keel::StringRef(cbuf, n) == "raw=5");
    }
}

void test_os_signal(StringRef self_exe) {
    // Signal names & bitmasks
    TEST_CHECK(os_signal_name(OsSignal::Interrupt) == "SIGINT");
    TEST_CHECK(os_signal_name(OsSignal::Terminate) == "SIGTERM");
    TEST_CHECK(os_signal_name(OsSignal::Pipe) == "SIGPIPE");
    TEST_CHECK(os_crash_signal_name(OsCrashSignal::Segv) == "SIGSEGV");
    TEST_CHECK(os_crash_signal_name(OsCrashSignal::Bus) == "SIGBUS");
    TEST_CHECK(os_crash_signal_name(OsCrashSignal::Abort) == "SIGABRT");

    // SIGPIPE ignore succeeds
    TEST_CHECK(os_signal_ignore(OsSignal::Pipe).is_ok());

    // RAII OsSignalGuard + callback + pending/take/count
    {
        struct CbState {
            Atomic<u32> calls{0};
            Atomic<u32> last_sig{99};
        } st;

        auto cb = [](OsSignal sig, void* ud) noexcept {
            auto* s = static_cast<CbState*>(ud);
            s->last_sig.store(as<u32>(sig), MemoryOrder::Release);
            s->calls.fetch_add(1u, MemoryOrder::AcqRel);
        };

        os_signal_clear(os_signal_bit(OsSignal::User1));
        const u64 before = os_signal_count(OsSignal::User1);
        auto guard = OsSignalGuard::subscribe(OsSignal::User1, cb, &st);
        TEST_CHECK(guard.is_active());

        // Move semantics
        OsSignalGuard moved_guard = keel::move(guard);
        TEST_CHECK(!guard.is_active());
        TEST_CHECK(moved_guard.is_active());

        TEST_CHECK(os_signal_raise(OsSignal::User1).is_ok());
        TEST_CHECK(st.calls.load(MemoryOrder::Acquire) == 1u);
        TEST_CHECK(st.last_sig.load(MemoryOrder::Acquire) == as<u32>(OsSignal::User1));
        TEST_CHECK(os_signal_count(OsSignal::User1) == before + 1u);
        TEST_CHECK(os_signal_pending(os_signal_bit(OsSignal::User1)));

        auto taken = os_signal_take(os_signal_bit(OsSignal::User1));
        TEST_CHECK(taken.has_value() && *taken == OsSignal::User1);
        TEST_CHECK(!os_signal_pending(os_signal_bit(OsSignal::User1)));

        moved_guard.reset();
        TEST_CHECK(!moved_guard.is_active());
    }

    // Blocking wait timeout & wake-up from background thread
    {
        os_signal_clear(os_signal_bit(OsSignal::User2));
        auto guard = OsSignalGuard::subscribe(OsSignal::User2);
        TEST_CHECK(guard.is_active());

        auto timed_out = os_signal_wait_for_ms(os_signal_bit(OsSignal::User2), 15u);
        TEST_CHECK(!timed_out.has_value());

        Thread raiser = Thread::spawn([]() {
            sleep_ms(15u);
            keel::discard(os_signal_raise(OsSignal::User2));
        }).value();

        auto woken = os_signal_wait_for_ms(os_signal_bit(OsSignal::User2), 2000u);
        raiser.join();
        TEST_CHECK(woken.has_value() && *woken == OsSignal::User2);
    }

    // Legacy process_install_interrupt_handler / process_interrupt_requested integration
    {
        process_install_interrupt_handler();
        process_reset_interrupt();
        TEST_CHECK(!process_interrupt_requested());
        TEST_CHECK(os_signal_raise(OsSignal::Interrupt).is_ok());
        TEST_CHECK(process_interrupt_requested());
        process_reset_interrupt();
        TEST_CHECK(!process_interrupt_requested());
    }

    // Crash handler install/uninstall lifecycle
    {
        TEST_CHECK(!os_crash_handler_installed());
        TEST_CHECK(os_crash_install_handler().is_ok());
        TEST_CHECK(os_crash_handler_installed());
        os_crash_uninstall_handler();
        TEST_CHECK(!os_crash_handler_installed());
    }

    // Real crash-signal tests in isolated child processes (SIGABRT & SIGSEGV)
#if !defined(__EMSCRIPTEN__)
    if (!self_exe.empty()) {
        // 1. SIGABRT child test
        {
            const StringRef argv[] = {self_exe, "--crash-test-abort"};
            auto res = process_run(ArrayRef<StringRef>(argv, 2));
            TEST_CHECK(res.is_ok());
            if (res.is_ok()) {
                TEST_CHECK(!res.value().ok());
                TEST_CHECK(res.value().stderr_text.as_ref().contains("CUSTOM_CRASH_CB:SIGABRT"));
                TEST_CHECK(res.value().stderr_text.as_ref().contains("[keel] FATAL SIGNAL: SIGABRT"));
            }
        }
        // 2. SIGSEGV child test
        {
            const StringRef argv[] = {self_exe, "--crash-test-segv"};
            auto res = process_run(ArrayRef<StringRef>(argv, 2));
            TEST_CHECK(res.is_ok());
            if (res.is_ok()) {
                TEST_CHECK(!res.value().ok());
                TEST_CHECK(res.value().stderr_text.as_ref().contains("CUSTOM_CRASH_CB:SIGSEGV"));
                TEST_CHECK(res.value().stderr_text.as_ref().contains("[keel] FATAL SIGNAL: SIGSEGV"));
            }
        }
    }
#else
    keel::unused(self_exe);
#endif
}

void test_v1_1_guikit_improvements() {
    // K-03: KEEL_VERSION_* and KEEL_DEBUG_ASSERT
    static_assert(KEEL_VERSION_MAJOR == 1);
    static_assert(KEEL_VERSION_MINOR == 5);
    static_assert(KEEL_VERSION_PATCH == 3);
    static_assert(KEEL_VERSION_CODE == 10503);
    KEEL_DEBUG_ASSERT(KEEL_VERSION_CODE >= 10503);

    // K-05: constexpr & runtime StringRef cstr_len / char_cmp
    static_assert(StringRef("keel_constexpr").size() == 14);
    static_assert(StringRef("keel_constexpr") == "keel_constexpr");
    static_assert(StringRef("abc").compare("abd") < 0);
    {
        String a;
        String b;
        for (i32 i = 0; i < 200; ++i) {
            a.append("0123456789abcdef");
            b.append("0123456789abcdef");
        }
        TEST_CHECK(StringRef(a.c_str()) == StringRef(b.c_str()));
        b.push_back('x');
        TEST_CHECK(StringRef(a.c_str()) < StringRef(b.c_str()));
    }

    // K-01: MdRef / MutMdRef / StridedMdRef / MutStridedMdRef::try_from + public validators
    {
        static constexpr f32 kConstBuf[6] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
        static_assert(RowMatRef<f32>::try_from(ArrayRef<f32>(kConstBuf, 6), 2, 3).has_value());
        static_assert(!RowMatRef<f32>::try_from(ArrayRef<f32>(kConstBuf, 6), 3, 3).has_value());
        static_assert(!RowMatRef<f32>::try_from(ArrayRef<f32>(kConstBuf, 6), 0, 3).has_value());
        static_assert(!RowMatRef<f32>::try_from(ArrayRef<f32>(kConstBuf, 6), -2, 3).has_value());
        static_assert(!RowMatRef<f32>::try_from(ArrayRef<f32>{}, 2, 3).has_value());
        static_assert(!RowMatRef<f32>::try_from(ArrayRef<f32>(kConstBuf, 6), kInvalidIndex, usize{2}).has_value());

        f32 buf[12] = {0};
        usize total = 0;
        TEST_CHECK(is_valid_md_shape(StaticArray<usize, 2>{{3, 4}}, total) && total == 12);
        TEST_CHECK(!is_valid_md_shape(StaticArray<usize, 2>{{0, 4}}));
        TEST_CHECK(!is_valid_md_shape(StaticArray<usize, 2>{{kInvalidIndex, 2}}));
        TEST_CHECK(is_valid_md_buffer(StaticArray<usize, 2>{{3, 4}}, 12));
        TEST_CHECK(!is_valid_md_buffer(StaticArray<usize, 2>{{3, 4}}, 11));

        auto ok_mut = MutRowMatRef<f32>::try_from(MutArrayRef<f32>(buf, 12), 3, 4);
        TEST_CHECK(ok_mut.has_value() && ok_mut->rows() == 3 && ok_mut->cols() == 4);
        TEST_CHECK(!MutRowMatRef<f32>::try_from(MutArrayRef<f32>(buf, 12), 4, 4).has_value());
        TEST_CHECK(!MutRowMatRef<f32>::try_from(MutArrayRef<f32>(buf, 12), -1, 4).has_value());
        TEST_CHECK(!MutRowMatRef<f32>::try_from(MutArrayRef<f32>{}, 2, 2).has_value());

        const StaticArray<usize, 2> shape{{3, 3}};
        const StaticArray<usize, 2> good_strides{{4, 1}}; // max offset = 2*4 + 2*1 = 10 < 12
        const StaticArray<usize, 2> bad_strides{{5, 1}};  // max offset = 2*5 + 2*1 = 12 >= 12
        const StaticArray<usize, 2> ovf_strides{{kInvalidIndex, 1}};
        TEST_CHECK(is_valid_strided_layout(shape, good_strides, 12));
        TEST_CHECK(!is_valid_strided_layout(shape, bad_strides, 12));
        TEST_CHECK(!is_valid_strided_layout(shape, ovf_strides, 12));

        TEST_CHECK(StridedMatRef<f32>::try_from(ArrayRef<f32>(buf, 12), shape, good_strides).has_value());
        TEST_CHECK(!StridedMatRef<f32>::try_from(ArrayRef<f32>(buf, 12), shape, bad_strides).has_value());
        TEST_CHECK(!StridedMatRef<f32>::try_from(ArrayRef<f32>(buf, 12), shape, ovf_strides).has_value());
        TEST_CHECK(!StridedMatRef<f32>::try_from(ArrayRef<f32>{}, shape, good_strides).has_value());

        TEST_CHECK(MutStridedMatRef<f32>::try_from(MutArrayRef<f32>(buf, 12), shape, good_strides).has_value());
        TEST_CHECK(!MutStridedMatRef<f32>::try_from(MutArrayRef<f32>(buf, 12), shape, bad_strides).has_value());
    }

    // K-02: Zero-scratch / zero-alloc format_buf & SmallString + UTF-8 truncation parity
    {
        ArenaTemp outer = get_scratch();
        const usize used_before = outer.arena().used();

        char sbuf[32];
        const usize n1 = format_buf(sbuf, sizeof(sbuf), "x={} y={:.2f}", 42, 3.5);
        TEST_CHECK(StringRef(sbuf, n1) == "x=42 y=3.50");
        TEST_CHECK(outer.arena().used() == used_before);

        usize alloc_calls = 0;
        Allocator zero_alloc{
            .alloc = [](void* ctx, usize, usize) noexcept -> void* {
                ++(*static_cast<usize*>(ctx));
                return nullptr;
            },
            .realloc = [](void* ctx, void*, usize, usize, usize) noexcept -> void* {
                ++(*static_cast<usize*>(ctx));
                return nullptr;
            },
            .free = [](void*, void*, usize, usize) noexcept {},
            .ctx = &alloc_calls,
        };

        SmallString<64> ss(&zero_alloc);
        format_into(ss, "row={} val={}", 7, "ok");
        TEST_CHECK(ss.as_ref() == "row=7 val=ok");
        TEST_CHECK(alloc_calls == 0);
        TEST_CHECK(outer.arena().used() == used_before);

        // Verify UTF-8 multi-byte boundary truncation matches full-string clamp at every cap
        const char* utf8_sample = "AПривет€🚀Z";
        const String full = format("{}", utf8_sample);
        for (usize cap = 1; cap <= full.size() + 2; ++cap) {
            char trunc_buf[64];
            mem_set(trunc_buf, 0x7Fu, sizeof(trunc_buf));
            const usize w = format_buf(trunc_buf, cap, "{}", utf8_sample);
            TEST_CHECK(w < cap);
            TEST_CHECK(trunc_buf[w] == '\0');
            TEST_CHECK(utf8_validate(StringRef(trunc_buf, w)));
            const usize expected_w = detail::clamp_utf8_truncation(full.data(), full.size(), cap - 1);
            TEST_CHECK(w == expected_w);
            TEST_CHECK(StringRef(trunc_buf, w) == full.as_ref().substr(0, expected_w));
        }
    }

    // K-10: Extended Unicode case folding (Latin Extended-A/B, Greek + final sigma, Cyrillic)
    {
        static_assert(utf8_to_lower(0x0104u) == 0x0105u); // Ą -> ą
        static_assert(utf8_to_upper(0x0105u) == 0x0104u); // ą -> Ą
        static_assert(utf8_to_lower(0x0141u) == 0x0142u); // Ł -> ł (odd upper!)
        static_assert(utf8_to_upper(0x0142u) == 0x0141u); // ł -> Ł
        static_assert(utf8_to_lower(0x017Bu) == 0x017Cu); // Ż -> ż (odd upper!)
        static_assert(utf8_to_upper(0x017Cu) == 0x017Bu); // ż -> Ż
        static_assert(utf8_to_lower(0x0178u) == 0x00FFu); // Ÿ -> ÿ
        static_assert(utf8_to_upper(0x00FFu) == 0x0178u); // ÿ -> Ÿ
        static_assert(utf8_to_lower(0x0218u) == 0x0219u); // Ș -> ș
        static_assert(utf8_to_upper(0x03C2u) == 0x03A3u); // ς -> Σ

        TEST_CHECK(utf8_find_case_insensitive("Zażółć gęślą jaźń", "GĘŚLĄ") != kInvalidIndex);
        TEST_CHECK(utf8_find_case_insensitive("Příliš žluťoučký kůň", "ŽLUŤOUČKÝ") != kInvalidIndex);
        TEST_CHECK(utf8_find_case_insensitive("Árvíztűrő tükörfúrógép", "TÜKÖRFÚRÓGÉP") != kInvalidIndex);
        TEST_CHECK(utf8_find_case_insensitive("Ο σοφός άνθρωπος", "ΣΟΦΟΣ") == kInvalidIndex); // accent differs
        TEST_CHECK(utf8_find_case_insensitive("Ο σοφος άνθρωπος", "ΣΟΦΟΣ") != kInvalidIndex); // final sigma ς == Σ
        TEST_CHECK(utf8_find_case_insensitive("Καλημέρα κόσμε", "ΚΟΣΜΕ") == kInvalidIndex);
        TEST_CHECK(utf8_find_case_insensitive("Καλημέρα κόσμε", "ΚΌΣΜΕ") != kInvalidIndex);
        TEST_CHECK(utf8_find_case_insensitive("İstanbul şehir", "istanbul") != kInvalidIndex);
    }

    // 1.2.0: path_join_buf, path_normalize_buf, and aliasing-safe overwriting path_join_into / path_normalize_into
    {
        PathBuf jb2 = path_join_buf("root\\sub", "\\leaf.txt");
        TEST_CHECK(jb2 == "/leaf.txt");
        PathBuf jb2_rel = path_join_buf("root\\sub", "leaf.txt");
        TEST_CHECK(jb2_rel == "root/sub/leaf.txt");
        PathBuf jb3 = path_join_buf("a", "b\\", "c.bin");
        TEST_CHECK(jb3 == "a/b/c.bin");
        PathBuf jb4 = path_join_buf("a", "b", "c", "d.bin");
        TEST_CHECK(jb4 == "a/b/c/d.bin");

        const StringRef parts[3] = {"alpha", "beta\\", "gamma"};
        TEST_CHECK(path_join_parts_buf(ArrayRef<StringRef>(parts, 3)) == "alpha/beta/gamma");
        TEST_CHECK(path_normalize_buf("a/b/../c/./d//e") == "a/c/d/e");

        // Loop-reuse & self-aliasing safety on path_join_into and path_normalize_into
        PathBuf reused;
        path_join_into("dir", "first.txt", reused);
        TEST_CHECK(reused == "dir/first.txt");
        path_join_into("dir", "second.txt", reused);
        TEST_CHECK(reused == "dir/second.txt"); // overwrites rather than concatenating!
        path_join_into(reused, "nested.txt", reused); // self-aliasing a == out
        TEST_CHECK(reused == "dir/second.txt/nested.txt");
        path_join_into("prefix", reused, reused); // self-aliasing b == out
        TEST_CHECK(reused == "prefix/dir/second.txt/nested.txt");

        String s_alias = String::from("x/y/../z/./w");
        path_normalize_into(s_alias, s_alias);
        TEST_CHECK(s_alias == "x/z/w");
        PathBuf pb_alias = PathBuf::from("m/n/../k");
        path_normalize_into(pb_alias, pb_alias);
        TEST_CHECK(pb_alias == "m/k");
    }

    // v1.3.0: 1D StridedVecRef / MutStridedVecRef operator[] & slice + StringRef stride guard
    {
        static_assert(!IsConvertible<StridedMdRef<char, 1>, StringRef>);
        static_assert(!IsConvertible<MutStridedMdRef<char, 1>, StringRef>);
        f64 m_buf[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        MutMatRef<f64> mm(m_buf, 3, 4); // 3x4 col-major
        auto r0 = mm.row(0).slice(1, 2);
        TEST_CHECK(r0.size() == 2 && r0.stride(0) == 3);
        TEST_CHECK(r0[0] == 4.0 && r0[1] == 7.0);
        r0[1] = 77.0;
        TEST_CHECK(mm(0, 2) == 77.0);
        const MatRef<f64> cm = mm;
        const auto cr0 = cm.row(0).slice(1, 2);
        TEST_CHECK(cr0[0] == 4.0 && cr0[1] == 77.0);
    }

    // v1.4.0: CpuTopology, CpuFeatures, sys_cpu_brand, cpu_pause, TeamBarrier & parallel_team
    {
        static_assert(kCacheLineSize >= 64);
        static_assert(sizeof(TeamBarrier) == kCacheLineSize);
        static_assert(alignof(TeamBarrier) == kCacheLineSize);
        cpu_pause();

        const CpuTopology& topo = sys_cpu_topology();
        TEST_CHECK(topo.logical_cores >= 1);
        TEST_CHECK(topo.physical_cores >= 1 && topo.physical_cores <= topo.logical_cores);
        TEST_CHECK(topo.performance_cores >= 1);
        TEST_CHECK(topo.performance_cores + topo.efficiency_cores == topo.physical_cores);
        TEST_CHECK(topo.available_cores >= 1 && topo.available_cores <= topo.logical_cores);
        TEST_CHECK(sys_available_cpu_count() == topo.available_cores);
        TEST_CHECK(sys_physical_cpu_count() >= 1 && sys_physical_cpu_count() <= topo.physical_cores &&
                   sys_physical_cpu_count() <= topo.available_cores);
        TEST_CHECK(topo.packages >= 1 && topo.numa_nodes >= 1);
        TEST_CHECK(topo.cache_line_bytes >= 16 && topo.cache_line_bytes <= 256);
        TEST_CHECK(topo.l1d_bytes >= 4096 && topo.l2_bytes >= topo.l1d_bytes);

        static_assert(IsTriviallyCopyable<CpuFeatures>);
        static_assert(sizeof(CpuFeatures) <= 96);
        const CpuFeatures& feat = sys_cpu_features();
        TEST_CHECK(feat.max_simd_bytes >= 16);
#if defined(__x86_64__) || defined(_M_X64)
        TEST_CHECK(feat.x86.sse2);
        TEST_CHECK(!feat.arm.neon && !feat.riscv.v && !feat.wasm.simd128);
        if (feat.x86.sse4_2) TEST_CHECK(feat.x86.sse4_1);
        if (feat.x86.sse4_1) TEST_CHECK(feat.x86.ssse3);
        if (feat.x86.ssse3) TEST_CHECK(feat.x86.sse3);
        if (feat.x86.sse3) TEST_CHECK(feat.x86.sse2);
        if (feat.x86.avx) TEST_CHECK(feat.x86.sse4_1 && feat.x86.sse4_2 && feat.max_simd_bytes >= 32);
        if (feat.x86.avx2) TEST_CHECK(feat.x86.avx && feat.max_simd_bytes >= 32);
        if (feat.x86.avx10_version >= 1u) TEST_CHECK(feat.x86.avx2);
        if (feat.x86.avx10_512) TEST_CHECK(feat.x86.avx10_version >= 1u && feat.max_simd_bytes >= 64);
        if (feat.x86.fma || feat.x86.f16c || feat.x86.avx_vnni || feat.x86.sha512) TEST_CHECK(feat.x86.avx);
        if (feat.x86.vaes) TEST_CHECK(feat.x86.avx && feat.x86.aes);
        if (feat.x86.vpclmulqdq) TEST_CHECK(feat.x86.avx && feat.x86.pclmulqdq);
        if (feat.x86.avx512f) TEST_CHECK(feat.x86.avx2 && feat.max_simd_bytes >= 64);
        if (feat.x86.avx512cd || feat.x86.avx512bw || feat.x86.avx512dq || feat.x86.avx512vl ||
            feat.x86.avx512ifma || feat.x86.avx512vbmi || feat.x86.avx512vbmi2 || feat.x86.avx512vnni ||
            feat.x86.avx512bitalg || feat.x86.avx512vpopcntdq || feat.x86.avx512bf16 || feat.x86.avx512fp16) {
            TEST_CHECK(feat.x86.avx512f);
        }
        if (feat.x86.amx_int8 || feat.x86.amx_bf16 || feat.x86.amx_fp16) TEST_CHECK(feat.x86.amx_tile);
#elif defined(__aarch64__) || defined(_M_ARM64)
        TEST_CHECK(feat.arm.neon);
        TEST_CHECK(!feat.x86.sse2 && !feat.riscv.v && !feat.wasm.simd128);
        if (feat.arm.sve2) TEST_CHECK(feat.arm.sve);
        if (feat.arm.sme2) TEST_CHECK(feat.arm.sme);
#elif defined(__riscv)
        TEST_CHECK(!feat.x86.sse2 && !feat.arm.neon && !feat.wasm.simd128);
        if (feat.riscv.zvbb) TEST_CHECK(feat.riscv.v);
#elif defined(__wasm__) || defined(__EMSCRIPTEN__)
        TEST_CHECK(!feat.x86.sse2 && !feat.arm.neon && !feat.riscv.v);
        if (feat.wasm.relaxed_simd) TEST_CHECK(feat.wasm.simd128);
#endif

        CountingUpstream brand_stats{};
        Allocator brand_alloc = brand_stats.make_allocator();
        {
            String brand = sys_cpu_brand(&brand_alloc);
            TEST_CHECK(!brand.empty());
        }
        TEST_CHECK(brand_stats.live_blocks == 0 && brand_stats.live_bytes == 0);

        TEST_CHECK(!in_parallel_region());
        u64 phase_vals[8]{};
        u64 phase_sums[8]{};
        Atomic<u32> nested_errors{0u};
        parallel_team(4u, [&](u32 tid, u32 nt, TeamBarrier& bar) noexcept {
            if (!in_parallel_region() || tid >= nt || nt > 4u) {
                nested_errors.fetch_add(1u, MemoryOrder::Relaxed);
                return;
            }
            u32 sense = 0u;
            phase_vals[tid] = as<u64>(tid + 1u) * 10ULL;
            bar.wait(sense);

            u64 s = 0ULL;
            for (u32 k = 0u; k < nt; ++k) s += phase_vals[k];
            phase_sums[tid] = s;
            bar.wait(sense);

            // Nested parallel_team and parallel_for must run inline on 1 thread without deadlocking
            parallel_team(4u, [&](u32 inner_tid, u32 inner_nt, TeamBarrier&) noexcept {
                if (inner_tid != 0u || inner_nt != 1u || !in_parallel_region()) {
                    nested_errors.fetch_add(1u, MemoryOrder::Relaxed);
                }
            });
            u32 inner_pf = 0u;
            parallel_for(64, 1, [&](usize b, usize e) {
                for (usize i = b; i < e; ++i) ++inner_pf;
            });
            if (inner_pf != 64u) nested_errors.fetch_add(1u, MemoryOrder::Relaxed);
        });
        TEST_CHECK(!in_parallel_region());
        TEST_CHECK(nested_errors.load(MemoryOrder::Relaxed) == 0u);
        TEST_CHECK(phase_vals[0] == 10ULL && phase_sums[0] >= 10ULL);
    }
}

struct PostExitKeelPoolsGuard {
    bool armed = false;
    ~PostExitKeelPoolsGuard() noexcept {
        if (!armed) return;
        u32 sum_pf = 0u;
        parallel_for(128, 1, [&](usize b, usize e) {
            for (usize i = b; i < e; ++i) sum_pf += 1u;
        });
        KEEL_ASSERT(sum_pf == 128u);

        u32 team_ran = 0u;
        parallel_team(4u, [&](u32 tid, u32 nt, TeamBarrier& bar) noexcept {
            u32 sense = 0u;
            if (tid == 0u && nt >= 1u) team_ran = 1u;
            bar.wait(sense);
        });
        KEEL_ASSERT(team_ran == 1u);
    }
};

PostExitKeelPoolsGuard g_post_exit_keel_pools{};

void test_v1_5_search_and_iterators() {
    // 1. Compile-time constexpr checks on StringRef, ArrayRef, StaticArray, ReverseIterator
    static_assert(StringRef("hello world").find('w') == 6);
    static_assert(StringRef("hello world").find("world") == 6);
    static_assert(StringRef("ababa").rfind('a') == 4);
    static_assert(StringRef("ababa").rfind('a', 3) == 2);
    static_assert(StringRef("ababa").rfind("aba") == 2);
    static_assert(StringRef("ababa").rfind("aba", 1) == 0);
    static_assert(StringRef("path/to/file.txt").find_first_of("/.") == 4);
    static_assert(StringRef("path/to/file.txt").find_last_of("/.") == 12);
    static_assert(StringRef("   abc").find_first_not_of(" \t") == 3);
    static_assert(StringRef("abc///").find_last_not_of('/') == 2);
    static_assert(StringRef("--hello--").trim_chars("-") == "hello");
    static_assert(StringRef("dir/sub/file.cpp").rsplit_once('/').first == "dir/sub");
    static_assert(StringRef("dir/sub/file.cpp").rsplit_once('/').second == "file.cpp");
    static_assert(StringRef("file.cpp").rsplit_once('/').found == false);
    static_assert(StringRef("file.cpp").rsplit_once('/').second == "file.cpp");
    static_assert(StringRef("AbCdAbCd").rfind_ignore_ascii_case("abcd", 3) == 0);
    static_assert(sizeof(FixedString<64>) == 68);
    static_assert(IsTriviallyCopyable<FixedString<64>>);

    constexpr auto kConstRevCheck = []() constexpr {
        StaticArray<i32, 4> sa{10, 20, 30, 40};
        i32 acc = 0;
        for (i32 x : reversed(sa)) {
            acc = acc * 10 + (x / 10);
        }
        return acc == 4321 && sa.find(30) == 2 && sa.rfind(20) == 1 &&
               sa.find_slice(ArrayRef<i32>{20, 30}) == 1 &&
               sa.rfind_slice(ArrayRef<i32>{20, 30}) == 1;
    }();
    static_assert(kConstRevCheck);

    // 2. Exhaustive SIMD / SWAR boundary tests across 0..259 bytes (8B / 16B / 32B / 64B crossings)
    {
        Array<u8> buf(260);
        for (usize len = 0; len <= 259; ++len) {
            for (usize k = 0; k < len; ++k) {
                buf[k] = as<u8>(0x21u + ((k * 7u) % 90u));
                if (buf[k] == 0xFEu || buf[k] == 0xFFu) buf[k] = 0x30u;
            }
            ByteRef view(buf.data(), len);
            TEST_CHECK(view.find(u8{0xFEu}) == kInvalidIndex);
            TEST_CHECK(view.rfind(u8{0xFEu}) == kInvalidIndex);

            for (usize pos = 0; pos < len; pos += (len > 40 ? 7 : 1)) {
                const u8 saved = buf[pos];
                buf[pos] = 0xFEu;
                TEST_CHECK(view.find(u8{0xFEu}) == pos);
                TEST_CHECK(view.rfind(u8{0xFEu}) == pos);
                if (pos + 3 <= len) {
                    const u8 s1 = buf[pos + 1];
                    const u8 s2 = buf[pos + 2];
                    buf[pos + 1] = 0x00u;
                    buf[pos + 2] = 0xFFu;
                    const u8 pat[3] = {0xFEu, 0x00u, 0xFFu};
                    TEST_CHECK(view.find_slice(ByteRef(pat, 3)) == pos);
                    TEST_CHECK(view.rfind_slice(ByteRef(pat, 3)) == pos);
                    buf[pos + 1] = s1;
                    buf[pos + 2] = s2;
                }
                buf[pos] = saved;
            }
        }
    }

    // 3. Adversarial periodic strings exercising Two-Way O(N + M) forward & reverse fallback
    {
        String hay;
        hay.resize(4096, 'a');
        hay.push_back('b');
        hay.append("zzzz");

        String needle;
        needle.resize(64, 'a');
        needle.push_back('b');

        TEST_CHECK(hay.find(needle) == 4096 - 64);
        TEST_CHECK(hay.rfind(needle) == 4096 - 64);

        String rev_hay("zzzzb");
        String tail_a;
        tail_a.resize(4096, 'a');
        rev_hay.append(tail_a);

        String rev_needle("b");
        String needle_a;
        needle_a.resize(64, 'a');
        rev_needle.append(needle_a);

        TEST_CHECK(rev_hay.find(rev_needle) == 4);
        TEST_CHECK(rev_hay.rfind(rev_needle) == 4);

        // Multiple occurrences with `from` bound on rfind
        String multi("aba_aba_aba_aba");
        TEST_CHECK(multi.rfind("aba") == 12);
        TEST_CHECK(multi.rfind("aba", 11) == 8);
        TEST_CHECK(multi.rfind("aba", 8) == 8);
        TEST_CHECK(multi.rfind("aba", 7) == 4);
        TEST_CHECK(multi.rfind("aba", 3) == 0);
    }

    // 4. Strict type safety on ArrayRef<T>: no unaligned byte match, proper -0.0f/NaN, padded structs
    {
        const u16 words[3] = {0x1234u, 0x5678u, 0x9ABCu};
        const u16 cross_bytes[1] = {0x3456u};
        const u16 real_slice[2] = {0x5678u, 0x9ABCu};
        ArrayRef<u16> wref(words);
        TEST_CHECK(wref.find_slice(ArrayRef<u16>(cross_bytes)) == kInvalidIndex);
        TEST_CHECK(wref.find_slice(ArrayRef<u16>(real_slice)) == 1);
        TEST_CHECK(wref.rfind_slice(ArrayRef<u16>(real_slice)) == 1);

        const f32 nan_val = __builtin_nanf("");
        const f32 floats[3] = {0.0f, nan_val, 3.5f};
        ArrayRef<f32> fref(floats);
        TEST_CHECK(fref.find(-0.0f) == 0);
        TEST_CHECK(fref.find(nan_val) == kInvalidIndex);

        struct PaddedItem {
            u8 tag;
            u64 payload;
            constexpr bool operator==(const PaddedItem& o) const noexcept {
                return tag == o.tag && payload == o.payload;
            }
        };
        alignas(PaddedItem) u8 raw_a[sizeof(PaddedItem) * 2];
        alignas(PaddedItem) u8 raw_b[sizeof(PaddedItem)];
        mem_set(raw_a, 0xAAu, sizeof(raw_a));
        mem_set(raw_b, 0x55u, sizeof(raw_b));
        auto* pa = reinterpret_cast<PaddedItem*>(raw_a);
        auto* pb = reinterpret_cast<PaddedItem*>(raw_b);
        pa[0].tag = 1u;
        pa[0].payload = 100ULL;
        pa[1].tag = 2u;
        pa[1].payload = 200ULL;
        pb[0].tag = 2u;
        pb[0].payload = 200ULL;

        ArrayRef<PaddedItem> pref(pa, 2);
        TEST_CHECK(pref.find(*pb) == 1);
        TEST_CHECK(pref.find_slice(ArrayRef<PaddedItem>(pb, 1)) == 1);
    }

    // 5. StringReadMixin symmetry, consume_prefix/suffix, lazy split, split_any, lines, UTF-8 iterators
    {
        String s("  /usr/local/bin/keel  ");
        SmallString<16> ss(s);
        FixedString<32> fs(s);
        TEST_CHECK(s.trim() == "/usr/local/bin/keel");
        TEST_CHECK(ss.trim() == "/usr/local/bin/keel");
        TEST_CHECK(fs.trim() == "/usr/local/bin/keel");
        TEST_CHECK(fs.contains_ignore_ascii_case("LOCAL"));
        TEST_CHECK(fs.rsplit_once('/').second.trim() == "keel");

        StringRef url("https://example.org/v1/");
        TEST_CHECK(url.consume_prefix("https://"));
        TEST_CHECK(!url.consume_prefix("http://"));
        TEST_CHECK(url.consume_suffix('/'));
        TEST_CHECK(url == "example.org/v1");

        Array<StringRef> parts;
        for (StringRef p : StringRef("a,,b,").split(',')) parts.push_back(p);
        TEST_CHECK(parts.size() == 4 && parts[0] == "a" && parts[1] == "" && parts[2] == "b" && parts[3] == "");

        parts.clear();
        for (StringRef p : StringRef("").split(',')) parts.push_back(p);
        TEST_CHECK(parts.size() == 1 && parts[0] == "");

        parts.clear();
        for (StringRef p : StringRef("abc").split("")) parts.push_back(p);
        TEST_CHECK(parts.size() == 1 && parts[0] == "abc");

        parts.clear();
        for (StringRef p : StringRef("  one,\ttwo;;three  ").split_any(" \t,;", true)) parts.push_back(p);
        TEST_CHECK(parts.size() == 3 && parts[0] == "one" && parts[1] == "two" && parts[2] == "three");

        parts.clear();
        for (StringRef l : StringRef("first\r\nsecond\nthird\n").lines()) parts.push_back(l);
        TEST_CHECK(parts.size() == 3 && parts[0] == "first" && parts[1] == "second" && parts[2] == "third");
        usize empty_lines = 0;
        for (StringRef l : StringRef("").lines()) {
            keel::unused(l);
            ++empty_lines;
        }
        TEST_CHECK(empty_lines == 0);

        const StringRef u8s = "A\xD0\xAF\xF0\x9F\x9A\x80"; // 'A', 'Я' (U+042F, 2B), '🚀' (U+1F680, 4B)
        Array<u32> cps;
        for (u32 cp : utf8_codepoints(u8s)) cps.push_back(cp);
        TEST_CHECK(cps.size() == 3 && cps[0] == 'A' && cps[1] == 0x042Fu && cps[2] == 0x1F680u);

        Array<Utf8CodepointSpan> spans;
        for (auto sp : utf8_codepoint_spans(u8s)) spans.push_back(sp);
        TEST_CHECK(spans.size() == 3 && spans[0].offset == 0 && spans[0].len == 1 &&
                   spans[1].offset == 1 && spans[1].len == 2 &&
                   spans[2].offset == 3 && spans[2].len == 4);

        const StringRef cyr = "\xD0\x9C\xD0\xB8\xD1\x80_\xD0\xBC\xD0\xB8\xD1\x80"; // "Мир_мир"
        TEST_CHECK(utf8_find_case_insensitive(cyr, "\xD0\x9C\xD0\x98\xD0\xA0", 0) == 0);
        // Starting inside continuation byte 1 safely advances to next codepoint and finds second "мир" at byte 7
        TEST_CHECK(utf8_find_case_insensitive(cyr, "\xD0\x9C\xD0\x98\xD0\xA0", 1) == 7);
    }

    // 6. Contiguous containers + algo.h without `.as_ref()` + erase_if / erase_value
    {
        Array<i32> arr{5, 2, 8, 2, 9, 1, 5};
        TEST_CHECK(arr.find(2) == 1 && arr.rfind(2) == 3 && arr.contains(9) && !arr.contains(42));
        if (i32* p = arr.find_ptr(9)) *p = 10;
        TEST_CHECK(arr[4] == 10);

        keel::sort(arr);
        TEST_CHECK(keel::is_sorted(arr));
        TEST_CHECK(keel::lower_bound(arr, 5) == 3);
        TEST_CHECK(keel::upper_bound(arr, 5) == 5);
        TEST_CHECK(keel::binary_search(arr, 8));
        TEST_CHECK(!keel::binary_search(arr, 7));
        const IndexRange eqr = keel::equal_range(arr, 2);
        TEST_CHECK(eqr.first == 1 && eqr.second == 3 && eqr.size() == 2);
        TEST_CHECK(keel::count(arr, 5) == 2);
        TEST_CHECK(*keel::min_element(arr) == 1 && *keel::max_element(arr) == 10);
        const auto mm = keel::minmax_element(arr);
        TEST_CHECK(*mm.min == 1 && *mm.max == 10);
        TEST_CHECK(keel::min_index(arr) == 0 && keel::max_index(arr) == 6);
        TEST_CHECK(keel::accumulate(arr, 0) == 33);

        const usize split_idx = keel::stable_partition(arr, [](i32 x) { return (x % 2) == 0; });
        TEST_CHECK(split_idx == 4);
        TEST_CHECK((arr == ArrayRef<i32>{2, 2, 8, 10, 1, 5, 5}));

        const usize erased = keel::erase_if(arr, [](i32 x) { return x <= 2; });
        TEST_CHECK(erased == 3 && (arr == ArrayRef<i32>{8, 10, 5, 5}));

        String s_erase("a_b_c_d");
        TEST_CHECK(keel::erase_value(s_erase, '_') == 3 && s_erase == "abcd");
    }

    // 7. Ring random-access iterators across wrap-around + HashMap/HashSet/LruCache + reversed/enumerate
    {
        FixedRing<i32, 8> ring;
        for (i32 i = 0; i < 6; ++i) ring.push_back(i);
        ring.pop_front();
        ring.pop_front();
        ring.pop_front();
        for (i32 i = 6; i < 11; ++i) ring.push_back(i); // wraps physically around 8-slot buffer: [3..10]

        auto it = ring.begin();
        const auto cend_it = ring.cend();
        TEST_CHECK(cend_it - it == 8);
        TEST_CHECK(*(it + 5) == 8 && *(5 + it) == 8 && it[6] == 9);
        auto mid = it + 4;
        TEST_CHECK(mid > it && it < mid && (mid - 2)[0] == 5);
        TEST_CHECK(ring.find(9) == 6 && ring.rfind(4) == 1 && ring.contains(10));

        i32 prev = 11;
        for (i32 x : reversed(ring)) {
            TEST_CHECK(x == prev - 1);
            prev = x;
        }

        // Rvalue container lifetime safety in reversed() and enumerate()
        auto make_temp = []() {
            Array<i32> tmp{100, 200, 300};
            return tmp;
        };
        i32 rsum = 0;
        for (i32 v : reversed(make_temp())) rsum = rsum * 10 + (v / 100);
        TEST_CHECK(rsum == 321);

        usize idx_sum = 0;
        for (auto [idx, val] : enumerate(make_temp(), 10)) {
            idx_sum += idx * as<usize>(val / 100);
        }
        TEST_CHECK(idx_sum == 10u * 1u + 11u * 2u + 12u * 3u);

        // HashMap views, find(key), erase(Iterator), and tombstone reclamation under churn
        HashMap<i32, i32> map;
        for (i32 i = 1; i <= 6; ++i) map.put(i, i * 10);
        auto fit = map.find(4);
        TEST_CHECK(fit != map.end() && fit->key == 4 && fit->value == 40);
        HashMap<i32, i32>::ConstIterator cfit = fit;
        TEST_CHECK(cfit == fit && cfit->value == 40);

        for (i32& v : map.values()) v += 1;
        i32 ksum = 0;
        for (const i32& k : map.keys()) ksum += k;
        TEST_CHECK(ksum == 21 && *map.get(4) == 41);

        for (auto mit = map.begin(); mit != map.end();) {
            if ((mit->key % 2) == 0) {
                mit = map.erase(mit);
            } else {
                ++mit;
            }
        }
        TEST_CHECK(map.size() == 3 && !map.contains(2) && !map.contains(4) && map.contains(5));

        // Tombstone reclamation: 2000 insert+remove cycles of single elements must NOT grow capacity past 8!
        HashMap<i32, i32> churn;
        for (i32 i = 0; i < 2000; ++i) {
            churn.put(i, i);
            TEST_CHECK(churn.remove(i));
        }
        TEST_CHECK(churn.empty() && churn.capacity() == 8);

        HashSet<i32> set;
        for (i32 i = 0; i < 10; ++i) set.insert(i);
        TEST_CHECK(keel::erase_if(set, [](i32 x) { return x >= 4; }) == 6 && set.size() == 4);

        // LruCache MRU->LRU and LRU->MRU iteration + remove + retain
        LruCache<i32, i32, 4> lru;
        lru.put(1, 10);
        lru.put(2, 20);
        lru.put(3, 30);
        keel::discard(lru.get(1)); // MRU order is now: 1, 3, 2
        Array<i32> mru_keys;
        for (auto [k, v] : lru) {
            keel::unused(v);
            mru_keys.push_back(k);
        }
        TEST_CHECK((mru_keys == ArrayRef<i32>{1, 3, 2}));

        Array<i32> lru_keys;
        for (auto [k, v] : reversed(lru)) {
            keel::unused(v);
            lru_keys.push_back(k);
        }
        TEST_CHECK((lru_keys == ArrayRef<i32>{2, 3, 1}));

        TEST_CHECK(lru.remove(3) && lru.size() == 2 && !lru.contains(3));
        lru.put(4, 40);
        lru.put(5, 50); // reuses freed slot without evicting 1 or 2!
        TEST_CHECK(lru.size() == 4 && lru.contains(1) && lru.contains(2) && lru.contains(4) && lru.contains(5));
        TEST_CHECK(keel::erase_if(lru, [](i32 k, i32) { return k < 4; }) == 2 && lru.size() == 2);
    }

    // Nested KEEL_TRY + multiple KEEL_TRY_ASSIGN inside multi-line macro arguments (MSVC preprocessor regression)
    {
        auto step_ok = [](i32 v) -> Result<i32> { return v + 10; };
        auto run_cb = [](FunctionRef<Result<bool>()> cb) -> Result<void> {
            KEEL_TRY_ASSIGN(const bool cont, cb());
            keel::unused(cont);
            return {};
        };
        auto outer = [&]() -> Result<i32> {
            i32 acc = 0;
            KEEL_TRY(run_cb([&]() -> Result<bool> {
                KEEL_TRY_ASSIGN(const i32 a, step_ok(1));
                KEEL_TRY_ASSIGN(const i32 b, step_ok(2));
                acc = a + b;
                return true;
            }));
            KEEL_TRY_ASSIGN(const i32 c, step_ok(3)); KEEL_TRY_ASSIGN(const i32 d, step_ok(4));
            return acc + c + d;
        };
        const Result<i32> r = outer();
        TEST_CHECK(r.is_ok() && r.value() == (11 + 12 + 13 + 14));
    }

    // BCP-47 locale canonicalization, zero-heap OS locale queries, and localized number formatting/parsing
    {
        const auto t1 = normalize_locale_bcp47("ru_RU.UTF-8");
        TEST_CHECK(t1.has_value() && t1->as_ref() == "ru-RU");

        const auto t2 = normalize_locale_bcp47("  RU_ru.utf8@euro  ");
        TEST_CHECK(t2.has_value() && t2->as_ref() == "ru-RU");

        const auto t3 = normalize_locale_bcp47("zh_hans_cn.UTF-8");
        TEST_CHECK(t3.has_value() && t3->as_ref() == "zh-Hans-CN");

        const auto t4 = normalize_locale_bcp47("sr_Latn_RS");
        TEST_CHECK(t4.has_value() && t4->as_ref() == "sr-Latn-RS");

        const auto t5 = normalize_locale_bcp47("es_419");
        TEST_CHECK(t5.has_value() && t5->as_ref() == "es-419");

        const auto t6 = normalize_locale_bcp47("C:de_DE.UTF-8:en_US");
        TEST_CHECK(t6.has_value() && t6->as_ref() == "de-DE");

        const auto t7 = normalize_locale_bcp47("en_US_u_hc_h23");
        TEST_CHECK(t7.has_value() && t7->as_ref() == "en-US-u-hc-h23");

        TEST_CHECK(!normalize_locale_bcp47("").has_value());
        TEST_CHECK(!normalize_locale_bcp47("C").has_value());
        TEST_CHECK(!normalize_locale_bcp47("C.UTF-8").has_value());
        TEST_CHECK(!normalize_locale_bcp47("POSIX").has_value());
        TEST_CHECK(!normalize_locale_bcp47("Invariant").has_value());
        TEST_CHECK(!normalize_locale_bcp47("1").has_value());
        TEST_CHECK(!normalize_locale_bcp47("_RU").has_value());
        TEST_CHECK(!normalize_locale_bcp47("en--US").has_value());

        const auto os_reg = sys_locale_bcp47();
        const auto os_ui = sys_ui_locale_bcp47();
        if (os_reg.has_value()) {
            TEST_CHECK(os_reg->size() >= 2u);
        }
        if (os_ui.has_value()) {
            TEST_CHECK(os_ui->size() >= 2u);
        }

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
        {
            const Optional<String> prev_lc = env_get("LC_ALL");
            const Optional<String> prev_language = env_get("LANGUAGE");
            TEST_CHECK(env_set("LC_ALL", "C").is_ok());
            TEST_CHECK(env_set("LANGUAGE", "de_DE:en_US").is_ok());
            TEST_CHECK(!sys_locale_bcp47().has_value());
            TEST_CHECK(!sys_ui_locale_bcp47().has_value());

            keel::discard(env_unset("LC_ALL"));
            TEST_CHECK(sys_ui_locale_bcp47().has_value() && sys_ui_locale_bcp47()->as_ref() == "de-DE");

            if (prev_lc.has_value()) keel::discard(env_set("LC_ALL", prev_lc->as_ref()));
            else keel::discard(env_unset("LC_ALL"));
            if (prev_language.has_value()) keel::discard(env_set("LANGUAGE", prev_language->as_ref()));
            else keel::discard(env_unset("LANGUAGE"));
        }
#endif

        char buf[64]{};
        TEST_CHECK(format_u64_grouped_to(0ULL, ' ', buf) == "0");
        TEST_CHECK(format_u64_grouped_to(999ULL, ' ', buf) == "999");
        TEST_CHECK(format_u64_grouped_to(1234567ULL, ' ', buf) == "1 234 567");
        TEST_CHECK(format_i64_grouped_to(-1234567LL, '\'', buf) == "-1'234'567");
        TEST_CHECK(format_i64_grouped_to(INT64_MIN, ' ', buf) == "-9 223 372 036 854 775 808");

        TEST_CHECK(format_f64_grouped_to(12845.75, 2, NumberSeparators{',', ' '}, buf) == "12 845,75");
        TEST_CHECK(format_f64_grouped_to(-12845.75, 2, NumberSeparators{',', '.'}, buf) == "-12.845,75");
        TEST_CHECK(format_f64_grouped_to(12845.75, 0, NumberSeparators{'.', ','}, buf) == "12,846");
        TEST_CHECK(format_f64_grouped_to(0.5, 3, NumberSeparators{',', ' '}, buf) == "0,500");
        TEST_CHECK(format_f64_grouped_to(kNaN, 2, NumberSeparators{',', ' '}, buf) == "nan");
        TEST_CHECK(format_f64_grouped_to(-kInf, 2, NumberSeparators{',', ' '}, buf) == "-inf");

        auto pi1 = parse_i64_localized("-9 223 372 036 854 775 808", ' ');
        TEST_CHECK(pi1.is_ok() && *pi1 == INT64_MIN);
        auto pi2 = parse_i64_localized("12\xC2\xA0" "345\xE2\x80\xAF" "678", ' ');
        TEST_CHECK(pi2.is_ok() && *pi2 == 12345678LL);
        TEST_CHECK(!parse_i64_localized(" 123", ' ').is_ok());
        TEST_CHECK(!parse_i64_localized("123 ", ' ').is_ok());
        TEST_CHECK(!parse_i64_localized("- 123", ' ').is_ok());
        TEST_CHECK(!parse_i64_localized("12  345", ' ').is_ok());

        auto pf1 = parse_f64_localized("12 845,75", NumberSeparators{',', ' '});
        TEST_CHECK(pf1.is_ok() && keel::abs(*pf1 - 12845.75) < 1e-12);
        auto pf2 = parse_f64_localized("-12\xE2\x80\xAF" "845,75", NumberSeparators{',', ' '});
        TEST_CHECK(pf2.is_ok() && keel::abs(*pf2 + 12845.75) < 1e-12);
        auto pf3 = parse_f64_localized("1,25e-3", NumberSeparators{',', '.'});
        TEST_CHECK(pf3.is_ok() && keel::abs(*pf3 - 0.00125) < 1e-15);
        TEST_CHECK(!parse_f64_localized("12,34", NumberSeparators{',', ','}).is_ok());
        TEST_CHECK(!parse_f64_localized(",123.4", NumberSeparators{'.', ','}).is_ok());
        TEST_CHECK(!parse_f64_localized("123,.4", NumberSeparators{'.', ','}).is_ok());
        TEST_CHECK(!parse_f64_localized("12,34 5", NumberSeparators{',', ' '}).is_ok());
    }
}

struct CustomCompositeKey {
    u8 tag = 0;
    f32 weight = 0.0f;
    FixedString<16> name{};

    constexpr bool operator==(const CustomCompositeKey&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const CustomCompositeKey& k) noexcept {
        h.add(k.tag, k.weight, k.name);
    }
};

struct CountingAllocState {
    usize alloc_calls = 0;
    usize free_calls = 0;
    usize bytes_live = 0;
    usize last_align = 0;

    static void* alloc_fn(void* ctx, usize size, usize align) noexcept {
        auto* st = static_cast<CountingAllocState*>(ctx);
        ++st->alloc_calls;
        st->bytes_live += size;
        st->last_align = align;
        return default_allocator()->try_alloc_bytes(size, align);
    }

    static void* realloc_fn(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept {
        auto* st = static_cast<CountingAllocState*>(ctx);
        ++st->alloc_calls;
        st->bytes_live = (st->bytes_live - old_size) + new_size;
        st->last_align = align;
        return default_allocator()->try_realloc_bytes(ptr, old_size, new_size, align);
    }

    static void free_fn(void* ctx, void* ptr, usize size, usize align) noexcept {
        auto* st = static_cast<CountingAllocState*>(ctx);
        ++st->free_calls;
        st->bytes_live -= size;
        default_allocator()->free_bytes(ptr, size, align);
    }

    [[nodiscard]] Allocator make_allocator() noexcept {
        return Allocator{&alloc_fn, &realloc_fn, &free_fn, this};
    }
};

struct LeftPadA {
    u64 pad_a = 0x1111222233334444ULL;
    virtual ~LeftPadA() noexcept = default;
    virtual u64 left_a() const noexcept { return pad_a; }
};

struct TopRightBase {
    u64 right_magic = 0xAABBCCDDEEFF0011ULL;
    virtual ~TopRightBase() noexcept = default;
    virtual i32 compute() const noexcept = 0;
};

struct LeftPadB {
    u64 pad_b = 0x5555666677778888ULL;
    virtual ~LeftPadB() noexcept = default;
    virtual u64 left_b() const noexcept { return pad_b; }
};

struct MiddleMultiBase : LeftPadB, TopRightBase {
    i32 mid_bias = 10;
    explicit MiddleMultiBase(i32 bias) noexcept : mid_bias(bias) {}
};

struct FinalMultiDerived final : LeftPadA, MiddleMultiBase {
    inline static i32 live_count = 0;
    inline static i32 move_count = 0;
    i32 value = 0;

    FinalMultiDerived(i32 v, i32 bias) noexcept : MiddleMultiBase(bias), value(v) { ++live_count; }

    FinalMultiDerived(FinalMultiDerived&& other) noexcept
        : LeftPadA(other), MiddleMultiBase(other.mid_bias), value(other.value) {
        other.value = -1;
        ++live_count;
        ++move_count;
    }

    FinalMultiDerived(const FinalMultiDerived&) = delete;
    FinalMultiDerived& operator=(const FinalMultiDerived&) = delete;
    FinalMultiDerived& operator=(FinalMultiDerived&&) = delete;

    ~FinalMultiDerived() noexcept override { --live_count; }

    i32 compute() const noexcept override {
        if (pad_a != 0x1111222233334444ULL || pad_b != 0x5555666677778888ULL ||
            right_magic != 0xAABBCCDDEEFF0011ULL) {
            return -9999;
        }
        return value + mid_bias;
    }
};

struct NonVirtualBase {
    i32 base_tag = 7;
};

struct NonVirtualDerived : NonVirtualBase {
    inline static i32 dtor_calls = 0;
    i64 extra_payload = 0;

    explicit NonVirtualDerived(i32 t, i64 extra) noexcept {
        base_tag = t;
        extra_payload = extra;
    }

    NonVirtualDerived(NonVirtualDerived&& other) noexcept : NonVirtualBase(other), extra_payload(other.extra_payload) {
        other.extra_payload = 0;
    }

    NonVirtualDerived(const NonVirtualDerived&) = delete;
    NonVirtualDerived& operator=(const NonVirtualDerived&) = delete;
    NonVirtualDerived& operator=(NonVirtualDerived&&) = delete;

    ~NonVirtualDerived() noexcept { ++dtor_calls; }
};

struct ImmovableDerived final : PolyBase {
    i32 code = 0;
    const ImmovableDerived* self_addr = nullptr;

    explicit ImmovableDerived(i32 c) noexcept : code(c), self_addr(this) {}
    ImmovableDerived(const ImmovableDerived&) = delete;
    ImmovableDerived(ImmovableDerived&&) = delete;
    ImmovableDerived& operator=(const ImmovableDerived&) = delete;
    ImmovableDerived& operator=(ImmovableDerived&&) = delete;

    i32 kind() const noexcept override { return (self_addr == this) ? code : -1; }
};

struct alignas(64) OverAlignedDerived final : PolyBase {
    i32 marker = 0;
    u8 simd_block[48]{};

    explicit OverAlignedDerived(i32 m) noexcept : marker(m) { simd_block[0] = as<u8>(m & 0xFF); }
    OverAlignedDerived(OverAlignedDerived&& other) noexcept : marker(other.marker) {
        simd_block[0] = other.simd_block[0];
    }
    OverAlignedDerived(const OverAlignedDerived&) = delete;
    OverAlignedDerived& operator=(const OverAlignedDerived&) = delete;
    OverAlignedDerived& operator=(OverAlignedDerived&&) = delete;

    i32 kind() const noexcept override {
        const bool aligned64 = (reinterpret_cast<usize>(this) & 63u) == 0u;
        return aligned64 ? (marker + as<i32>(simd_block[0])) : -1;
    }
};

struct BigHeapDerived final : PolyBase {
    i32 tag = 0;
    u64 blob[12]{};

    explicit BigHeapDerived(i32 t) noexcept : tag(t) {
        for (usize i = 0; i < 12; ++i) {
            blob[i] = as<u64>(t) + i;
        }
    }

    BigHeapDerived(BigHeapDerived&& other) noexcept : tag(other.tag) {
        for (usize i = 0; i < 12; ++i) {
            blob[i] = other.blob[i];
            other.blob[i] = 0;
        }
    }

    BigHeapDerived(const BigHeapDerived&) = delete;
    BigHeapDerived& operator=(const BigHeapDerived&) = delete;
    BigHeapDerived& operator=(BigHeapDerived&&) = delete;

    i32 kind() const noexcept override { return tag + as<i32>(blob[11] - blob[0]); }
};

void test_fixed_and_small_ptr() {
    // 1. Compile-time layout & constexpr empty construction
    constexpr FixedPtr<PolyBase, 48> kEmptyFixed;
    constexpr FixedPtr<PolyBase, 48> kNullFixed = nullptr;
    static_assert(FixedPtr<PolyBase, 48>::inline_capacity() == 48);
    static_assert(SmallPtr<PolyBase, 48>::inline_capacity() == 48);
    static_assert(sizeof(FixedPtr<PolyBase, 48, 16>) == 64);
    TEST_CHECK(!kEmptyFixed && kEmptyFixed == nullptr && nullptr == kNullFixed);

    // 2. Guaranteed in-place RVO (0 moves) + 2-step multiple-inheritance upcast + const upcast
    FinalMultiDerived::live_count = 0;
    FinalMultiDerived::move_count = 0;
    {
        auto p_mid = FixedPtr<MiddleMultiBase, 64>::make<FinalMultiDerived>(32, 10);
        TEST_CHECK(FinalMultiDerived::live_count == 1);
        TEST_CHECK(FinalMultiDerived::move_count == 0);
        TEST_CHECK(p_mid && p_mid->compute() == 42);

        // Verify MiddleMultiBase subobject is at a non-zero offset inside FinalMultiDerived
        {
            FinalMultiDerived probe(1, 2);
            const auto* raw_probe = reinterpret_cast<const u8*>(&probe);
            const auto* mid_probe = reinterpret_cast<const u8*>(static_cast<const MiddleMultiBase*>(&probe));
            const auto* top_probe = reinterpret_cast<const u8*>(static_cast<const TopRightBase*>(&probe));
            TEST_CHECK(mid_probe > raw_probe && top_probe > mid_probe);
        }

        // Step 1 upcast: FixedPtr<MiddleMultiBase, 64> -> FixedPtr<TopRightBase, 64>
        FixedPtr<TopRightBase, 64> p_top = keel::move(p_mid);
        TEST_CHECK(!p_mid && p_mid == nullptr); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(p_top && p_top->compute() == 42);
        TEST_CHECK(FinalMultiDerived::live_count == 1 && FinalMultiDerived::move_count == 1);

        // Same-type move after type erasure of both FinalMultiDerived and MiddleMultiBase
        FixedPtr<TopRightBase, 64> p_top2 = keel::move(p_top);
        TEST_CHECK(!p_top && p_top2 && p_top2->compute() == 42); // NOLINT(bugprone-use-after-move)

        // Step 2 upcast to const base + spill from FixedPtr<..., 64> into smaller SmallPtr<..., 16>
        CountingAllocState spill_stats;
        Allocator spill_alloc = spill_stats.make_allocator();
        SmallPtr<const TopRightBase, 16> s_spilled(keel::move(p_top2), &spill_alloc);
        TEST_CHECK(!p_top2); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(s_spilled && !s_spilled.is_inline());
        TEST_CHECK(spill_stats.alloc_calls == 1 && spill_stats.bytes_live == sizeof(FinalMultiDerived));
        TEST_CHECK(s_spilled->compute() == 42);

        // Move heap-spilled SmallPtr (0 additional moves of FinalMultiDerived, 0 extra allocations)
        const i32 moves_before = FinalMultiDerived::move_count;
        SmallPtr<const TopRightBase, 16> s_spilled2 = keel::move(s_spilled);
        TEST_CHECK(!s_spilled && s_spilled2 && !s_spilled2.is_inline()); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(FinalMultiDerived::move_count == moves_before);
        TEST_CHECK(s_spilled2->compute() == 42);

        s_spilled2.reset();
        TEST_CHECK(s_spilled2 == nullptr && s_spilled2.is_inline());
        TEST_CHECK(spill_stats.free_calls == 1 && spill_stats.bytes_live == 0);
    }
    TEST_CHECK(FinalMultiDerived::live_count == 0);

    // 3. Non-virtual base destructor safety in FixedPtr and SmallPtr (inline & heap)
    NonVirtualDerived::dtor_calls = 0;
    {
        auto fx = FixedPtr<NonVirtualBase, 32>::make<NonVirtualDerived>(19, 999);
        TEST_CHECK(fx && fx->base_tag == 19);
    }
    TEST_CHECK(NonVirtualDerived::dtor_calls == 1);

    {
        auto sm_in = SmallPtr<NonVirtualBase, 32>::make<NonVirtualDerived>(23, 1234);
        TEST_CHECK(sm_in && sm_in.is_inline() && sm_in->base_tag == 23);
        auto sm_heap = SmallPtr<NonVirtualBase, 8>::make<NonVirtualDerived>(29, 5678);
        TEST_CHECK(sm_heap && !sm_heap.is_inline() && sm_heap->base_tag == 29);
    }
    TEST_CHECK(NonVirtualDerived::dtor_calls == 3);

    // 4. Zero-heap guarantee for inline SmallPtr with CountingAllocator
    PolyBase::constructed = 0;
    PolyBase::destroyed = 0;
    {
        CountingAllocState inline_stats;
        Allocator inline_alloc = inline_stats.make_allocator();

        auto s1 = SmallPtr<PolyBase, 48>::make_in<PolyDerived>(&inline_alloc, 77);
        TEST_CHECK(s1 && s1.is_inline() && s1->kind() == 77);
        TEST_CHECK(inline_stats.alloc_calls == 0 && inline_stats.bytes_live == 0);

        SmallPtr<const PolyBase, 48> s2 = keel::move(s1);
        TEST_CHECK(!s1 && s2 && s2.is_inline() && s2->kind() == 77); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(inline_stats.alloc_calls == 0);

        auto fx = make_fixed_ptr<PolyDerived>(88);
        s2 = keel::move(fx);
        TEST_CHECK(!fx && s2 && s2.is_inline() && s2->kind() == 88); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(inline_stats.alloc_calls == 0);
    }
    TEST_CHECK(PolyBase::constructed == 5 && PolyBase::destroyed == 5);

    // 5. Immovable derived type (deleted move ctor) & over-aligned (alignas(64)) derived type
    PolyBase::destroyed = 0;
    {
        CountingAllocState special_stats;
        Allocator special_alloc = special_stats.make_allocator();

        auto imm = SmallPtr<PolyBase, 64>::make_in<ImmovableDerived>(&special_alloc, 314);
        TEST_CHECK(imm && !imm.is_inline() && imm->kind() == 314);
        const PolyBase* orig_addr = imm.get();
        SmallPtr<PolyBase, 64> imm_moved = keel::move(imm);
        TEST_CHECK(!imm && imm_moved.get() == orig_addr && imm_moved->kind() == 314); // NOLINT(bugprone-use-after-move)

        // OverAlignedDerived in FixedPtr<..., 128, 64> (inline 64-byte aligned) vs SmallPtr<..., 128, 16> (heap 64-aligned)
        auto fx_simd = FixedPtr<PolyBase, 128, 64>::make<OverAlignedDerived>(50);
        TEST_CHECK(fx_simd && fx_simd->kind() == 100);

        auto sm_simd = SmallPtr<PolyBase, 128, 16>::make_in<OverAlignedDerived>(&special_alloc, 60);
        TEST_CHECK(sm_simd && !sm_simd.is_inline() && sm_simd->kind() == 120);
        TEST_CHECK(special_stats.last_align == 64);

        auto sm_big = SmallPtr<PolyBase, 48>::make_in<BigHeapDerived>(&special_alloc, 100);
        TEST_CHECK(sm_big && !sm_big.is_inline() && sm_big->kind() == 111);

        imm_moved.reset();
        sm_simd.reset();
        sm_big.reset();
        TEST_CHECK(special_stats.bytes_live == 0 && special_stats.alloc_calls == special_stats.free_calls);
    }
    TEST_CHECK(PolyBase::destroyed == 4);

    // 6. Seamless UniquePtr<Derived> -> SmallPtr<Base> ownership transfer + Hash/keel_hash + swap
    PolyBase::constructed = 0;
    PolyBase::destroyed = 0;
    {
        CountingAllocState uq_stats;
        Allocator uq_alloc = uq_stats.make_allocator();

        UniquePtr<PolyDerived> uq = make_unique_in<PolyDerived>(&uq_alloc, 555);
        TEST_CHECK(uq_stats.alloc_calls == 1);
        const PolyDerived* raw_d = uq.get();

        // Implicit conversion (e.g. passing UniquePtr into an API taking SmallPtr)
        const auto accept_small = [](SmallPtr<PolyBase, 48> ptr) noexcept -> i32 {
            return ptr ? ptr->kind() : -1;
        };
        SmallPtr<PolyBase, 48> adopted = keel::move(uq);
        TEST_CHECK(!uq && adopted && !adopted.is_inline()); // NOLINT(bugprone-use-after-move)
        TEST_CHECK(adopted.get() == raw_d && uq_stats.alloc_calls == 1);

        auto s_inline = SmallPtr<PolyBase, 48>::make<PolyDerived>(222);
        TEST_CHECK(s_inline.is_inline());
        TEST_CHECK(adopted != s_inline);

        keel::swap(adopted, s_inline);
        TEST_CHECK(adopted.is_inline() && adopted->kind() == 222);
        TEST_CHECK(!s_inline.is_inline() && s_inline->kind() == 555);

        // SmallPtr::reset(U* ptr, Allocator* alloc)
        auto* raw_reset_obj = ::new (uq_alloc.alloc_bytes(sizeof(PolyDerived), alignof(PolyDerived))) PolyDerived(666);
        adopted.reset(raw_reset_obj, &uq_alloc);
        TEST_CHECK(!adopted.is_inline() && adopted->kind() == 666);
        adopted.reset();
        TEST_CHECK(adopted == nullptr && adopted.is_inline());

        TEST_CHECK(accept_small(keel::move(s_inline)) == 555);
        TEST_CHECK(uq_stats.free_calls == 2 && uq_stats.bytes_live == 0);
        TEST_CHECK(accept_small(UniquePtr<PolyBase>::make<PolyDerived>(777)) == 777);
        TEST_CHECK(accept_small(make_fixed_ptr<PolyDerived>(888)) == 888);
        TEST_CHECK(accept_small(make_small_ptr<PolyDerived>(999)) == 999);
        TEST_CHECK(accept_small(make_small_ptr_in<PolyDerived>(&uq_alloc, 444)) == 444);
        TEST_CHECK(uq_stats.alloc_calls == 2 && uq_stats.bytes_live == 0);
        auto arc_poly = Arc<PolyBase>::make<PolyDerived>(333);
        TEST_CHECK(arc_poly && arc_poly->kind() == 333 && arc_poly.use_count() == 1);

        // Cross-type UniquePtr<Derived> == UniquePtr<const Base> and Arc<Derived> == Arc<const Base>
        UniquePtr<PolyDerived> uq_d = make_unique<PolyDerived>(123);
        UniquePtr<const PolyBase> uq_b = make_unique<PolyDerived>(456);
        TEST_CHECK(uq_d != uq_b);
        Arc<PolyDerived> arc_d = make_arc<PolyDerived>(321);
        Arc<const PolyBase> arc_b = arc_d;
        TEST_CHECK(arc_d == arc_b);

#if defined(_WIN32) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
        CountingAllocState fw_stats;
        Allocator fw_alloc = fw_stats.make_allocator();
        auto fw_zero = FileWatcher::create(&fw_alloc);
        TEST_CHECK(fw_zero.is_ok() && fw_zero->is_open());
        TEST_CHECK(fw_stats.alloc_calls == 0);
        FileWatcher fw_moved = keel::move(*fw_zero);
        TEST_CHECK(fw_moved.is_open() && fw_stats.alloc_calls == 0);
        fw_moved.close();
        TEST_CHECK(!fw_moved.is_open() && fw_stats.alloc_calls == 0);
#endif

        auto fx_a = FixedPtr<PolyBase, 48>::make<PolyDerived>(11);
        auto fx_b = FixedPtr<PolyBase, 48>::make<PolyDerived>(22);
        keel::swap(fx_a, fx_b);
        TEST_CHECK(fx_a->kind() == 22 && fx_b->kind() == 11);

        // Self-referencing emplace reading const-ref member of old object before old object is destroyed
        struct RefReadDerived final : PolyBase {
            i32 val = 0;
            explicit RefReadDerived(const i32& v_ref) noexcept : val(v_ref + 100) {}
            i32 kind() const noexcept override { return val; }
        };
        auto fx_self = FixedPtr<PolyBase, 48>::make<RefReadDerived>(5);
        TEST_CHECK(fx_self->kind() == 105);
        fx_self.emplace<RefReadDerived>(static_cast<RefReadDerived*>(fx_self.get())->val);
        TEST_CHECK(fx_self->kind() == 205);

        auto sm_self = SmallPtr<PolyBase, 48>::make<RefReadDerived>(9);
        TEST_CHECK(sm_self->kind() == 109);
        sm_self.emplace<RefReadDerived>(static_cast<RefReadDerived*>(sm_self.get())->val);
        TEST_CHECK(sm_self.is_inline() && sm_self->kind() == 209);
    }
    TEST_CHECK(PolyBase::constructed > 0 && PolyBase::constructed == PolyBase::destroyed);

    // 7. Nested / self-referential assignment (`head = keel::move(head->next)`) across SmallPtr, UniquePtr, Arc, FixedPtr
    {
        struct SmallListNode {
            i32 id = 0;
            SmallPtr<SmallListNode, 24> next;
            SmallListNode(i32 v, SmallPtr<SmallListNode, 24> n) noexcept : id(v), next(keel::move(n)) {}
        };
        auto n3 = SmallPtr<SmallListNode, 24>::make<SmallListNode>(30, nullptr);
        auto n2 = SmallPtr<SmallListNode, 24>::make<SmallListNode>(20, keel::move(n3));
        auto head = SmallPtr<SmallListNode, 24>::make<SmallListNode>(10, keel::move(n2));
        head = keel::move(head->next);
        TEST_CHECK(head && head->id == 20 && head->next && head->next->id == 30);
        head = keel::move(head->next);
        TEST_CHECK(head && head->id == 30 && !head->next);

        struct UqListNode {
            i32 id = 0;
            UniquePtr<UqListNode> next;
            UqListNode(i32 v, UniquePtr<UqListNode> n) noexcept : id(v), next(keel::move(n)) {}
        };
        auto u2 = make_unique<UqListNode>(200, nullptr);
        auto u_head = make_unique<UqListNode>(100, keel::move(u2));
        u_head = keel::move(u_head->next);
        TEST_CHECK(u_head && u_head->id == 200 && !u_head->next);

        struct ArcListNode {
            i32 id = 0;
            Arc<ArcListNode> next;
            ArcListNode(i32 v, Arc<ArcListNode> n) noexcept : id(v), next(keel::move(n)) {}
        };
        auto a3 = make_arc<ArcListNode>(3000, nullptr);
        auto a2 = make_arc<ArcListNode>(2000, keel::move(a3));
        auto a_head = make_arc<ArcListNode>(1000, keel::move(a2));
        a_head = a_head->next; // copy-assign child while dropping last ref to parent
        TEST_CHECK(a_head && a_head->id == 2000 && a_head->next && a_head->next->id == 3000);
        a_head = keel::move(a_head->next); // move-assign child while dropping last ref to parent
        TEST_CHECK(a_head && a_head->id == 3000 && !a_head->next);

        struct FixedChildLeaf : PolyBase {
            i32 v = 0;
            explicit FixedChildLeaf(i32 x) noexcept : v(x) {}
            i32 kind() const noexcept override { return v; }
        };
        struct FixedParentHolder : PolyBase {
            FixedPtr<PolyBase, 24> child;
            explicit FixedParentHolder(FixedPtr<PolyBase, 24> c) noexcept : child(keel::move(c)) {}
            i32 kind() const noexcept override { return child ? child->kind() + 1000 : -1; }
        };
        auto fx_leaf = FixedPtr<PolyBase, 24>::make<FixedChildLeaf>(73);
        auto fx_parent = FixedPtr<PolyBase, 64>::make<FixedParentHolder>(keel::move(fx_leaf));
        TEST_CHECK(fx_parent->kind() == 1073);
        fx_parent = keel::move(static_cast<FixedParentHolder*>(fx_parent.get())->child);
        TEST_CHECK(fx_parent && fx_parent->kind() == 73);

        struct SmallParentHolder : PolyBase {
            SmallPtr<PolyBase, 24> child;
            explicit SmallParentHolder(SmallPtr<PolyBase, 24> c) noexcept : child(keel::move(c)) {}
            i32 kind() const noexcept override { return child ? child->kind() + 2000 : -1; }
        };
        auto sm_leaf = SmallPtr<PolyBase, 24>::make<FixedChildLeaf>(91);
        TEST_CHECK(sm_leaf.is_inline());
        auto sm_parent = SmallPtr<PolyBase, 96>::make<SmallParentHolder>(keel::move(sm_leaf));
        TEST_CHECK(sm_parent.is_inline() && sm_parent->kind() == 2091);
        sm_parent = keel::move(static_cast<SmallParentHolder*>(sm_parent.get())->child);
        TEST_CHECK(sm_parent && sm_parent.is_inline() && sm_parent->kind() == 91);
    }

    // 8. Heterogeneous raw-pointer lookup (`const T*` & multiple-inheritance `Derived*`) on UniquePtr & Arc maps/sets
    FinalMultiDerived::live_count = 0;
    {
        HashMap<UniquePtr<TopRightBase>, i32> uq_map;
        UniquePtr<FinalMultiDerived> d1 = make_unique<FinalMultiDerived>(40, 2);
        FinalMultiDerived* raw_derived = d1.get();
        const TopRightBase* raw_base = d1.get();
        TEST_CHECK(reinterpret_cast<const void*>(raw_derived) != reinterpret_cast<const void*>(raw_base));

#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
        const usize std_h_uq = std::hash<UniquePtr<FinalMultiDerived>>{}(d1); // keel-lint: ignore
        TEST_CHECK(std_h_uq == as<usize>(Hash<UniquePtr<FinalMultiDerived>>{}(d1)));
#endif

        uq_map.put(keel::move(d1), 9001);
        TEST_CHECK(uq_map.contains(raw_base) && uq_map.contains(raw_derived));
        const i32* found_v = uq_map.get(raw_derived);
        TEST_CHECK(found_v != nullptr && *found_v == 9001);
        TEST_CHECK(uq_map.remove(raw_derived) && uq_map.empty());

        HashSet<Arc<TopRightBase>> arc_set;
        Arc<FinalMultiDerived> ad = make_arc<FinalMultiDerived>(50, 5);
#if !defined(_HAS_EXCEPTIONS) || _HAS_EXCEPTIONS != 0
        const usize std_h_arc = std::hash<Arc<FinalMultiDerived>>{}(ad); // keel-lint: ignore
        TEST_CHECK(std_h_arc == as<usize>(Hash<Arc<FinalMultiDerived>>{}(ad)));
#endif
        const FinalMultiDerived* raw_ad = ad.get();
        arc_set.insert(ad);
        ad.reset();
        TEST_CHECK(arc_set.contains(raw_ad));
        TEST_CHECK(arc_set.remove(raw_ad) && arc_set.empty());
    }
    TEST_CHECK(FinalMultiDerived::live_count == 0);

    // 9. Diamond virtual inheritance (`VirtDiamond : VirtLeft, VirtRight`, both `: virtual VirtRoot`)
    {
        struct VirtRoot {
            u64 root_cookie = 0xCAFEBABE12345678ULL;
            virtual ~VirtRoot() noexcept = default;
            virtual i32 eval_diamond() const noexcept = 0;
        };
        struct VirtLeft : virtual VirtRoot {
            i32 left_v = 10;
            explicit VirtLeft(i32 l) noexcept : left_v(l) {}
        };
        struct VirtRight : virtual VirtRoot {
            i32 right_v = 20;
            explicit VirtRight(i32 r) noexcept : right_v(r) {}
        };
        struct VirtDiamond final : VirtLeft, VirtRight {
            i32 center_v = 0;
            VirtDiamond(i32 l, i32 r, i32 c) noexcept : VirtLeft(l), VirtRight(r), center_v(c) {}
            VirtDiamond(VirtDiamond&& o) noexcept
                : VirtRoot(o), VirtLeft(o.left_v), VirtRight(o.right_v), center_v(o.center_v) {
                o.center_v = -999;
            }
            VirtDiamond(const VirtDiamond&) = delete;
            VirtDiamond& operator=(const VirtDiamond&) = delete;
            VirtDiamond& operator=(VirtDiamond&&) = delete;

            i32 eval_diamond() const noexcept override {
                return (root_cookie == 0xCAFEBABE12345678ULL) ? (left_v + right_v + center_v) : -1;
            }
        };

        auto p_right = FixedPtr<VirtRight, 96>::make<VirtDiamond>(100, 200, 34);
        TEST_CHECK(p_right && p_right->eval_diamond() == 334);
        FixedPtr<VirtRoot, 96> p_vroot = keel::move(p_right);
        TEST_CHECK(!p_right && p_vroot && p_vroot->eval_diamond() == 334); // NOLINT(bugprone-use-after-move)
        SmallPtr<const VirtRoot, 96> s_vinline = keel::move(p_vroot);
        TEST_CHECK(!p_vroot && s_vinline && s_vinline.is_inline() && s_vinline->eval_diamond() == 334); // NOLINT(bugprone-use-after-move)
        SmallPtr<const VirtRoot, 16> s_vheap = keel::move(s_vinline);
        TEST_CHECK(!s_vinline && s_vheap && !s_vheap.is_inline() && s_vheap->eval_diamond() == 334); // NOLINT(bugprone-use-after-move)
    }
}

// 10. Zero-heap Fast Pimpl on an incomplete forward-declared type (`= default` dtor/move instantiated BEFORE definition)
struct IncompleteFastPimpl;

struct FastPimplFixedWidget {
    FixedPtr<IncompleteFastPimpl, 32> impl;

    explicit FastPimplFixedWidget(i32 seed) noexcept;
    ~FastPimplFixedWidget() noexcept = default;
    FastPimplFixedWidget(FastPimplFixedWidget&&) noexcept = default;
    FastPimplFixedWidget& operator=(FastPimplFixedWidget&&) noexcept = default;

    [[nodiscard]] i32 eval(i32 x) const noexcept;
};

struct FastPimplSmallWidget {
    SmallPtr<IncompleteFastPimpl, 32> impl;

    explicit FastPimplSmallWidget(i32 seed);
    ~FastPimplSmallWidget() noexcept = default;
    FastPimplSmallWidget(FastPimplSmallWidget&&) noexcept = default;
    FastPimplSmallWidget& operator=(FastPimplSmallWidget&&) noexcept = default;

    [[nodiscard]] i32 eval(i32 x) const noexcept;
};

FastPimplFixedWidget bounce_incomplete_fixed_pimpl(FastPimplFixedWidget a, FastPimplFixedWidget& b) noexcept {
    b = keel::move(a);
    return keel::move(b);
}

FastPimplSmallWidget bounce_incomplete_small_pimpl(FastPimplSmallWidget a, FastPimplSmallWidget& b) noexcept {
    b = keel::move(a);
    return keel::move(b);
}

struct IncompleteFastPimpl {
    inline static i32 live = 0;
    i32 factor = 0;
    i64 bias = 1000;

    explicit IncompleteFastPimpl(i32 f) noexcept : factor(f) { ++live; }
    IncompleteFastPimpl(IncompleteFastPimpl&& o) noexcept : factor(o.factor), bias(o.bias) {
        o.factor = 0;
        ++live;
    }
    IncompleteFastPimpl(const IncompleteFastPimpl&) = delete;
    IncompleteFastPimpl& operator=(const IncompleteFastPimpl&) = delete;
    IncompleteFastPimpl& operator=(IncompleteFastPimpl&&) = delete;
    ~IncompleteFastPimpl() noexcept { --live; }
};

FastPimplFixedWidget::FastPimplFixedWidget(i32 seed) noexcept
    : impl(FixedPtr<IncompleteFastPimpl, 32>::make<IncompleteFastPimpl>(seed)) {}

i32 FastPimplFixedWidget::eval(i32 x) const noexcept {
    return impl ? (impl->factor * x + as<i32>(impl->bias)) : -1;
}

FastPimplSmallWidget::FastPimplSmallWidget(i32 seed)
    : impl(SmallPtr<IncompleteFastPimpl, 32>::make<IncompleteFastPimpl>(seed)) {}

i32 FastPimplSmallWidget::eval(i32 x) const noexcept {
    return impl ? (impl->factor * x + as<i32>(impl->bias)) : -1;
}

void test_fast_pimpl_incomplete() {
    IncompleteFastPimpl::live = 0;
    {
        FastPimplFixedWidget w1(7);
        FastPimplFixedWidget w2(3);
        FastPimplFixedWidget w3 = bounce_incomplete_fixed_pimpl(keel::move(w1), w2);
        TEST_CHECK(w3.eval(10) == 1070);

        FastPimplSmallWidget s1(9);
        FastPimplSmallWidget s2(4);
        TEST_CHECK(s1.impl.is_inline());
        FastPimplSmallWidget s3 = bounce_incomplete_small_pimpl(keel::move(s1), s2);
        TEST_CHECK(s3.impl.is_inline() && s3.eval(10) == 1090);
    }
    TEST_CHECK(IncompleteFastPimpl::live == 0);
}

struct LexAdlPoint {
    i32 x = 0;
    i32 y = 0;

    [[nodiscard]] constexpr bool operator==(const LexAdlPoint&) const noexcept = default;

    template <typename W>
    friend void keel_format(const W& out, const LexAdlPoint& p) {
        out.put('(');
        out.write_i64(p.x);
        out.put(',');
        out.write_i64(p.y);
        out.put(')');
    }

    friend constexpr ParseError keel_parse(StringRef s, LexAdlPoint& out) noexcept {
        if (s.size() < 5u || s.front() != '(' || s.back() != ')') {
            return ParseError{ErrorCode::InvalidData, 0u};
        }
        const StringRef inner = s.substr(1u, s.size() - 2u);
        const usize comma = inner.find(',');
        if (comma == kInvalidIndex) return ParseError{ErrorCode::InvalidData, 1u};
        const auto px = parse<i32>(inner.substr(0u, comma));
        if (px.is_err()) return ParseError{px.error().code, 1u + px.error().offset};
        const auto py = parse<i32>(inner.substr(comma + 1u));
        if (py.is_err()) return ParseError{py.error().code, 2u + comma + py.error().offset};
        out = LexAdlPoint{*px, *py};
        return ParseError::ok();
    }
};

struct LexInlineNetLike {
    u32 tag = 0u;

    [[nodiscard]] static Result<LexInlineNetLike, ParseError> parse(StringRef s) noexcept {
        if (!s.starts_with("id:")) return ParseError{ErrorCode::InvalidData, 0u};
        const auto v = keel::parse<u32>(s.substr(3u));
        if (v.is_err()) return ParseError{v.error().code, 3u + v.error().offset};
        return LexInlineNetLike{*v};
    }

    [[nodiscard]] FixedString<32> to_string() const noexcept {
        return format_fixed<32>("id:{}", tag);
    }
};

struct LexErrorParseType {
    i32 val = 0;

    [[nodiscard]] static Result<LexErrorParseType, Error> parse(StringRef s) noexcept {
        const auto r = keel::parse<i32>(s);
        if (r.is_err()) return Error{r.error().code, 0};
        return LexErrorParseType{*r};
    }
};

struct LexCustomText {
    StringRef text{};

    template <typename W>
    friend void keel_format(const W& out, const LexCustomText& v) {
        out.write(v.text);
    }
};

struct LexRepeatedChar {
    char ch = 'x';
    usize count = 0u;

    template <typename W>
    friend void keel_format(const W& out, const LexRepeatedChar& r) {
        for (usize i = 0u; i < r.count; ++i) {
            out.put(r.ch);
        }
    }
};

enum class LexSampleEnum : u16 {
    Alpha = 3u,
    Beta = 0x2Au,
};

struct LexHeapOnlyToString {
    i32 v = 0;
    [[nodiscard]] String to_string() const { return keel::to_string(v); }
};

struct LexConstexprInlineStr {
    StringRef s{};
    [[nodiscard]] constexpr StringRef to_string() const noexcept { return s; }
};

void test_value_text_protocols() {
    // Compile-time invariants & constexpr parsing / formatting
    static_assert(sizeof(void*) < 8u || sizeof(FormatArg) == 24u);
    static_assert(!Formattable<LexHeapOnlyToString>,
                  "Heap-allocating .to_string() must NOT auto-satisfy Formattable");
    static_assert(Parsable<LexAdlPoint> && Formattable<LexAdlPoint>);
    static_assert(Parsable<LexInlineNetLike> && Formattable<LexInlineNetLike>);
    static_assert(Parsable<LexErrorParseType>);
    static_assert(Parsable<ErrorCode> && Formattable<ErrorCode>);
    static_assert(Formattable<Error> && Formattable<ParseError> && Formattable<SourceLoc>);
    static_assert(Parsable<Complex<f64>> && Formattable<Complex<f64>>);
    static_assert(Parsable<Complex<f32>> && Formattable<Complex<f32>>);
    static_assert(Parsable<CivilDateTime> && Formattable<CivilDateTime>);
    static_assert(Parsable<CalendarTime> && Formattable<CalendarTime>);
    static_assert(Formattable<LexSampleEnum>);
    static_assert(Formattable<LexTraitOverride>);

    static_assert(to_fixed_string<16>(true).as_ref() == "true");
    static_assert(to_fixed_string<16>(false).as_ref() == "false");
    static_assert(to_fixed_string<16>('Q').as_ref() == "Q");
    static_assert(to_fixed_string<16>(StringRef("hi")).as_ref() == "hi");
    static_assert(to_fixed_string<16>("lit").as_ref() == "lit");
    static_assert(to_fixed_string<16>(nullptr).as_ref() == "0x0");
    static_assert(to_fixed_string<16>(LexConstexprInlineStr{"ok"}).as_ref() == "ok");
    static_assert(try_to_fixed_string<8>(StringRef("abcdefg")).has_value());
    static_assert(!try_to_fixed_string<8>(StringRef("abcdefgh")).has_value());
    static_assert([]() constexpr {
        FixedString<4> fs("abc");
        return fs.full() && try_append_value(fs, StringRef("")) && !try_append_value(fs, 'x');
    }());

    static_assert(parse<u16>("8080").is_ok() && *parse<u16>("8080") == 8080u);
    static_assert(parse<i8>("-128").is_ok() && *parse<i8>("-128") == -128);
    static_assert(parse<i8>("127").is_ok() && *parse<i8>("127") == 127);
    static_assert(parse<u8>("255").is_ok() && *parse<u8>("255") == 255u);
    static_assert(parse<u8>("5").is_ok() && *parse<u8>("5") == 5u);
    static_assert(parse<u8>("256").is_err() && parse<u8>("256").error().code == ErrorCode::Overflow &&
                  parse<u8>("256").error().offset == 2u);
    static_assert(parse<i8>("-129").is_err() && parse<i8>("-129").error().code == ErrorCode::Overflow &&
                  parse<i8>("-129").error().offset == 3u);
    static_assert(parse<u16>("70000").is_err() && parse<u16>("70000").error().code == ErrorCode::Overflow);
    static_assert(parse<bool>("true").is_ok() && *parse<bool>("true"));
    static_assert(parse<bool>("false").is_ok() && !*parse<bool>("false"));
    static_assert(parse<bool>("1").is_err());
    static_assert(parse_bool("YES").is_ok() && *parse_bool("YES"));
    static_assert(parse_bool("1").is_ok() && *parse_bool("1"));
    static_assert(parse_bool("Off").is_ok() && !*parse_bool("Off"));
    static_assert(parse_bool("0").is_ok() && !*parse_bool("0"));
    static_assert(parse_bool("maybe").is_err());
    static_assert(parse<char>("Z").is_ok() && *parse<char>("Z") == 'Z');
    static_assert(parse<char>("").is_err() && parse<char>("ZZ").is_err());
    static_assert(parse_int<u16>("ff", 16).is_ok() && *parse_int<u16>("ff", 16) == 255u);
    static_assert(parse_int<u8>("100", 16).is_err() && parse_int<u8>("100", 16).error().code == ErrorCode::Overflow);
    static_assert(*parse<LexAdlPoint>("(-12,34)") == (LexAdlPoint{-12, 34}));

    // Runtime strictness across all integer widths
    TEST_CHECK(parse<i8>("-128").is_ok() && *parse<i8>("-128") == -128);
    TEST_CHECK(parse<u8>("7").is_ok() && *parse<u8>("7") == 7u);
    TEST_CHECK(parse<i16>("-32768").is_ok() && *parse<i16>("-32768") == -32768);
    TEST_CHECK(parse<u16>("65535").is_ok() && *parse<u16>("65535") == 65535u);
    TEST_CHECK(parse<i32>("-2147483648").is_ok() && *parse<i32>("-2147483648") == (-2147483647 - 1));
    TEST_CHECK(parse<u32>("4294967295").is_ok() && *parse<u32>("4294967295") == 4294967295u);
    TEST_CHECK(parse<i64>("-9223372036854775808").is_ok());
    TEST_CHECK(parse<u64>("18446744073709551615").is_ok());
    TEST_CHECK(parse<isize>("-42").is_ok() && *parse<isize>("-42") == -42);
    TEST_CHECK(parse<usize>("42").is_ok() && *parse<usize>("42") == 42u);

    const auto bad_trail = parse<i32>("42px");
    TEST_CHECK(bad_trail.is_err() && bad_trail.error().code == ErrorCode::InvalidData &&
               bad_trail.error().offset == 2u);
    const auto bad_ws = parse<i32>(" 42");
    TEST_CHECK(bad_ws.is_err() && bad_ws.error().code == ErrorCode::InvalidData &&
               bad_ws.error().offset == 0u);
    const auto bad_neg_u = parse<u32>("-1");
    TEST_CHECK(bad_neg_u.is_err() && bad_neg_u.error().code == ErrorCode::InvalidData &&
               bad_neg_u.error().offset == 0u);
    TEST_CHECK(parse_or<u32>("bad", 77u) == 77u);
    TEST_CHECK(parse_or<u32>("99", 77u) == 99u);
    u16 port = 0u;
    TEST_CHECK(try_parse<u16>("8080", port) && port == 8080u);
    TEST_CHECK(!try_parse<u16>("99999", port) && port == 8080u);

    // Floating-point round-trip
    const f64 pi_rt = 3.141592653589793;
    const FixedString<32> pi_str = to_fixed_string<32>(pi_rt);
    TEST_CHECK(parse<f64>(pi_str).is_ok() && *parse<f64>(pi_str) == pi_rt);
    const f32 f32_rt = -12.375f;
    TEST_CHECK(parse<f32>(to_fixed_string<32>(f32_rt)).is_ok() &&
               *parse<f32>(to_fixed_string<32>(f32_rt)) == f32_rt);

    // Built-in keel types: ErrorCode, Error, ParseError, SourceLoc, Complex, CivilDateTime
    TEST_CHECK(parse<ErrorCode>("Overflow").is_ok() && *parse<ErrorCode>("Overflow") == ErrorCode::Overflow);
    TEST_CHECK(parse<ErrorCode>("invalid data").is_ok() &&
               *parse<ErrorCode>("invalid data") == ErrorCode::InvalidData);
    TEST_CHECK(parse<ErrorCode>("no_such_code").is_err());
    TEST_CHECK(to_fixed_string<64>(ErrorCode::OutOfRange).as_ref() == "out of range");
    TEST_CHECK(to_fixed_string<64>(Error{ErrorCode::IoError, 5}).as_ref() == "I/O error (os=5)");
    TEST_CHECK(to_fixed_string<64>(ParseError::ok()).as_ref() == "ok");
    TEST_CHECK(to_fixed_string<64>(ParseError{ErrorCode::InvalidData, 7u}).as_ref() ==
               "invalid data (offset=7)");
    const SourceLoc loc = SourceLoc::current();
    const FixedString<128> loc_s = to_fixed_string<128>(loc);
    TEST_CHECK(loc_s.contains("test_keel.cpp:"));

    const auto c1 = parse<Complex<f64>>("1.5+2.5i");
    TEST_CHECK(c1.is_ok() && c1->re == 1.5 && c1->im == 2.5);
    const auto c2 = parse<Complex<f64>>("1.5-2.5i");
    TEST_CHECK(c2.is_ok() && c2->re == 1.5 && c2->im == -2.5);
    const auto c3 = parse<Complex<f64>>("1e-5-3e+2i");
    TEST_CHECK(c3.is_ok() && c3->re == 1e-5 && c3->im == -300.0);
    const auto c4 = parse<Complex<f64>>("-4i");
    TEST_CHECK(c4.is_ok() && c4->re == 0.0 && c4->im == -4.0);
    const auto c5 = parse<Complex<f64>>("i");
    TEST_CHECK(c5.is_ok() && c5->re == 0.0 && c5->im == 1.0);
    const auto c6 = parse<Complex<f64>>("-i");
    TEST_CHECK(c6.is_ok() && c6->re == 0.0 && c6->im == -1.0);
    const auto c7 = parse<Complex<f64>>("7.25");
    TEST_CHECK(c7.is_ok() && c7->re == 7.25 && c7->im == 0.0);
    const auto c_f32 = parse<Complex<f32>>("-2+3i");
    TEST_CHECK(c_f32.is_ok() && c_f32->re == -2.0f && c_f32->im == 3.0f);

    // Complex sign handling for -0.0 and NaN (no double '+-' sign)
    const Complex<f64> c_neg0{0.0, -0.0};
    TEST_CHECK(to_fixed_string<64>(c_neg0).as_ref() == "0-0i");
    const Complex<f64> c_pos{1.5, -2.0};
    TEST_CHECK(to_fixed_string<64>(c_pos).as_ref() == "1.5-2i");
    TEST_CHECK(to_fixed_string<64>(Complex<f64>{1.5, 2.0}).as_ref() == "1.5+2i");
    TEST_CHECK(to_fixed_string<64>(Complex<f64>{0.0, kNaN}).as_ref() == "0+nani");
    TEST_CHECK(parse<Complex<f64>>(to_fixed_string<64>(c_pos)).is_ok() &&
               *parse<Complex<f64>>(to_fixed_string<64>(c_pos)) == c_pos);

    const auto dt = parse<CivilDateTime>("2026-12-19T01:38:14");
    TEST_CHECK(dt.is_ok() && dt->year == 2026 && dt->month == 12 && dt->day == 19 &&
               dt->hour == 1 && dt->minute == 38 && dt->second == 14.0 && !dt->is_nat);
    TEST_CHECK(to_fixed_string<64>(*dt).as_ref() == "2026-12-19T01:38:14");
    const auto nat = parse<CivilDateTime>("NaT");
    TEST_CHECK(nat.is_ok() && nat->is_nat && to_fixed_string<16>(*nat).as_ref() == "NaT");

    // CivilDateTime carry propagation on rounding & strict ISO-8601 parsing
    const CivilDateTime carry_dt{2026, 12, 31, 23, 59, 59.9999, false};
    TEST_CHECK(to_fixed_string<64>(carry_dt).as_ref() == "2027-01-01T00:00:00");
    const CivilDateTime neg_dt{-44, 3, 15, 12, 30, 0.25, false};
    const FixedString<64> neg_dt_str = to_fixed_string<64>(neg_dt);
    TEST_CHECK(neg_dt_str.as_ref() == "-0044-03-15T12:30:00.250");
    const auto neg_dt_rt = parse<CivilDateTime>(neg_dt_str);
    TEST_CHECK(neg_dt_rt.is_ok() && *neg_dt_rt == neg_dt);
    TEST_CHECK(parse<CivilDateTime>("2026-12-19T01:38:14Z").is_ok());
    TEST_CHECK(parse<CivilDateTime>("2024-02-29T00:00:00").is_ok());
    const auto dt_bad_trail = parse<CivilDateTime>("2026-12-19T01:38:14   ");
    TEST_CHECK(dt_bad_trail.is_err() && dt_bad_trail.error().code == ErrorCode::InvalidData &&
               dt_bad_trail.error().offset == 19u);
    const auto dt_bad_leap = parse<CivilDateTime>("2026-02-29T00:00:00");
    TEST_CHECK(dt_bad_leap.is_err() && dt_bad_leap.error().code == ErrorCode::InvalidData &&
               dt_bad_leap.error().offset == 8u);
    TEST_CHECK(parse<CivilDateTime>("2026-13-01T00:00:00").is_err());
    TEST_CHECK(parse<CivilDateTime>("2026-12-19T25:00:00").is_err());
    TEST_CHECK(parse<CivilDateTime>("2026-12-19T01:38:14.").is_err());

    // CalendarTime formatting & full 9-field strict round-trip
    const CalendarTime now = utc_time();
    const FixedString<64> now_str = to_fixed_string<64>(now);
    const auto now_rt = parse<CalendarTime>(now_str);
    TEST_CHECK(now_rt.is_ok() && *now_rt == now);
    const auto cal_neg = parse<CalendarTime>("-0044-03-15T08:09:10.125Z");
    TEST_CHECK(cal_neg.is_ok() && cal_neg->year == -44 && cal_neg->month == 3 && cal_neg->day == 15 &&
               cal_neg->hour == 8 && cal_neg->minute == 9 && cal_neg->second == 10 &&
               cal_neg->millisecond == 125);
    TEST_CHECK(to_fixed_string<64>(*cal_neg).as_ref() == "-0044-03-15T08:09:10.125");
    const auto cal_carry = parse<CalendarTime>("2026-12-31T23:59:59.9999");
    TEST_CHECK(cal_carry.is_ok() && cal_carry->year == 2027 && cal_carry->month == 1 && cal_carry->day == 1 &&
               cal_carry->hour == 0 && cal_carry->minute == 0 && cal_carry->second == 0 &&
               cal_carry->millisecond == 0);
    TEST_CHECK(parse<CalendarTime>("2026-12-19T01:38:14x").is_err());
    TEST_CHECK(parse<CalendarTime>("2026-02-29T00:00:00").is_err());

    // User-defined custom types (ADL, T::parse + inline to_string, T::parse -> Result<T, Error>)
    const auto pt = parse<LexAdlPoint>("(10,-20)");
    TEST_CHECK(pt.is_ok() && pt->x == 10 && pt->y == -20);
    TEST_CHECK(to_fixed_string<32>(*pt).as_ref() == "(10,-20)");
    const auto net_id = parse<LexInlineNetLike>("id:4242");
    TEST_CHECK(net_id.is_ok() && net_id->tag == 4242u);
    TEST_CHECK(to_fixed_string<32>(*net_id).as_ref() == "id:4242");
    const auto ep = parse<LexErrorParseType>("-77");
    TEST_CHECK(ep.is_ok() && ep->val == -77);
    TEST_CHECK(parse<LexErrorParseType>("nope").is_err());

    // Zero-allocation guarantees (`NoAllocScope`), enums, alignment & UTF-8 boundary clamping
    {
        NoAllocScope no_alloc;
        TEST_CHECK(to_fixed_string<16>(42).as_ref() == "42");
        TEST_CHECK(to_fixed_string<16>(true).as_ref() == "true");
        TEST_CHECK(to_fixed_string<16>(false).as_ref() == "false");
        TEST_CHECK(to_fixed_string<16>('A').as_ref() == "A");
        TEST_CHECK(format_fixed<32>("{}", LexSampleEnum::Alpha).as_ref() == "3");
        TEST_CHECK(format_fixed<32>("0x{:02x}", LexSampleEnum::Beta).as_ref() == "0x2a");
        TEST_CHECK(format_fixed<64>("{:>16}", Complex<f64>{1.5, -2.0}).as_ref() == "          1.5-2i");
        TEST_CHECK(format_fixed<64>("{:<10}", LexAdlPoint{1, 2}).as_ref() == "(1,2)     ");
        TEST_CHECK(format_fixed<64>("{:^9}", LexAdlPoint{1, 2}).as_ref() == "  (1,2)  ");

        // UTF-8 safe truncation via precision & FixedString bounds
        const LexCustomText ru{"\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"}; // "Привет" (12 B)
        TEST_CHECK(format_fixed<64>("{:.5}", ru).as_ref() == "\xD0\x9F\xD1\x80");     // "Пр" (4 B)
        TEST_CHECK(format_fixed<64>("{:>6.5}", ru).as_ref() == "  \xD0\x9F\xD1\x80"); // 2 spaces + "Пр"
        TEST_CHECK(!try_to_fixed_string<8>(ru).has_value());
        TEST_CHECK(to_fixed_string<8>(ru).as_ref() == "\xD0\x9F\xD1\x80\xD0\xB8");    // 6 B (3 codepoints)

        char raw_buf[8]{};
        const StringRef buf_res = to_string_buf(MutStringRef(raw_buf, sizeof(raw_buf)), ru);
        TEST_CHECK(buf_res == "\xD0\x9F\xD1\x80\xD0\xB8");
        TEST_CHECK(raw_buf[buf_res.size()] == '\0');

        // StringSink rejection vs safe UTF-8 truncation with 0 heap allocations
        FixedString<8> small_dst;
        TEST_CHECK(!try_to_string_sink(StringSink(small_dst), ru));
        TEST_CHECK(small_dst.empty());
        to_string_sink(StringSink(small_dst), ru);
        TEST_CHECK(small_dst.as_ref() == "\xD0\x9F\xD1\x80\xD0\xB8"); // 6 B UTF-8 boundary
        small_dst.clear();
        TEST_CHECK(!try_to_string_sink(StringSink(small_dst), LexRepeatedChar{'A', 350u}));
        TEST_CHECK(small_dst.empty());
        to_string_sink(StringSink(small_dst), LexRepeatedChar{'A', 350u});
        TEST_CHECK(small_dst.as_ref() == "AAAAAAA");
        FixedString<128> fit128_dst;
        TEST_CHECK(!try_to_string_sink(StringSink(fit128_dst), LexRepeatedChar{'A', 200u}));
        TEST_CHECK(fit128_dst.empty());
        FixedString<16> fit_dst;
        TEST_CHECK(try_to_string_sink(StringSink(fit_dst), LexAdlPoint{3, 4}));
        TEST_CHECK(fit_dst.as_ref() == "(3,4)");

        // Full-buffer empty-write semantics for try_append_value
        FixedString<4> full_fs("abc");
        TEST_CHECK(full_fs.full());
        TEST_CHECK(try_append_value(full_fs, LexRepeatedChar{'x', 0u}));
        TEST_CHECK(!try_append_value(full_fs, LexRepeatedChar{'x', 1u}));
        TEST_CHECK(full_fs.as_ref() == "abc");

        // Explicit FormatTraits<T> specialization respected across fast-path entry points
        const LexTraitOverride ov{42};
        TEST_CHECK(to_fixed_string<16>(ov).as_ref() == "T:42");
        char ov_buf[16]{};
        TEST_CHECK(to_string_buf(MutStringRef(ov_buf, sizeof(ov_buf)), ov) == "T:42");
        FixedString<16> ov_sink;
        to_string_sink(StringSink(ov_sink), ov);
        TEST_CHECK(ov_sink.as_ref() == "T:42");
        TEST_CHECK(no_alloc.violations() == 0u);
    }

    // Dynamic allocation paths (`to_small_string`, `to_string`, `to_string_arena`, long `StringSink`, two-pass align)
    CountingUpstream conv_stats{};
    Allocator conv_alloc = conv_stats.make_allocator();
    {
        const SmallString<64> ss = to_small_string<64>(LexRepeatedChar{'Z', 300u}, &conv_alloc);
        TEST_CHECK(ss.size() == 300u && ss[0] == 'Z' && ss[299] == 'Z');

        const String ls = keel::to_string(LexRepeatedChar{'Q', 320u}, &conv_alloc);
        TEST_CHECK(ls.size() == 320u && ls[0] == 'Q' && ls[319] == 'Q');

        const String ov_str = keel::to_string(LexTraitOverride{-7}, &conv_alloc);
        TEST_CHECK(ov_str.as_ref() == "T:-7");

        String sink_dst(&conv_alloc);
        TEST_CHECK(try_to_string_sink(StringSink(sink_dst), LexRepeatedChar{'M', 350u}));
        TEST_CHECK(sink_dst.size() == 350u);

        const String aligned_long = format_alloc(&conv_alloc, "{:>310}", LexRepeatedChar{'K', 300u});
        TEST_CHECK(aligned_long.size() == 310u && aligned_long[0] == ' ' && aligned_long[9] == ' ' &&
                   aligned_long[10] == 'K' && aligned_long[309] == 'K');

        Arena arena(65536u, &conv_alloc);
        const StringRef a_str = to_string_arena(arena, Complex<f64>{3.0, -4.0});
        TEST_CHECK(a_str == "3-4i");
    }
    TEST_CHECK(conv_stats.live_blocks == 0u && conv_stats.live_bytes == 0u);

    // Environment parsing helpers (`env_parse<T>` / `env_get_or<T>`)
    const StringRef kTestEnvKey = "KEEL_TEST_LEX_PORT";
    keel::discard(env_unset(kTestEnvKey));
    TEST_CHECK(!env_parse<u16>(kTestEnvKey).has_value());
    TEST_CHECK(env_get_or<i32>(kTestEnvKey, -9) == -9);
    TEST_CHECK(env_set(kTestEnvKey, "8443").is_ok());
    const auto env_p = env_parse<u16>(kTestEnvKey);
    TEST_CHECK(env_p.has_value() && env_p->is_ok() && **env_p == 8443u);
    TEST_CHECK(env_get_or<u16>(kTestEnvKey, 80u) == 8443u);
    TEST_CHECK(env_set(kTestEnvKey, "99999").is_ok());
    const auto env_bad = env_parse<u16>(kTestEnvKey);
    TEST_CHECK(env_bad.has_value() && env_bad->is_err() &&
               env_bad->error().code == ErrorCode::Overflow);
    TEST_CHECK(env_get_or<u16>(kTestEnvKey, 80u) == 80u);
    keel::discard(env_unset(kTestEnvKey));
}

void test_fs_helpers_and_coalesced_watcher() {
    // 1. path_validate_filename
    TEST_CHECK(path_validate_filename("script.m").empty());
    TEST_CHECK(path_validate_filename("console.m").empty());
    TEST_CHECK(path_validate_filename("com10.txt").empty());
    TEST_CHECK(path_validate_filename(".gitignore").empty());
    TEST_CHECK(!path_validate_filename("").empty());
    TEST_CHECK(!path_validate_filename(".").empty());
    TEST_CHECK(!path_validate_filename("..").empty());
    TEST_CHECK(!path_validate_filename("bad.").empty());
    TEST_CHECK(!path_validate_filename("bad ").empty());
    TEST_CHECK(!path_validate_filename("bad|name.m").empty());
    TEST_CHECK(!path_validate_filename("a/b").empty());
    TEST_CHECK(!path_validate_filename("a\nb").empty());
    TEST_CHECK(!path_validate_filename("CON").empty());
    TEST_CHECK(!path_validate_filename("con.m").empty());
    TEST_CHECK(!path_validate_filename("LPT1.txt").empty());
    TEST_CHECK(!path_validate_filename("aux ").empty());
    TEST_CHECK(!path_validate_filename("nul").empty());

    // 2. path_suggest_default_name & path_build_unique_copy
    auto tmp_res = fs_create_temp_dir("keel_fs_helpers_");
    TEST_CHECK(tmp_res.is_ok());
    if (tmp_res.is_err()) {
        return;
    }
    const String root = path_normalize(tmp_res->as_ref());

    const String s1 = path_suggest_default_name(root.as_ref(), "script", ".m", true);
    TEST_CHECK(s1 == "script1.m");
    TEST_CHECK(fs_write_text(path_join_buf(root.as_ref(), s1.as_ref()).as_ref(), "a=1;").is_ok());
    const String s2 = path_suggest_default_name(root.as_ref(), "script", ".m", true);
    TEST_CHECK(s2 == "script2.m");

    const String d1 = path_suggest_default_name(root.as_ref(), "new_folder", {}, false);
    TEST_CHECK(d1 == "new_folder");
    TEST_CHECK(fs_create_dir(path_join_buf(root.as_ref(), d1.as_ref()).as_ref()).is_ok());
    const String d2 = path_suggest_default_name(root.as_ref(), "new_folder", {}, false);
    TEST_CHECK(d2 == "new_folder2");

    const String orig_f = path_join(root.as_ref(), "a.m");
    TEST_CHECK(fs_write_text(orig_f.as_ref(), "x=1;").is_ok());
    const String c1 = path_build_unique_copy(root.as_ref(), "a.m", false);
    TEST_CHECK(path_basename(c1.as_ref()) == "a_copy.m");
    TEST_CHECK(fs_write_text(c1.as_ref(), "x=2;").is_ok());
    const String c2 = path_build_unique_copy(root.as_ref(), "a.m", false);
    TEST_CHECK(path_basename(c2.as_ref()) == "a_copy2.m");

    // 3. fs_copy_tree (nested, cycle guard, overwrite guard)
    const String tree_src = path_join(root.as_ref(), "src_tree");
    const String tree_sub = path_join(tree_src.as_ref(), "sub");
    const String tree_file = path_join(tree_sub.as_ref(), "deep.txt");
    TEST_CHECK(fs_create_dirs(tree_sub.as_ref()).is_ok());
    TEST_CHECK(fs_write_text(tree_file.as_ref(), "hello-tree").is_ok());

    const String tree_dst = path_join(root.as_ref(), "dst_tree");
    TEST_CHECK(fs_copy_tree(tree_src.as_ref(), tree_dst.as_ref()).is_ok());
    auto copied_txt = fs_read_text(path_join_buf(tree_dst.as_ref(), "sub/deep.txt").as_ref());
    TEST_CHECK(copied_txt.is_ok() && copied_txt.value() == "hello-tree");

    const Error exists_err = fs_copy_tree(tree_src.as_ref(), tree_dst.as_ref());
    TEST_CHECK(exists_err.is_err() && exists_err.code == ErrorCode::AlreadyExists);

    const Error self_err = fs_copy_tree(tree_src.as_ref(), tree_src.as_ref());
    TEST_CHECK(self_err.is_err() && self_err.code == ErrorCode::InvalidArgument);

    const String nested_dst = path_join(tree_src.as_ref(), "sub/into_self");
    const Error cycle_err = fs_copy_tree(tree_src.as_ref(), nested_dst.as_ref());
    TEST_CHECK(cycle_err.is_err() && cycle_err.code == ErrorCode::InvalidArgument);

    // 4. fs_move (file, dir, non-destructive guard, cycle guard)
    const String move_src_f = path_join(root.as_ref(), "mv_a.txt");
    const String move_dst_f = path_join(root.as_ref(), "mv_b.txt");
    TEST_CHECK(fs_write_text(move_src_f.as_ref(), "mv-data").is_ok());
    TEST_CHECK(fs_write_text(move_dst_f.as_ref(), "keep-me").is_ok());
    const Error mv_coll = fs_move(move_src_f.as_ref(), move_dst_f.as_ref());
    TEST_CHECK(mv_coll.is_err() && mv_coll.code == ErrorCode::AlreadyExists);
    auto kept = fs_read_text(move_dst_f.as_ref());
    TEST_CHECK(kept.is_ok() && kept.value() == "keep-me");
    TEST_CHECK(fs_remove(move_dst_f.as_ref()).is_ok());
    TEST_CHECK(fs_move(move_src_f.as_ref(), move_dst_f.as_ref()).is_ok());
    TEST_CHECK(!fs_exists(move_src_f.as_ref()) && fs_exists(move_dst_f.as_ref()));

    const Error mv_cycle = fs_move(tree_dst.as_ref(), path_join_buf(tree_dst.as_ref(), "sub/cycle").as_ref());
    TEST_CHECK(mv_cycle.is_err() && mv_cycle.code == ErrorCode::InvalidArgument);

    const String tree_moved = path_join(root.as_ref(), "moved_tree");
    TEST_CHECK(fs_move(tree_dst.as_ref(), tree_moved.as_ref()).is_ok());
    TEST_CHECK(!fs_exists(tree_dst.as_ref()) && fs_exists(path_join_buf(tree_moved.as_ref(), "sub/deep.txt").as_ref()));

    // 5. CoalescedFileWatcher
#if !defined(__EMSCRIPTEN__)
    {
        Atomic<u32> wake_count{0u};
        CoalescedFileWatcher cw(CoalescedWatchConfig{
            .quiet_gap_ms = 25u,
            .max_burst_ms = 80u,
            .recursive = true
        });
        cw.set_wake_callback([&]() {
            wake_count.fetch_add(1u, MemoryOrder::Release);
        });
        cw.set_watched_dir(tree_moved.as_ref());

        bool saw_initial = false;
        const u64 t0 = monotonic_ms();
        while ((monotonic_ms() - t0) < 2000ULL) {
            if (cw.consume_dirty()) {
                saw_initial = true;
                break;
            }
            sleep_ms(10ULL);
        }
        TEST_CHECK(saw_initial);

        const String hot = path_join(tree_moved.as_ref(), "sub/burst.txt");
        for (u32 b = 0u; b < 5u; ++b) {
            TEST_CHECK(fs_write_text(hot.as_ref(), format("burst-{}", b).as_ref()).is_ok());
        }
        bool saw_burst = false;
        const u64 t1 = monotonic_ms();
        while ((monotonic_ms() - t1) < 2000ULL) {
            if (cw.consume_dirty()) {
                saw_burst = true;
                break;
            }
            sleep_ms(10ULL);
        }
        TEST_CHECK(saw_burst);
        TEST_CHECK(wake_count.load(MemoryOrder::Acquire) >= 2u);

        cw.set_watched_dir(root.as_ref());
        bool saw_rebind = false;
        const u64 t2 = monotonic_ms();
        while ((monotonic_ms() - t2) < 2000ULL) {
            if (cw.consume_dirty()) {
                saw_rebind = true;
                break;
            }
            sleep_ms(10ULL);
        }
        TEST_CHECK(saw_rebind);
        cw.stop();
    }
#endif

    keel::discard(fs_remove_all(root.as_ref()));
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2) {
        const StringRef arg(argv[1]);
        if (arg == "--crash-test-abort" || arg == "--crash-test-segv") {
            OsCrashOptions opts{};
            opts.print_default_report = true;
            opts.print_backtrace = true;
            opts.callback = [](const OsCrashInfo& info, void*) noexcept {
                os_signal_write_stderr("CUSTOM_CRASH_CB:");
                os_signal_write_stderr(os_crash_signal_name(info.signal));
                os_signal_write_stderr("\n");
            };
            keel::discard(os_crash_install_handler(opts));
            if (arg == "--crash-test-abort") {
                std::abort(); // keel-lint: ignore
            } else {
                volatile i32* bad = nullptr;
                *bad = 42;
            }
            return 0;
        }
        if (arg == "--crash-test-full-scratch-underflow") {
            MemoryDiagConfig fcfg{};
            fcfg.mode = MemoryDiagMode::FullVerify;
            configure_memory_diagnostics(fcfg);

            MemoryTagScope tag("CrashTest/FullScratchUnderflow");
            ArenaTemp scratch = get_scratch();
            u8* p = static_cast<u8*>(scratch.allocator()->try_alloc_bytes(128u, 8u));
            if (p) {
                volatile u8* bad = p - 2;
                *bad = 0x7Au;
            }
            return 0;
        }
        if (arg == "--crash-test-guard-heap-read" || arg == "--crash-test-guard-scratch-read") {
            // Also install os_crash_install_handler so Win32 child exits immediately without WER dialog popups
            // after VEH prints the KEEL MEMORY VIOLATION: GuardPageFault report.
            OsCrashOptions copts{};
            copts.print_default_report = false;
            copts.print_backtrace = false;
            keel::discard(os_crash_install_handler(copts));

            MemoryDiagConfig gcfg{};
            gcfg.mode = MemoryDiagMode::GuardPage;
            configure_memory_diagnostics(gcfg);

            const auto opaque_ro_byte = [](const void* p, isize off) noexcept -> const volatile u8* {
                volatile usize raw = reinterpret_cast<usize>(p);
                const usize target = as<usize>(as<isize>(raw) + off);
                return reinterpret_cast<const volatile u8*>(target);
            };

            if (arg == "--crash-test-guard-heap-read") {
                MemoryTagScope tag("CrashTest/HeapReadGuard");
                void* p = default_allocator()->try_alloc_bytes(29u, 1u);
                volatile u8 sink = *opaque_ro_byte(p, 29);
                keel::unused(sink);
            } else {
                const char* raw_dangling = nullptr;
                {
                    MemoryTagScope tag("CrashTest/ScratchDanglingRef");
                    ArenaTemp scratch = get_scratch();
                    const StringRef s = scratch.arena().alloc_string("dangling_scratch_payload");
                    raw_dangling = s.data();
                }
                volatile u8 sink = *opaque_ro_byte(raw_dangling, 0);
                keel::unused(sink);
            }
            return 0;
        }
    }
    const StringRef self_exe = (argc >= 1 && argv[0]) ? StringRef(argv[0]) : StringRef{};
    g_post_exit_keel_pools.armed = true;
    test_core_and_bits();
    test_arena_and_memory();
    test_vocabulary();
    test_containers();
    test_text_utf8_and_numbers();
    test_fs_and_io();
    test_std_interop();
    test_algo_and_rtree();
    test_review_regressions();
    test_four_tier_symmetry_and_purity();
    test_stage1_primitives();
    test_fixed_and_small_ptr();
    test_fast_pimpl_incomplete();
    test_complex();
    test_math();
    test_step0_memory_and_arena_spillover();
    test_step0_checked_sat_and_endian();
    test_stage0_fs_thread_pool_and_array_init();
    test_env_process_and_dynlib();
    test_md_ref_layouts();
    test_process_time_memory_trim_and_ascii();
    test_user_dirs_and_process_lock();
    test_arithmetic_casts();
    test_tier1_platform_primitives();
    test_tier2_platform_primitives();
    test_string_icase_math_and_algo();
    test_pair_and_tuple();
    test_extended_algorithms();
    test_os_signal(self_exe);
    test_v1_1_guikit_improvements();
    test_v1_5_search_and_iterators();
    {
        auto td = fs_temp_dir();
        TEST_CHECK(td.is_ok());
        const PathBuf tmp_dir = path_join_buf(td->as_ref(), "keel_resize_prealloc_test");
        keel::discard(fs_create_dirs(tmp_dir));
        const PathBuf p = path_join_buf(tmp_dir, "prealloc.bin");
        {
            auto f = File::open(p, FileMode::ReadWrite);
            TEST_CHECK(f.is_ok());
            if (f.is_ok()) {
                TEST_CHECK(f->resize(0u).is_ok());
                TEST_CHECK(f->preallocate(1024u * 1024u).is_ok());
                // Preallocate reserves clusters without changing logical EOF!
                auto sz0 = f->size();
                TEST_CHECK(sz0.is_ok() && *sz0 == 0);
                const StaticArray<u8, 4> hdr{1u, 2u, 3u, 4u};
                TEST_CHECK(f->pwrite(0u, hdr).is_ok());
                TEST_CHECK(f->resize(4096u).is_ok());
                auto sz1 = f->size();
                TEST_CHECK(sz1.is_ok() && *sz1 == 4096);
                TEST_CHECK(f->resize(4u).is_ok());
                auto sz2 = f->size();
                TEST_CHECK(sz2.is_ok() && *sz2 == 4);
                TEST_CHECK(f->close().is_ok());
            }
        }
        keel::discard(fs_remove_all(tmp_dir));
    }
    {
        // v1.5.2: Move-only error types, template commas, parenthesized LHS, ParseError, lvalue Result, and KEEL_TRY_SET
        struct MoveOnlyErr {
            ErrorCode code = ErrorCode::Ok;
            UniquePtr<i32> detail;

            MoveOnlyErr() noexcept = default;
            MoveOnlyErr(ErrorCode c, i32 d) : code(c), detail(make_unique<i32>(d)) {}
            MoveOnlyErr(const MoveOnlyErr&) = delete;
            MoveOnlyErr& operator=(const MoveOnlyErr&) = delete;
            MoveOnlyErr(MoveOnlyErr&&) noexcept = default;
            MoveOnlyErr& operator=(MoveOnlyErr&&) noexcept = default;

            [[nodiscard]] bool is_ok() const noexcept { return code == ErrorCode::Ok; }
        };

        auto make_pair_t = []<typename A, typename B>(A a, B b, bool ok) -> Result<Pair<A, B>, MoveOnlyErr> {
            if (!ok) return MoveOnlyErr(ErrorCode::InvalidData, 77);
            return make_pair(a, b);
        };

        auto void_step = [](bool ok) -> Result<void, MoveOnlyErr> {
            if (!ok) return MoveOnlyErr(ErrorCode::TimedOut, 99);
            return {};
        };

        auto run_pipeline = [&](bool fail_void, bool fail_pair) -> Result<i64, MoveOnlyErr> {
            KEEL_TRY(void_step(!fail_void));
            // Template commas in RHS + parenthesized multi-param template & structured binding in LHS!
            KEEL_TRY_ASSIGN((Pair<i32, i64> p1), make_pair_t.template operator()<i32, i64>(10, 20LL, !fail_pair));
            KEEL_TRY_ASSIGN((auto [x, y]), make_pair_t.template operator()<i32, i64>(p1.first + 5, p1.second + 1, true));
            return as<i64>(x) + y;
        };

        auto ok_res = run_pipeline(false, false);
        TEST_CHECK(ok_res.is_ok() && *ok_res == 36);

        auto err_v = run_pipeline(true, false);
        TEST_CHECK(err_v.is_err() && err_v.error().code == ErrorCode::TimedOut && *err_v.error().detail == 99);
        MoveOnlyErr moved_out = keel::move(err_v).error();
        TEST_CHECK(moved_out.detail && *moved_out.detail == 99);

        auto err_p = run_pipeline(false, true);
        TEST_CHECK(err_p.is_err() && err_p.error().code == ErrorCode::InvalidData && *err_p.error().detail == 77);

        // ParseError direct propagation + nested IIFE KEEL_TRY (no -Wshadow!)
        auto parse_fn = [](bool ok) -> ParseError {
            KEEL_TRY([&]() -> ParseError {
                return ok ? ParseError::ok() : ParseError{ErrorCode::InvalidData, 13u};
            }());
            return ParseError::ok();
        };
        TEST_CHECK(parse_fn(true).is_ok());
        const ParseError pe = parse_fn(false);
        TEST_CHECK(pe.is_err() && pe.offset == 13u);

        // Lvalue Result<TrackedObj> zero-copy check + KEEL_TRY_SET single-statement lifetime & unbraced if/else safety!
        const i32 base_live = TrackedObj::live_count;
        auto set_and_lifetime = [&]() -> Result<i32> {
            Result<TrackedObj> lv(TrackedObj(42));
            const i32 after_lv = TrackedObj::live_count;
            TEST_CHECK(after_lv == base_live + 1);
            KEEL_TRY(lv); // Must bind by reference without copying TrackedObj!
            TEST_CHECK(TrackedObj::live_count == after_lv);

            TrackedObj dst(1);
            const i32 before_set = TrackedObj::live_count;
            if (true)
                KEEL_TRY_SET(dst, Result<TrackedObj>(TrackedObj(88)));
            else
                dst.value = -999;
            // Temporary Result<TrackedObj> inside KEEL_TRY_SET must ALREADY be destroyed here!
            TEST_CHECK(TrackedObj::live_count == before_set);
            return dst.value + lv.value().value;
        };
        auto sr = set_and_lifetime();
        TEST_CHECK(sr.is_ok() && *sr == 130);
        TEST_CHECK(TrackedObj::live_count == base_live);
    }

    // 14. swap_ranges, rotate, rotate_left, rotate_right, and rotate_copy (constexpr, large buffers, move-only)
    {
        constexpr bool cx_ok = []() constexpr {
            i32 a[7] = {0, 1, 2, 3, 4, 5, 6};
            const usize new_zero = keel::rotate(a, 3);
            if (new_zero != 4) return false;
            const i32 exp1[7] = {3, 4, 5, 6, 0, 1, 2};
            for (usize i = 0; i < 7; ++i) {
                if (a[i] != exp1[i]) return false;
            }

            keel::rotate_right(a, 3);
            for (usize i = 0; i < 7; ++i) {
                if (a[i] != as<i32>(i)) return false;
            }

            keel::rotate_left(a, 1);
            if (a[0] != 1 || a[6] != 0) return false;
            keel::rotate_right(a, 1);
            for (usize i = 0; i < 7; ++i) {
                if (a[i] != as<i32>(i)) return false;
            }

            i32 b[7] = {10, 11, 12, 13, 14, 15, 16};
            keel::swap_ranges(a, b);
            if (a[0] != 10 || b[6] != 6) return false;

            i32 c[7] = {};
            keel::rotate_copy(b, 5, c);
            const i32 exp2[7] = {5, 6, 0, 1, 2, 3, 4};
            for (usize i = 0; i < 7; ++i) {
                if (c[i] != exp2[i]) return false;
            }
            return true;
        }();
        static_assert(cx_ok);
        TEST_CHECK(cx_ok);

        // Exhaustive small & medium sizes + large > 512B buffers (exercises mem_move, symmetric swap_ranges, and Gries-Mills)
        for (const usize n : {usize{0}, usize{1}, usize{2}, usize{7}, usize{16}, usize{257}, usize{600}}) {
            Array<u64> base;
            base.resize(n);
            for (usize i = 0; i < n; ++i) base[i] = as<u64>(i + 100u);

            const usize pivots[] = {
                usize{0},
                n > 0 ? usize{1} : usize{0},
                n / 2,
                (n + 1) / 2,
                n > 1 ? (n - 1) : usize{0},
                (n >= 200) ? usize{173} : (n / 3),
                (n >= 400) ? (n - usize{173}) : ((2 * n) / 3),
                n,
            };

            for (const usize k : pivots) {
                Array<u64> work = base.clone();
                const usize pos = keel::rotate(work, k);
                const usize expected_pos = (k == 0) ? n : (n - k);
                TEST_CHECK(pos == expected_pos);

                for (usize i = 0; i < n; ++i) {
                    const usize src_idx = (n == 0) ? 0 : ((i + k) % n);
                    if (work[i] != base[src_idx]) {
                        TEST_CHECK(work[i] == base[src_idx]);
                        break;
                    }
                }

                // Round-trip via rotate_right on MutArrayRef slice
                keel::rotate_right(work.as_mut_ref(), k);
                TEST_CHECK(work == base);

                // rotate_copy verification
                Array<u64> copied;
                copied.resize(n);
                keel::rotate_copy(base, k, copied);
                keel::rotate_left(work, k);
                TEST_CHECK(copied == work);
            }
        }

        // Large > 512B swap_ranges check (exercises 512-byte chunked mem_copy loop + remainder)
        Array<u64> sr_a;
        Array<u64> sr_b;
        sr_a.resize(150); // 1200 bytes
        sr_b.resize(150);
        for (usize i = 0; i < 150; ++i) {
            sr_a[i] = as<u64>(i);
            sr_b[i] = as<u64>(i + 1000u);
        }
        keel::swap_ranges(sr_a, sr_b);
        TEST_CHECK(sr_a[0] == 1000u && sr_a[149] == 1149u);
        TEST_CHECK(sr_b[0] == 0u && sr_b[149] == 149u);
        keel::swap_ranges(sr_a.as_mut_ref().slice(10, 100), sr_b.as_mut_ref().slice(10, 100));
        TEST_CHECK(sr_a[9] == 1009u && sr_a[10] == 10u && sr_a[109] == 109u && sr_a[110] == 1110u);

        // Move-only UniquePtr<i32> verification across left=1, right=1, symmetric, and coprime multi-step Gries-Mills
        for (const usize k : {usize{0}, usize{1}, usize{9}, usize{11}, usize{14}, usize{22}, usize{23}}) {
            Array<UniquePtr<i32>> ptrs;
            for (i32 i = 0; i < 23; ++i) {
                ptrs.push_back(make_unique<i32>(i + 1));
            }
            keel::rotate_left(ptrs, k);
            for (usize i = 0; i < 23; ++i) {
                const i32 exp_v = as<i32>((i + k) % 23u) + 1;
                TEST_CHECK(ptrs[i] && *ptrs[i] == exp_v);
            }
            keel::rotate_right(ptrs, k);
            for (usize i = 0; i < 23; ++i) {
                TEST_CHECK(ptrs[i] && *ptrs[i] == as<i32>(i) + 1);
            }
        }

        // String rotation
        String s_rot("abcdefg");
        keel::rotate_left(s_rot, 2);
        TEST_CHECK(s_rot == "cdefgab");
        keel::rotate_right(s_rot, 2);
        TEST_CHECK(s_rot == "abcdefg");
    }

    // -------------------------------------------------------------------------
    // ByteWriter (MemoryWriter & BufferedFileWriter) + SpscRing<T>
    // -------------------------------------------------------------------------
    {
        // 1. MemoryWriter sequential write + write_at patching
        Array<u8> mem_out;
        MemoryWriter mw(mem_out);
        const u8 hdr_zero[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        const u8 payload[6] = {10, 20, 30, 40, 50, 60};
        TEST_CHECK(mw.write(ByteRef(hdr_zero, 8)).is_ok());
        TEST_CHECK(mw.write(ByteRef(payload, 6)).is_ok());
        TEST_CHECK(mw.position() == 14u);
        const u8 magic[4] = {'R', 'I', 'F', 'F'};
        TEST_CHECK(mw.supports_write_at());
        TEST_CHECK(mw.write_at(0, ByteRef(magic, 4)).is_ok());
        TEST_CHECK(!mw.write_at(12, ByteRef(magic, 4)).is_ok());
        TEST_CHECK(mw.position() == 14u);
        TEST_CHECK(mem_out[0] == 'R' && mem_out[3] == 'F' && mem_out[8] == 10 && mem_out[13] == 60);

        // 2. BufferedFileWriter small buffer + multi-chunk overflow + mid-stream write_at + continued write
        auto tmp_res = fs_temp_dir();
        TEST_CHECK(tmp_res.is_ok());
        String tmp_path = path_join(tmp_res.value().as_ref(), "keel_test_buf_writer.bin");
        {
            auto bfw_res = BufferedFileWriter::open(tmp_path.as_ref(), 4096);
            TEST_CHECK(bfw_res.is_ok());
            BufferedFileWriter bfw = keel::move(bfw_res.value());
            TEST_CHECK(bfw.write(ByteRef(hdr_zero, 8)).is_ok());

            Array<u8> big_chunk(10000, u8{0});
            for (usize i = 0; i < big_chunk.size(); ++i) {
                big_chunk[i] = as<u8>((i * 17u + 3u) & 0xFFu);
            }
            TEST_CHECK(bfw.write(big_chunk.as_ref().slice(0, 3000)).is_ok());
            TEST_CHECK(bfw.write(big_chunk.as_ref().slice(3000, 7000)).is_ok());
            TEST_CHECK(bfw.write_at(0, ByteRef(magic, 4)).is_ok());
            TEST_CHECK(bfw.write(ByteRef(payload, 6)).is_ok());
            TEST_CHECK(bfw.position() == 10014u);
            TEST_CHECK(bfw.close().is_ok());
        }
        {
            auto rd = fs_read_file(tmp_path.as_ref());
            TEST_CHECK(rd.is_ok());
            const Array<u8>& bytes = rd.value();
            TEST_CHECK(bytes.size() == 10014u);
            TEST_CHECK(bytes[0] == 'R' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == 'F');
            TEST_CHECK(bytes[4] == 0 && bytes[7] == 0);
            TEST_CHECK(bytes[8] == 3u && bytes[8 + 9999] == as<u8>((9999u * 17u + 3u) & 0xFFu));
            TEST_CHECK(bytes[10008] == 10 && bytes[10013] == 60);
        }
        keel::discard(fs_remove(tmp_path.as_ref()));

        // 3. SpscRing<u64>: wraparound, peek_slice, discard, move, and SPSC multithreaded stress
        auto ring_res = SpscRing<u64>::create(5);
        TEST_CHECK(ring_res.is_ok());
        SpscRing<u64> ring = keel::move(ring_res.value());
        TEST_CHECK(ring.capacity() == 8u);
        TEST_CHECK(ring.empty() && !ring.full());

        const u64 in6[6] = {11, 22, 33, 44, 55, 66};
        TEST_CHECK(ring.push_slice(ArrayRef<u64>(in6, 6)) == 6u);
        TEST_CHECK(ring.read_available() == 6u && ring.write_available() == 2u);

        u64 peek3[3]{};
        TEST_CHECK(ring.peek_slice(MutArrayRef<u64>(peek3, 3)) == 3u);
        TEST_CHECK(peek3[0] == 11u && peek3[2] == 33u);
        TEST_CHECK(ring.discard(2u) == 2u);
        TEST_CHECK(ring.read_available() == 4u);

        const u64 in4[4] = {77, 88, 99, 111};
        TEST_CHECK(ring.push_slice(ArrayRef<u64>(in4, 4)) == 4u);
        TEST_CHECK(ring.full());
        u64 dummy = 0;
        TEST_CHECK(!ring.try_push(999u));

        u64 out8[8]{};
        TEST_CHECK(ring.pop_slice(MutArrayRef<u64>(out8, 8)) == 8u);
        TEST_CHECK(out8[0] == 33u && out8[3] == 66u && out8[4] == 77u && out8[7] == 111u);
        TEST_CHECK(ring.empty() && !ring.try_pop(dummy));

        // Multi-threaded producer-consumer transfer of 100,000 items across wraparound boundaries
        SpscRing<u64> mt_ring(256);
        static constexpr usize kTotalItems = 100000;
        Atomic<bool> cons_ok{true};
        auto prod_res = Thread::spawn([&]() {
            u64 batch[13]{};
            usize sent = 0;
            while (sent < kTotalItems) {
                const usize rem = kTotalItems - sent;
                const usize chunk = (rem < 13u) ? rem : usize{13};
                for (usize i = 0; i < chunk; ++i) {
                    batch[i] = as<u64>(sent + i) * 6364136223846793005ULL + 1ULL;
                }
                usize off = 0;
                while (off < chunk) {
                    const usize n = mt_ring.push_slice(ArrayRef<u64>(batch + off, chunk - off));
                    if (n == 0) {
                        thread_yield();
                    } else {
                        off += n;
                    }
                }
                sent += chunk;
            }
        });
        auto cons_res = Thread::spawn([&]() {
            u64 batch[17]{};
            usize recvd = 0;
            while (recvd < kTotalItems) {
                const usize n = mt_ring.pop_slice(MutArrayRef<u64>(batch, 17));
                if (n == 0) {
                    thread_yield();
                    continue;
                }
                for (usize i = 0; i < n; ++i) {
                    const u64 expected = as<u64>(recvd + i) * 6364136223846793005ULL + 1ULL;
                    if (batch[i] != expected) {
                        cons_ok.store(false, MemoryOrder::Relaxed);
                    }
                }
                recvd += n;
            }
        });
        TEST_CHECK(prod_res.is_ok() && cons_res.is_ok());
        prod_res.value().join();
        cons_res.value().join();
        TEST_CHECK(cons_ok.load(MemoryOrder::Relaxed));
        TEST_CHECK(mt_ring.empty());
    }

    // ------------------------------------------------------------------------
    // Algorithm-agnostic value-hashing protocol (`keel_hash`, `HashAppend<T>`,
    // `hash_args`, `hash_append`, padding-safety, framing, float canonicalization)
    // ------------------------------------------------------------------------
    {
        enum class SampleMode : u8 { Alpha = 1, Beta = 2 };

        struct PackedUnannotated {
            u32 a = 0;
            u32 b = 0;
        };
        static_assert(HasUniqueObjectRepresentations<PackedUnannotated>);
        static_assert(!Hashable<PackedUnannotated>); // Must explicitly opt in via keel_hash!

        struct PaddedUnannotated {
            u8 tag = 0;
            u32 payload = 0;
        };
        static_assert(!HasUniqueObjectRepresentations<PaddedUnannotated>);
        static_assert(!Hashable<PaddedUnannotated>);
        static_assert(Hashable<CustomCompositeKey>);

        struct LocalStyleState {
            u8 mode = 0;
            f32 glow = 0.0f;
            constexpr void keel_hash(Hasher& h) const noexcept { h.add(mode, glow); }
        };
        static_assert(Hashable<LocalStyleState>);
        static_assert(hash_args(LocalStyleState{1, -0.0f}) == hash_args(LocalStyleState{1, +0.0f}));

        // 1. Compile-time constexpr evaluation + bit-exact parity with runtime + keel vocabulary types
        constexpr u64 ct_int = hash_args(u64{0x0102030405060708ULL}, i32{-42}, true, SampleMode::Beta);
        const u64 rt_int = hash_args(u64{0x0102030405060708ULL}, i32{-42}, true, SampleMode::Beta);
        static_assert(ct_int != kFnv1aOffsetBasis);
        TEST_CHECK(ct_int == rt_int);

        constexpr SourceLocation loc_a("widget.cpp", 42, 7);
        constexpr SourceLocation loc_b("widget.cpp", 42, 7);
        constexpr SourceLocation loc_c("other.cpp", 42, 7);
        static_assert(hash_args(loc_a) == hash_args(loc_b));
        static_assert(hash_args(loc_a) != hash_args(loc_c));
        static_assert(hash_args(make_pair(i32{1}, StringRef("ab"))) != hash_args(make_pair(i32{1}, StringRef("ac"))));
        static_assert(hash_args(make_tuple(i32{1}, -0.0f, true)) == hash_args(make_tuple(i32{1}, +0.0f, true)));
        static_assert(hash_args(Handle<i32>{3u, 1u}) != hash_args(Handle<i32>{1u, 3u}));
        static_assert(hash_args(Error{ErrorCode::NotFound, 2}) != hash_args(Error{ErrorCode::IoError, 2}));
        static_assert(hash_args(ParseError{ErrorCode::InvalidData, 10}) != hash_args(ParseError{ErrorCode::InvalidData, 11}));

        FixedRing<i32, 4> ring_a;
        ring_a.push_back(10);
        ring_a.push_back(20);
        Ring<i32> ring_b;
        ring_b.push_back(10);
        ring_b.push_back(20);
        TEST_CHECK(hash_args(ring_a) == hash_args(ring_b));

        HashMap<Pair<i32, i32>, i32> pair_map;
        pair_map.put(make_pair(4, 9), 36);
        TEST_CHECK(pair_map.get(make_pair(4, 9)) != nullptr && *pair_map.get(make_pair(4, 9)) == 36);

        // 2. IEEE-754 -0.0 == +0.0 and NaN canonicalization in constexpr & runtime
        static_assert(hash_args(-0.0f) == hash_args(+0.0f));
        static_assert(hash_args(-0.0) == hash_args(+0.0));
        static_assert(hash_args(Limits<f32>::quiet_nan()) == hash_args(-Limits<f32>::quiet_nan()));
        static_assert(hash_args(Limits<f64>::quiet_nan()) == hash_args(-Limits<f64>::quiet_nan()));

        // 3. String / slice framing prevents concatenation boundary collisions ("ab","c" != "a","bc")
        static_assert(hash_args("ab", "c") != hash_args("a", "bc"));
        static_assert(hash_args(StringRef("ab"), StringRef("c")) != hash_args(StringRef("a"), StringRef("bc")));
        static_assert(hash_args("Save") == hash_args(StringRef("Save")));
        static_assert(hash_args("Save") == hash_args(FixedString<32>("Save")));

        String dyn_save = String::from("Save");
        SmallString<16> small_save("Save");
        TEST_CHECK(hash_args(dyn_save) == hash_args("Save"));
        TEST_CHECK(hash_args(small_save) == hash_args("Save"));
        TEST_CHECK(fnv1a64(StringRef("hello")) == fnv1a64_chars("hello", 5));

        // 4. Optional, SentinelOptional, Complex, ArrayRef
        constexpr Optional<i32> opt_empty{};
        constexpr Optional<i32> opt_zero{0};
        static_assert(hash_args(opt_empty) != hash_args(opt_zero));
        static_assert(hash_args(Complex<f32>{-0.0f, 1.5f}) == hash_args(Complex<f32>{+0.0f, 1.5f}));

        const i32 nums_a[] = {1, 2, 3};
        const i32 nums_b[] = {1, 2};
        Array<i32> dyn_nums;
        dyn_nums.push_back(1);
        dyn_nums.push_back(2);
        dyn_nums.push_back(3);
        TEST_CHECK(hash_args(ArrayRef<i32>(nums_a, 3)) == hash_args(nums_a));
        TEST_CHECK(hash_args(dyn_nums) == hash_args(nums_a));
        static_assert(hash_args(StaticArray<f32, 3>{1.0f, -0.0f, 2.0f}) == hash_args(StaticArray<f32, 3>{1.0f, +0.0f, 2.0f}));
        TEST_CHECK(hash_args(ArrayRef<i32>(nums_a, 2), i32{3}) != hash_args(ArrayRef<i32>(nums_b, 1), ArrayRef<i32>(nums_a + 1, 2)));

        // 5. Incremental hash_append matches single-shot hash_args
        u64 stream_h = kFnv1aOffsetBasis;
        hash_append(stream_h, u32{7}, StringRef("node"));
        hash_append(stream_h, 3.5f);
        TEST_CHECK(stream_h == hash_args(u32{7}, StringRef("node"), 3.5f));

        // 6. CustomCompositeKey works directly in HashMap<CustomCompositeKey, i32> without custom Hash functor
        HashMap<CustomCompositeKey, i32> cmap;
        cmap.put(CustomCompositeKey{1, -0.0f, FixedString<16>("alpha")}, 100);
        cmap.put(CustomCompositeKey{2, 2.5f, FixedString<16>("beta")}, 200);
        const i32* found_alpha = cmap.get(CustomCompositeKey{1, +0.0f, FixedString<16>("alpha")});
        TEST_CHECK(found_alpha != nullptr && *found_alpha == 100);
    }

    // =========================================================================
    // Parallel & Single-Threaded IEEE-754 LSD Radix Sort
    // =========================================================================
    {
        // 1. Small, medium (single-thread radix), and large (parallel_team) f64 & i32 & u16 & i8
        const usize sizes[] = {0u, 1u, 17u, 5000u, 100000u};
        for (usize si = 0; si < 5u; ++si) {
            const usize n = sizes[si];
            Array<f64> a(n);
            Array<f64> ref(n);
            u64 rng = 0x9E3779B97F4A7C15ULL ^ n;
            for (usize i = 0; i < n; ++i) {
                rng ^= rng >> 12u;
                rng ^= rng << 25u;
                rng ^= rng >> 27u;
                const i64 sv = as<i64>(rng * 0x2545F4914F6CDD1DULL) % 500000LL - 250000LL;
                const f64 v = as<f64>(sv) * 0.125;
                a[i] = v;
                ref[i] = v;
            }
            radix_sort(a, false);
            sort(ref);
            bool ok_asc = true;
            for (usize i = 0; i < n; ++i) {
                if (a[i] != ref[i]) { ok_asc = false; break; }
            }
            TEST_CHECK(ok_asc);

            radix_sort(a, true);
            bool ok_desc = true;
            for (usize i = 0; i < n; ++i) {
                if (a[i] != ref[n - 1u - i]) { ok_desc = false; break; }
            }
            TEST_CHECK(ok_desc);
        }

        // 2. 1-byte parallel counting sort (i8 & u8) + signed boundary values (kMin, -1, 0, kMax)
        {
            const usize n = 80000u;
            Array<i8> b(n);
            Array<i8> bref(n);
            for (usize i = 0; i < n; ++i) {
                const i8 v = as<i8>(as<i32>((i * 131u + 17u) & 0xFFu) - 128);
                b[i] = v;
                bref[i] = v;
            }
            b[0] = Limits<i8>::kMin;
            bref[0] = Limits<i8>::kMin;
            b[1] = Limits<i8>::kMax;
            bref[1] = Limits<i8>::kMax;
            radix_sort(b, false);
            sort(bref);
            TEST_CHECK(mem_eq(b.data(), bref.data(), n));

            radix_sort(b, true);
            bool ok_i8_desc = true;
            for (usize i = 0; i < n; ++i) {
                if (b[i] != bref[n - 1u - i]) { ok_i8_desc = false; break; }
            }
            TEST_CHECK(ok_i8_desc);
        }

        // 3. Odd active-pass count (num_active == 1 and num_active == 3) + constant array (num_active == 0)
        {
            const usize n = 70000u;
            Array<u64> one_pass(n);
            for (usize i = 0; i < n; ++i) {
                one_pass[i] = 0x1122334455660000ULL | ((n - 1u - i) & 0xFFULL);
            }
            radix_sort(one_pass);
            bool mono1 = true;
            for (usize i = 1; i < n; ++i) {
                if (one_pass[i] < one_pass[i - 1u]) { mono1 = false; break; }
            }
            TEST_CHECK(mono1);

            Array<f64> all_eq(n, 42.5);
            radix_sort(all_eq);
            TEST_CHECK(all_eq[0] == 42.5 && all_eq[n - 1u] == 42.5);
        }

        // 4. IEEE-754 special values: +-0.0 stability, +-Inf, positive/negative NaN payloads, RadixNanOrder
        {
            const f64 nan_pos = bit_cast<f64>(0x7FF8000000000123ULL);
            const f64 nan_neg = bit_cast<f64>(0xFFF8000000000456ULL);
            const f64 neg_zero = -0.0;
            const f64 pos_zero = +0.0;
            const f64 inf_pos = Limits<f64>::infinity();
            const f64 inf_neg = -Limits<f64>::infinity();

            f64 ks[8] = {nan_neg, +0.0, 5.0, -0.0, inf_pos, nan_pos, -3.0, inf_neg};
            u32 vs[8] = {10u,     20u,  30u, 40u,  50u,     60u,     70u,  80u};
            radix_sort_by_key(MutArrayRef<f64>(ks, 8u), MutArrayRef<u32>(vs, 8u), false, RadixNanOrder::Auto);
            // Ascend + Auto (NaN last): [-Inf, -3.0, +0.0(20), -0.0(40), 5.0, +Inf, nan_neg(10), nan_pos(60)]
            TEST_CHECK(ks[0] == inf_neg && vs[0] == 80u);
            TEST_CHECK(ks[1] == -3.0    && vs[1] == 70u);
            TEST_CHECK(bit_cast<u64>(ks[2]) == bit_cast<u64>(pos_zero) && vs[2] == 20u);
            TEST_CHECK(bit_cast<u64>(ks[3]) == bit_cast<u64>(neg_zero) && vs[3] == 40u);
            TEST_CHECK(ks[4] == 5.0     && vs[4] == 30u);
            TEST_CHECK(ks[5] == inf_pos && vs[5] == 50u);
            TEST_CHECK(bit_cast<u64>(ks[6]) == bit_cast<u64>(nan_neg)  && vs[6] == 10u);
            TEST_CHECK(bit_cast<u64>(ks[7]) == bit_cast<u64>(nan_pos)  && vs[7] == 60u);

            // Descend + Auto (NaN first): [nan_neg(10), nan_pos(60), +Inf, 5.0, +0.0(20), -0.0(40), -3.0, -Inf]
            f64 kd[8] = {nan_neg, +0.0, 5.0, -0.0, inf_pos, nan_pos, -3.0, inf_neg};
            u32 vd[8] = {10u,     20u,  30u, 40u,  50u,     60u,     70u,  80u};
            radix_sort_by_key(MutArrayRef<f64>(kd, 8u), MutArrayRef<u32>(vd, 8u), true, RadixNanOrder::Auto);
            TEST_CHECK(bit_cast<u64>(kd[0]) == bit_cast<u64>(nan_neg)  && vd[0] == 10u);
            TEST_CHECK(bit_cast<u64>(kd[1]) == bit_cast<u64>(nan_pos)  && vd[1] == 60u);
            TEST_CHECK(kd[2] == inf_pos && vd[2] == 50u);
            TEST_CHECK(kd[3] == 5.0     && vd[3] == 30u);
            TEST_CHECK(bit_cast<u64>(kd[4]) == bit_cast<u64>(pos_zero) && vd[4] == 20u);
            TEST_CHECK(bit_cast<u64>(kd[5]) == bit_cast<u64>(neg_zero) && vd[5] == 40u);
            TEST_CHECK(kd[6] == -3.0    && vd[6] == 70u);
            TEST_CHECK(kd[7] == inf_neg && vd[7] == 80u);
        }

        // 5. Large parallel radix_sort_by_key stability check (90,000 duplicate keys)
        {
            const usize n = 90000u;
            Array<i32> keys(n);
            Array<u32> idx(n);
            for (usize i = 0; i < n; ++i) {
                keys[i] = as<i32>((i * 7919u) % 64u) - 32;
                idx[i] = as<u32>(i);
            }
            radix_sort_by_key(keys.as_mut_ref(), idx.as_mut_ref(), false);
            bool stable_ok = true;
            for (usize i = 1u; i < n; ++i) {
                if (keys[i] < keys[i - 1u]) { stable_ok = false; break; }
                if (keys[i] == keys[i - 1u] && idx[i] <= idx[i - 1u]) { stable_ok = false; break; }
            }
            TEST_CHECK(stable_ok);
        }

        // 6. Large (>= 65536) special-float value & key-value paths with NaNFirst / NaNLast
        {
            const usize n = 75000u;
            Array<f64> sf(n);
            for (usize i = 0; i < n; ++i) {
                if (i % 997u == 0u) sf[i] = Limits<f64>::quiet_nan();
                else if (i % 503u == 0u) sf[i] = -0.0;
                else if (i % 509u == 0u) sf[i] = +0.0;
                else sf[i] = as<f64>(as<i64>(i % 1000u) - 500LL);
            }
            radix_sort(sf, false, RadixNanOrder::First);
            TEST_CHECK(is_nan(sf[0]));
            TEST_CHECK(!is_nan(sf[n - 1u]) && sf[n - 1u] == 499.0);

            radix_sort(sf, true, RadixNanOrder::Last);
            TEST_CHECK(!is_nan(sf[0]) && sf[0] == 499.0);
            TEST_CHECK(is_nan(sf[n - 1u]));
        }
    }

    // GSL lifetime annotation macros (KEEL_LIFETIME_POINTER / KEEL_LIFETIME_OWNER)
    {
        struct KEEL_LIFETIME_OWNER CustomOwner {
            i32 val{42};
        };
        struct KEEL_LIFETIME_POINTER CustomView {
            const i32* ptr{nullptr};
            constexpr explicit CustomView(const CustomOwner& o KEEL_LIFETIMEBOUND) noexcept : ptr(&o.val) {}
        };
        CustomOwner owner{};
        CustomView view(owner);
        TEST_CHECK(view.ptr != nullptr && *view.ptr == 42);
    }

    // TypeIdentity, IndexLike, and unified keel/sink.h (ValueSink, StringSink, ListSink, StringListSink)
    {
        enum class TabId : u8 { General = 0, Audio = 1, Network = 2 };
        static_assert(IndexLike<i32> && IndexLike<usize> && IndexLike<TabId>);
        static_assert(!IndexLike<bool> && !IndexLike<f32>);
        static_assert(to_index(TabId::Network) == 2u);
        static_assert(from_index<TabId>(1) == TabId::Audio);
        static_assert(from_index<i32>(3u) == 3);

        auto add_typed = []<typename T>(T a, TypeIdentity<T> b) constexpr noexcept -> T { return a + b; };
        static_assert(add_typed(1.5f, 2) == 3.5f);

        // ValueSink<T>
        i32 count = 10;
        ValueSink<i32> vs_null = nullptr;
        ValueSink<i32> vs = count;
        TEST_CHECK(!vs_null.valid() && vs_null == nullptr && vs_null.value_or(7) == 7);
        TEST_CHECK(vs.valid() && vs != nullptr && *vs == 10);
        vs.set(25);
        TEST_CHECK(count == 25);

        // Implicit StringSink + try_assign
        FixedString<8> short_str("hi");
        StringSink ss = short_str;
        TEST_CHECK(ss.valid() && ss != nullptr && ss.max_size() == 7u);
        TEST_CHECK(!ss.try_assign("0123456789"));
        TEST_CHECK(ss.as_ref() == "hi");
        TEST_CHECK(ss.try_assign("hello"));
        TEST_CHECK(short_str.as_ref() == "hello");

        // ListSink<T> / IndexListSink across Array, SmallArray, FixedArray
        FixedArray<usize, 3> fx_idx;
        IndexListSink ls = fx_idx;
        TEST_CHECK(ls.valid() && ls.empty() && ls.max_size() == 3u);
        TEST_CHECK(ls.try_push_back(10u));
        TEST_CHECK(ls.try_push_back(20u));
        TEST_CHECK(ls.try_push_back(30u));
        TEST_CHECK(!ls.try_push_back(40u));
        ls.erase_at(1u);
        TEST_CHECK(ls.size() == 2u && ls[0] == 10u && ls[1] == 30u);

        // StringListSink + range-for iterator
        SmallArray<SmallString<16>, 4> tags;
        StringListSink sls = tags;
        TEST_CHECK(sls.valid() && sls.empty());
        sls.push_back("alpha");
        sls.push_back("beta");
        sls.push_back("gamma");
        sls.erase_at(1u);
        TEST_CHECK(sls.size() == 2u && sls[0] == "alpha" && sls[1] == "gamma");
        usize total_chars = 0u;
        for (StringRef t : sls) {
            total_chars += t.size();
        }
        TEST_CHECK(total_chars == 10u);
        TEST_CHECK((sls.end() - sls.begin()) == 2);
        TEST_CHECK((sls.begin() + 1) < sls.end());
        TEST_CHECK(sls.begin()[1] == "gamma");

        // Move-only ListSink<UniquePtr<i32>>
        Array<UniquePtr<i32>> ptrs;
        ListSink<UniquePtr<i32>> move_sink = ptrs;
        move_sink.push_back(make_unique<i32>(11));
        move_sink.push_back(make_unique<i32>(22));
        move_sink.erase_at(0u);
        TEST_CHECK(move_sink.size() == 1u && *move_sink[0] == 22);
    }

    // Saturating scalar arithmetic (keel::sat_add/sub/mul/div_round/neg/abs)
    {
        static_assert(sat_add(as<i8>(120), as<i8>(20)) == Limits<i8>::kMax);
        static_assert(sat_add(as<i8>(-120), as<i8>(-20)) == Limits<i8>::kMin);
        static_assert(sat_sub(as<u8>(3), as<u8>(10)) == as<u8>(0));
        static_assert(sat_mul(as<i32>(100000), as<i32>(100000)) == Limits<i32>::kMax);
        static_assert(sat_div_round(as<i8>(3), as<i8>(2)) == as<i8>(2));
        static_assert(sat_div_round(as<i8>(-3), as<i8>(2)) == as<i8>(-2));
        static_assert(sat_neg(Limits<i8>::kMin) == Limits<i8>::kMax);
        static_assert(sat_abs(Limits<i8>::kMin) == Limits<i8>::kMax);

        TEST_CHECK(sat_add(Limits<i64>::kMax, i64{1}) == Limits<i64>::kMax);
        TEST_CHECK(sat_add(Limits<i64>::kMin, i64{-1}) == Limits<i64>::kMin);
        TEST_CHECK(sat_sub(Limits<i64>::kMin, i64{1}) == Limits<i64>::kMin);
        TEST_CHECK(sat_sub(Limits<i64>::kMax, i64{-1}) == Limits<i64>::kMax);
        // > 2^53 exact 64-bit multiply (no f64 precision loss)
        TEST_CHECK(sat_mul(i64{1000000007LL}, i64{1000000009LL}) == i64{1000000016000000063LL});
        TEST_CHECK(sat_mul(Limits<i64>::kMax, i64{2}) == Limits<i64>::kMax);
        TEST_CHECK(sat_mul(Limits<i64>::kMax, i64{-2}) == Limits<i64>::kMin);
        TEST_CHECK(sat_mul(Limits<i64>::kMin, i64{-1}) == Limits<i64>::kMax);
        TEST_CHECK(sat_mul(Limits<u64>::kMax, u64{2}) == Limits<u64>::kMax);
        TEST_CHECK(sat_mul(u64{1000000007ULL}, u64{1000000009ULL}) == u64{1000000016000000063ULL});

        // Exact 64-bit rounding division + divide-by-zero + kMin / -1
        TEST_CHECK(sat_div_round(i64{9007199254740995LL}, i64{2}) == i64{4503599627370498LL});
        TEST_CHECK(sat_div_round(Limits<i64>::kMin, i64{-1}) == Limits<i64>::kMax);
        TEST_CHECK(sat_div_round(i64{0}, i64{0}) == i64{0});
        TEST_CHECK(sat_div_round(i64{5}, i64{0}) == Limits<i64>::kMax);
        TEST_CHECK(sat_div_round(i64{-5}, i64{0}) == Limits<i64>::kMin);
        TEST_CHECK(sat_div_round(u64{5}, u64{0}) == Limits<u64>::kMax);
        TEST_CHECK(sat_div_round(u64{0}, u64{0}) == u64{0});

        TEST_CHECK(sat_neg(u8{42}) == u8{0});
        TEST_CHECK(sat_abs(Limits<i64>::kMin) == Limits<i64>::kMax);
        TEST_CHECK(sat_abs(-2.5) == 2.5);
        TEST_CHECK(sat_add(1.5f, 2.5f) == 4.0f);
    }

    // POD byte-tensor layout primitives (keel::transpose_bytes_2d, permute_bytes_nd, flip_bytes_bno)
    {
        // 2-D transpose (3 x 4 -> 4 x 3, col-major u32)
        u32 src2d[12];
        u32 dst2d[12]{};
        for (usize idx = 0u; idx < 12u; ++idx) {
            src2d[idx] = as<u32>(idx + 1u);
        }
        transpose_bytes_2d(src2d, dst2d, 3u, 4u, sizeof(u32));
        for (usize c = 0u; c < 4u; ++c) {
            for (usize r = 0u; r < 3u; ++r) {
                TEST_CHECK(dst2d[r * 4u + c] == src2d[c * 3u + r]);
            }
        }

        // Generic odd-width transpose (elem_size = 3 bytes)
        u8 src3b[6 * 3]{};
        u8 dst3b[6 * 3]{};
        for (usize idx = 0u; idx < 6u; ++idx) {
            src3b[idx * 3u + 0u] = as<u8>(idx + 1u);
            src3b[idx * 3u + 1u] = as<u8>(idx + 11u);
            src3b[idx * 3u + 2u] = as<u8>(idx + 21u);
        }
        transpose_bytes_2d(src3b, dst3b, 2u, 3u, 3u);
        for (usize c = 0u; c < 3u; ++c) {
            for (usize r = 0u; r < 2u; ++r) {
                const usize si = (c * 2u + r) * 3u;
                const usize di = (r * 3u + c) * 3u;
                TEST_CHECK(dst3b[di] == src3b[si] && dst3b[di + 1u] == src3b[si + 1u] && dst3b[di + 2u] == src3b[si + 2u]);
            }
        }

        // 3-D permute ([2 x 3 x 4] with [2, 0, 1] -> [4 x 2 x 3])
        u64 src3d[24];
        u64 dst3d[24]{};
        for (usize i = 0u; i < 24u; ++i) {
            src3d[i] = as<u64>(i * 10u + 7u);
        }
        const usize dims3d[3] = {2u, 3u, 4u};
        const usize perm3d[3] = {2u, 0u, 1u};
        permute_bytes_nd(src3d, dst3d, ArrayRef<usize>(dims3d, 3u), ArrayRef<usize>(perm3d, 3u), sizeof(u64));
        for (usize j = 0u; j < 3u; ++j) {
            for (usize i = 0u; i < 2u; ++i) {
                for (usize k = 0u; k < 4u; ++k) {
                    const usize out_idx = (j * 2u + i) * 4u + k;
                    const usize in_idx = (k * 3u + j) * 2u + i;
                    TEST_CHECK(dst3d[out_idx] == src3d[in_idx]);
                }
            }
        }

        // BNO flip: (B=2, N=3, O=2)
        u32 fsrc[12];
        u32 fdst[12]{};
        for (usize i = 0u; i < 12u; ++i) {
            fsrc[i] = as<u32>(i + 100u);
        }
        flip_bytes_bno(fsrc, fdst, 2u, 3u, 2u, sizeof(u32));
        for (usize o = 0u; o < 2u; ++o) {
            for (usize n = 0u; n < 3u; ++n) {
                for (usize b = 0u; b < 2u; ++b) {
                    TEST_CHECK(fdst[(o * 3u + n) * 2u + b] == fsrc[(o * 3u + (2u - n)) * 2u + b]);
                }
            }
        }

        // BNO concat: (B=2, N_dst=5, O=2) from slices N_src=2 at offset 1 and N_src=1 at offset 4
        u32 csrc_a[8];
        u32 csrc_b[4];
        u32 cdst[20]{};
        for (usize i = 0u; i < 8u; ++i) {
            csrc_a[i] = as<u32>(i + 1u);
        }
        for (usize i = 0u; i < 4u; ++i) {
            csrc_b[i] = as<u32>(i + 50u);
        }
        concat_bytes_bno(csrc_a, cdst, 2u, 2u, 5u, 2u, 1u, sizeof(u32));
        concat_bytes_bno(csrc_b, cdst, 2u, 1u, 5u, 2u, 4u, sizeof(u32));
        for (usize o = 0u; o < 2u; ++o) {
            for (usize b = 0u; b < 2u; ++b) {
                TEST_CHECK(cdst[(o * 5u + 0u) * 2u + b] == 0u);
                TEST_CHECK(cdst[(o * 5u + 1u) * 2u + b] == csrc_a[(o * 2u + 0u) * 2u + b]);
                TEST_CHECK(cdst[(o * 5u + 2u) * 2u + b] == csrc_a[(o * 2u + 1u) * 2u + b]);
                TEST_CHECK(cdst[(o * 5u + 3u) * 2u + b] == 0u);
                TEST_CHECK(cdst[(o * 5u + 4u) * 2u + b] == csrc_b[(o * 1u + 0u) * 2u + b]);
            }
        }
    }

    // Calendar math, formatting, and parsing (keel/calendar.h)
    {
        static_assert(is_leap_year(2000));
        static_assert(!is_leap_year(1900));
        static_assert(is_leap_year(2024));
        static_assert(!is_leap_year(2023));
        static_assert(is_leap_year(0));
        static_assert(is_leap_year(-400));
        static_assert(!is_leap_year(-100));

        static_assert(days_in_month(2024, 2) == 29);
        static_assert(days_in_month(2023, 2) == 28);
        static_assert(days_in_month(2023, 14) == 29); // Feb 2024
        static_assert(days_in_month(2024, 0) == 31);  // Dec 2023

        static_assert(days_from_civil(1970, 1, 1) == 0);
        static_assert(days_from_civil(0, 1, 1) == -719528);
        static_assert(days_from_civil(2024, 13, 1) == days_from_civil(2025, 1, 1));
        static_assert(days_from_civil(2024, 0, 15) == days_from_civil(2023, 12, 15));
        static_assert(day_of_week_sun0(0) == 4);        // 1970-01-01 Thursday
        static_assert(day_of_week_sun0(-719528) == 6);  // 0000-01-01 Saturday
        static_assert(day_of_year(2024, 1, 1) == 1);
        static_assert(day_of_year(2024, 12, 31) == 366);
        static_assert(day_of_year(2023, 12, 31) == 365);

        i64 cy = 0;
        i32 cm = 0;
        i32 cd = 0;
        civil_from_days(0, cy, cm, cd);
        TEST_CHECK(cy == 1970 && cm == 1 && cd == 1);
        civil_from_days(-719528, cy, cm, cd);
        TEST_CHECK(cy == 0 && cm == 1 && cd == 1);
        const i64 d2026 = days_from_civil(2026, 4, 15);
        civil_from_days(d2026, cy, cm, cd);
        TEST_CHECK(cy == 2026 && cm == 4 && cd == 15);
        TEST_CHECK(day_of_week_sun0(days_from_civil(2026, 4, 12)) == 0);

        // Week of year: US (Sunday start) and ISO (Monday start + 4-day rule)
        TEST_CHECK(week_of_year(2024, 1, 1, 1, false) == 1);
        TEST_CHECK(week_of_year(2024, 1, 7, 1, false) == 2);
        TEST_CHECK(week_of_year(2023, 1, 1, 2, true) == 52);
        TEST_CHECK(week_of_year(2024, 1, 1, 2, true) == 1);
        TEST_CHECK(week_of_year(2021, 1, 1, 2, true) == 53);
        TEST_CHECK(week_of_year(2026, 1, 1, 2, true) == 1);

        // calendar_add_months with day clamping
        calendar_add_months(2024, 1, 31, 1, cy, cm, cd);
        TEST_CHECK(cy == 2024 && cm == 2 && cd == 29);
        calendar_add_months(2023, 1, 31, 1, cy, cm, cd);
        TEST_CHECK(cy == 2023 && cm == 2 && cd == 28);
        calendar_add_months(2024, 3, 31, -1, cy, cm, cd);
        TEST_CHECK(cy == 2024 && cm == 2 && cd == 29);
        calendar_add_months(2024, 11, 15, 3, cy, cm, cd);
        TEST_CHECK(cy == 2025 && cm == 2 && cd == 15);

        // compose_serial_day / decompose_serial_day
        TEST_CHECK(compose_serial_day(0.0, 1.0, 1.0) == 1.0);
        TEST_CHECK(compose_serial_day(1970.0, 1.0, 1.0) == kSerialDayUnixEpoch);
        TEST_CHECK(is_nan(compose_serial_day(kNaN, 1.0, 1.0)));

        const f64 ser = compose_serial_day(2026.0, 7.0, 19.0, 14.0, 35.0, 12.25);
        const CivilDateTime dec = decompose_serial_day(ser);
        TEST_CHECK(!dec.is_nat);
        TEST_CHECK(dec.year == 2026 && dec.month == 7 && dec.day == 19);
        TEST_CHECK(dec.hour == 14 && dec.minute == 35 && approx_eq(dec.second, 12.25, 1e-9));
        TEST_CHECK(decompose_serial_day(kNaN).is_nat);
        TEST_CHECK(decompose_serial_day(kInf).is_nat);

        // Lookup tables
        TEST_CHECK(month_name_short(1) == "Jan" && month_name_short(12) == "Dec");
        TEST_CHECK(month_name_short(0).empty() && month_name_short(13).empty());
        TEST_CHECK(month_name_long(2) == "February");
        TEST_CHECK(weekday_name_short(0) == "Sun" && weekday_name_long(4) == "Thursday");
        TEST_CHECK(weekday_name_short(7).empty());
        TEST_CHECK(legacy_dateform_pattern(29) == "yyyy-mm-dd");
        TEST_CHECK(legacy_dateform_pattern(31) == "yyyy-mm-dd HH:MM:SS");
        TEST_CHECK(legacy_dateform_pattern(32).empty());

        // format_legacy_datestr
        const CivilDateTime sample_dt{2026, 4, 15, 15, 7, 9.0, false};
        const CivilDateTime date_only{2026, 4, 15, 0, 0, 0.0, false};
        TEST_CHECK(format_legacy_datestr(date_only, "") == "15-Apr-2026");
        TEST_CHECK(format_legacy_datestr(sample_dt, "") == "15-Apr-2026 15:07:09");
        TEST_CHECK(format_legacy_datestr(sample_dt, "yyyy/mm/dd dddd mmmm QQ") == "2026/04/15 Wednesday April Q2");
        TEST_CHECK(format_legacy_datestr(sample_dt, "HH:MM:SS PM") == " 3:07:09 PM");
        TEST_CHECK(format_legacy_datestr(CivilDateTime{2026, 4, 15, 0, 5, 0.0, false}, "HH:MM AM") == "12:05 AM");
        TEST_CHECK(format_legacy_datestr(CivilDateTime{0, 1, 1, 0, 0, 0.0, true}, "") == "NaT");

        // format_iso_datetime
        const CivilDateTime iso_dt{2026, 7, 4, 9, 5, 12.345, false};
        TEST_CHECK(format_iso_datetime(date_only, "") == "15-Apr-2026");
        TEST_CHECK(format_iso_datetime(iso_dt, "") == "04-Jul-2026 09:05:12");
        TEST_CHECK(format_iso_datetime(iso_dt, "uuuu-MM-dd") == "2026-07-04");
        TEST_CHECK(format_iso_datetime(iso_dt, "yyyy-MM-dd HH:mm:ss") == "2026-07-04 09:05:12");
        TEST_CHECK(format_iso_datetime(iso_dt, "uu-QQQ-MMMM-dd HH:mm:ss.SSS") == "26-Q3-July-04 09:05:12.345");
        TEST_CHECK(format_iso_datetime(CivilDateTime{0, 1, 1, 0, 0, 0.0, true}, "") == "NaT");

        // parse_date_string
        const auto p1 = parse_date_string("2026-04-15 15:07:09");
        TEST_CHECK(p1.has_value() && p1->year == 2026 && p1->month == 4 && p1->day == 15 &&
                   p1->hour == 15 && p1->minute == 7 && approx_eq(p1->second, 9.0, 1e-12));
        const auto p2 = parse_date_string("2026-04-15T08:30:12.125");
        TEST_CHECK(p2.has_value() && p2->hour == 8 && p2->minute == 30 && approx_eq(p2->second, 12.125, 1e-12));
        const auto p3 = parse_date_string("15-February-2026");
        TEST_CHECK(p3.has_value() && p3->year == 2026 && p3->month == 2 && p3->day == 15);
        const auto p4 = parse_date_string("04/15/2026");
        TEST_CHECK(p4.has_value() && p4->year == 2026 && p4->month == 4 && p4->day == 15);
        const auto p5 = parse_date_string("95-03-08", "yy-mm-dd", 1900);
        TEST_CHECK(p5.has_value() && p5->year == 1995 && p5->month == 3 && p5->day == 8);
        TEST_CHECK(!parse_date_string("not-a-date").has_value());
        TEST_CHECK(!parse_date_string("2026-04-15", "dd/mm/yyyy").has_value());
    }

    // CachingAllocator & QuotaAllocator (keel/allocators.h)
    {
        CachingAllocator ca(default_allocator(), 1024u, 4096u);
        Allocator* cap = ca.allocator();

        // Small alloc bypasses pool
        void* s1 = cap->try_alloc_bytes(128u, kDefaultAlign);
        TEST_CHECK(s1 != nullptr);
        cap->free_bytes(s1, 128u, kDefaultAlign);
        TEST_CHECK(ca.cached_bytes() == 0u);

        // Large alloc gets cached on free and reused on next identical alloc
        void* b1 = cap->try_alloc_bytes(2048u, 16u);
        TEST_CHECK(b1 != nullptr);
        cap->free_bytes(b1, 2048u, 16u);
        TEST_CHECK(ca.cached_bytes() == 2048u);
        void* b2 = cap->try_alloc_bytes(2048u, 16u);
        TEST_CHECK(b2 == b1);
        TEST_CHECK(ca.cached_bytes() == 0u);

        // Excess beyond max_cached (4096) is freed directly upstream
        void* b3 = cap->try_alloc_bytes(2048u, 16u);
        void* b4 = cap->try_alloc_bytes(2048u, 16u);
        TEST_CHECK(b3 != nullptr && b4 != nullptr);
        cap->free_bytes(b2, 2048u, 16u);
        cap->free_bytes(b3, 2048u, 16u);
        TEST_CHECK(ca.cached_bytes() == 4096u);
        cap->free_bytes(b4, 2048u, 16u);
        TEST_CHECK(ca.cached_bytes() == 4096u);

        ca.release_cached();
        TEST_CHECK(ca.cached_bytes() == 0u);

        // default_caching_allocator()
        Allocator* dca = default_caching_allocator();
        TEST_CHECK(dca != nullptr);
        void* dp = dca->try_alloc_bytes(4096u, 32u);
        TEST_CHECK(dp != nullptr);
        dca->free_bytes(dp, 4096u, 32u);

        // QuotaAllocator: hard limit + realloc + outliving owner
        QuotaAllocator* qa = QuotaAllocator::create(default_allocator());
        TEST_CHECK(qa != nullptr);
        qa->set_max_bytes(1024u);
        TEST_CHECK(qa->max_bytes() == 1024u);
        Allocator* qap = qa->allocator();

        void* q1 = qap->try_alloc_bytes(600u, 8u);
        TEST_CHECK(q1 != nullptr && qa->used_bytes() == 600u);
        TEST_CHECK(qap->try_alloc_bytes(500u, 8u) == nullptr);
        TEST_CHECK(qa->used_bytes() == 600u);

        void* q2 = qap->try_realloc_bytes(q1, 600u, 900u, 8u);
        TEST_CHECK(q2 != nullptr && qa->used_bytes() == 900u);
        TEST_CHECK(qap->try_realloc_bytes(q2, 900u, 1200u, 8u) == nullptr);
        TEST_CHECK(qa->used_bytes() == 900u);
        void* q3 = qap->try_realloc_bytes(q2, 900u, 400u, 8u);
        TEST_CHECK(q3 != nullptr && qa->used_bytes() == 400u);

        // Owner releases while q3 is still live; qa remains alive until q3 is freed
        qa->release_owner();
        TEST_CHECK(qa->active_refs() == 1u);
        qap->free_bytes(q3, 400u, 8u);
    }

    // fs_weakly_canonical & fs_is_strict_subpath (keel/fs.h)
    {
        auto tmp_res = fs_create_temp_dir("keel_subpath_");
        TEST_CHECK(tmp_res.is_ok());
        if (tmp_res.is_ok()) {
            const String& root = tmp_res.value();
            const String sub = path_join(root.as_ref(), "sub_a");
            TEST_CHECK(fs_create_dir(sub.as_ref()).is_ok());

            const String non_exist_raw = path_join(sub.as_ref(), "x/../y/z.txt");
            auto wc_res = fs_weakly_canonical(non_exist_raw.as_ref());
            TEST_CHECK(wc_res.is_ok());
            const String expected_sub = path_join(sub.as_ref(), "y/z.txt");
            auto wc_sub_res = fs_weakly_canonical(expected_sub.as_ref());
            TEST_CHECK(wc_sub_res.is_ok() && wc_res.value() == wc_sub_res.value());

            TEST_CHECK(fs_weakly_canonical("").is_err());

            TEST_CHECK(fs_is_strict_subpath(root.as_ref(), sub.as_ref()));
            TEST_CHECK(fs_is_strict_subpath(root.as_ref(), non_exist_raw.as_ref()));
            TEST_CHECK(!fs_is_strict_subpath(root.as_ref(), root.as_ref()));
            TEST_CHECK(!fs_is_strict_subpath(sub.as_ref(), root.as_ref()));

            // Sibling prefix trap: "<root>/sub_a" vs "<root>/sub_ab"
            const String sibling = path_join(root.as_ref(), "sub_ab");
            TEST_CHECK(!fs_is_strict_subpath(sub.as_ref(), sibling.as_ref()));

            // fs_same_file: relative `..`, slash normalization, distinct files, missing paths, and NTFS Unicode case
            const String file_a = path_join(sub.as_ref(), "Тест_Сигнал.m");
            const String file_b = path_join(sub.as_ref(), "other_file.m");
            TEST_CHECK(fs_write_text(file_a.as_ref(), "x = 1;\n").is_ok());
            TEST_CHECK(fs_write_text(file_b.as_ref(), "x = 2;\n").is_ok());

            const String rel_via_dotdot = path_join(sub.as_ref(), "../sub_a/Тест_Сигнал.m");
            TEST_CHECK(fs_same_file(file_a.as_ref(), file_a.as_ref()));
            TEST_CHECK(fs_same_file(file_a.as_ref(), rel_via_dotdot.as_ref()));
            TEST_CHECK(!fs_same_file(file_a.as_ref(), file_b.as_ref()));
            TEST_CHECK(!fs_same_file(file_a.as_ref(), non_exist_raw.as_ref()));
            TEST_CHECK(!fs_same_file("", file_a.as_ref()));
#if defined(_WIN32)
            // NTFS Unicode case-insensitivity (`ТЕСТ_СИГНАЛ.M` == `Тест_Сигнал.m`) resolved directly by OS FILE_ID_INFO
            const String file_a_upper = path_join(sub.as_ref(), "ТЕСТ_СИГНАЛ.M");
            TEST_CHECK(fs_same_file(file_a.as_ref(), file_a_upper.as_ref()));
#endif

            keel::discard(fs_remove_all(root.as_ref()));
        }
    }

    // rat_approx, rat_cf_string, rats_format_value (keel/math.h)
    {
        const RatApprox r_half = rat_approx(0.5);
        TEST_CHECK(r_half.num == 1 && r_half.den == 2 && r_half.count == 2);
        TEST_CHECK(rat_cf_string(r_half) == "1 + 1/(-2)");

        const RatApprox r_int = rat_approx(3.0);
        TEST_CHECK(r_int.num == 3 && r_int.den == 1 && r_int.count == 1);
        TEST_CHECK(rat_cf_string(r_int) == "3");

        const RatApprox r_zero = rat_approx(0.0);
        TEST_CHECK(r_zero.num == 0 && r_zero.den == 1);
        TEST_CHECK(rat_cf_string(r_zero) == "0");

        const RatApprox r_neg = rat_approx(-0.25);
        TEST_CHECK(r_neg.num == -1 && r_neg.den == 4);

        const RatApprox r_pi = rat_approx(kPi);
        TEST_CHECK(r_pi.num == 355 && r_pi.den == 113);

        const RatApprox r_nan = rat_approx(kNaN);
        TEST_CHECK(r_nan.num == 0 && r_nan.den == 0 && r_nan.count == 0);

        TEST_CHECK(rats_format_value(0.5) == "      1/2     ");
        TEST_CHECK(rats_format_value(0.5).size() == 14u);
        TEST_CHECK(rats_format_value(3.0) == "             3");
        TEST_CHECK(rats_format_value(kNaN) == "           NaN");
        TEST_CHECK(rats_format_value(kInf) == "           Inf");
        TEST_CHECK(rats_format_value(-kInf) == "          -Inf");
    }

    // RoundTieMode, nthroot_odd_checked, complex branch-cut helpers
    {
        TEST_CHECK(round_tie(2.5, RoundTieMode::FromZero) == 3.0);
        TEST_CHECK(round_tie(2.5, RoundTieMode::Even) == 2.0);
        TEST_CHECK(round_tie(3.5, RoundTieMode::Even) == 4.0);
        TEST_CHECK(round_tie(-2.5, RoundTieMode::ToZero) == -2.0);
        TEST_CHECK(round_tie(-2.5, RoundTieMode::PlusInf) == -2.0);
        TEST_CHECK(round_tie(2.5, RoundTieMode::MinusInf) == 2.0);
        TEST_CHECK(round_digits_tie(1234.5, 2, true, RoundTieMode::Even) == 1200.0);
        TEST_CHECK(round_digits_tie(1.25, 1, false, RoundTieMode::Even) == 1.2);

        f64 nr = 0.0;
        TEST_CHECK(nthroot_odd_checked(-8.0, 3.0, nr) && approx_eq(nr, -2.0, 1e-12));
        TEST_CHECK(!nthroot_odd_checked(-8.0, 2.0, nr));

        const c64 s_neg = sqrt_real_to_complex(-4.0);
        TEST_CHECK(approx_eq(s_neg.re, 0.0, 1e-12) && approx_eq(s_neg.im, 2.0, 1e-12));
        const c64 l_neg = log_real_to_complex(-1.0);
        TEST_CHECK(approx_eq(l_neg.re, 0.0, 1e-12) && approx_eq(l_neg.im, kPi, 1e-12));
        const c64 sp_z = sinpi(c64(0.5, 0.0));
        TEST_CHECK(approx_eq(sp_z.re, 1.0, 1e-12) && approx_eq(sp_z.im, 0.0, 1e-12));
        const c64 at_z = atan_branch(c64(0.0, 2.0));
        TEST_CHECK(approx_eq(at_z.re, -kHalfPi, 1e-12) && approx_eq(at_z.im, keel::atanh(0.5), 1e-12));
    }

    // keel::unused, keel::discard, and disabled-assert variable suppression
    {
        const auto check_unused_constexpr = []() constexpr -> i32 {
            const i32 a = 1;
            const f64 b = 2.5;
            keel::unused();
            keel::unused(a, b, 42);
            return a;
        };
        static_assert(check_unused_constexpr() == 1);

        const auto nodiscard_fn = []() constexpr -> i32 { return 7; };
        constexpr i32 discarded_val = (keel::discard(nodiscard_fn()), 7);
        static_assert(discarded_val == 7);

        volatile i32 vol = 9;
        const i32 cval = 11;
        i32 arr[2] = {1, 2};
        auto up = make_unique<i32>(42);
        TEST_CHECK(static_cast<bool>(up));
        keel::unused(vol, cval, arr, keel::move(up), 99);

        [[nodiscard]] auto make_result = []() -> Result<i32> { return 123; };
        keel::discard(make_result());
        keel::discard(Error::ok());
        keel::discard(nodiscard_fn());

        auto void_fn = []() noexcept {};
        const auto can_discard_call = []<class F>(F&&) consteval -> bool {
            return requires(F& f) { keel::discard(f()); };
        };
        static_assert(can_discard_call(nodiscard_fn));
        static_assert(!can_discard_call(void_fn));

        const i32 assert_only_var = 55;
        KEEL_ASSERT(assert_only_var == 55);
        KEEL_DEBUG_ASSERT(assert_only_var > 0);
        KEEL_BOUNDS_ASSERT(assert_only_var < 100);
        TEST_CHECK(true);
    }

    // Production Memory Diagnostics Suite: StackTrace, Telemetry, NoAllocScope, DebugAllocator,
    // LeakCheckScope, GuardPageAllocator, and Sampled GWP-ASan
    {
        struct CapturedViolations {
            u32 count = 0;
            MemoryViolation last{};
            MemoryViolationKind kinds[16]{};

            void reset() noexcept {
                count = 0;
                last = MemoryViolation{};
            }
        };

        CapturedViolations cap{};
        const auto handler = +[](const MemoryViolation& v, void* ud) noexcept -> bool {
            auto* c = static_cast<CapturedViolations*>(ud);
            if (c->count < 16u) {
                c->kinds[c->count] = v.kind;
            }
            ++c->count;
            c->last = v;
            return true; // handled in test without aborting
        };
        set_memory_violation_handler(handler, &cap);

        // 1. Callstack capture & lazy symbolication
        {
            const StackTrace st = capture_stack_trace(0u);
#if !defined(__EMSCRIPTEN__)
            TEST_CHECK(!st.empty() && st.count >= 1u);
            String formatted(system_allocator());
            format_stack_trace(formatted, st.as_ref());
            TEST_CHECK(!formatted.empty() && formatted.as_ref().contains("#0 "));
#endif
        }

        // 2. Arena payload & virtual memory commit/decommit telemetry
        {
            // OS commit/decommit page counters are always active even in `Off` mode
            const MemoryStats off_base = memory_stats();
            {
                Arena off_arena(usize{256} * 1024u, system_allocator());
                TEST_CHECK(off_arena.alloc(4096u, 16u) != nullptr);
                TEST_CHECK(memory_stats().arena_committed_bytes > off_base.arena_committed_bytes);
            }
            TEST_CHECK(memory_stats().arena_committed_bytes == off_base.arena_committed_bytes);

            // Byte-level `arena_live_bytes` & `arena_peak_bytes` telemetry in `Telemetry`+ modes
            const MemoryDiagMode prev_mode = memory_diagnostics_mode();
            MemoryDiagConfig tel_cfg{};
            tel_cfg.mode = MemoryDiagMode::Telemetry;
            configure_memory_diagnostics(tel_cfg);

            const MemoryStats base_st = memory_stats();
            {
                Arena tracked_arena(usize{256} * 1024u, system_allocator());
                void* ablk = tracked_arena.alloc(4096u, 16u);
                TEST_CHECK(ablk != nullptr);
                {
                    ArenaTemp tmp = tracked_arena.begin_temp();
                    void* tmp_blk = tmp.arena().alloc(8192u, 16u);
                    TEST_CHECK(tmp_blk != nullptr);
                    const MemoryStats peak_mid = memory_stats();
                    TEST_CHECK(peak_mid.arena_live_bytes >= base_st.arena_live_bytes + 12288ULL);
                }
                const MemoryStats mid = memory_stats();
                TEST_CHECK(mid.arena_live_bytes == base_st.arena_live_bytes + 4096ULL);
                TEST_CHECK(mid.arena_peak_bytes >= base_st.arena_live_bytes + 12288ULL);
                TEST_CHECK(mid.arena_committed_bytes > base_st.arena_committed_bytes);
                TEST_CHECK(mid.arena_peak_committed_bytes >= mid.arena_committed_bytes);
            }
            const MemoryStats after_st = memory_stats();
            TEST_CHECK(after_st.arena_live_bytes == base_st.arena_live_bytes);
            TEST_CHECK(after_st.arena_committed_bytes == base_st.arena_committed_bytes);

            MemoryDiagConfig restore_cfg{};
            restore_cfg.mode = prev_mode;
            configure_memory_diagnostics(restore_cfg);
        }

        // 3. NoAllocScope catches heap allocations even in default Off mode
        {
            cap.reset();
            TEST_CHECK(!NoAllocScope::is_active());
            {
                NoAllocScope rt_guard;
                TEST_CHECK(NoAllocScope::is_active());
                Array<u64> sneaky;
                sneaky.reserve(8u);
                TEST_CHECK(rt_guard.violations() == 1u);
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::NoAllocViolation);
            }
            TEST_CHECK(!NoAllocScope::is_active());
        }

        // 4. DebugAllocator: SIMD alignment, 0xCD/0xDD poison, Underflow, Overflow, Size/Align mismatch,
        //    DoubleFree (in-quarantine & post-eviction), InvalidFree, WriteAfterFree, Leaks & IgnoreLeaksScope
        {
            DebugAllocator dbg(system_allocator(), 64u * 1024u, true);
            Allocator* da = dbg.allocator();

            // 4a. Arbitrary SIMD alignment (64 B & 256 B) + 0xCD uninitialized poison
            auto* simd64 = static_cast<u8*>(da->try_alloc_bytes(128u, 64u));
            auto* simd256 = static_cast<u8*>(da->try_alloc_bytes(80u, 256u));
            TEST_CHECK(simd64 != nullptr && (reinterpret_cast<usize>(simd64) & 63u) == 0u);
            TEST_CHECK(simd256 != nullptr && (reinterpret_cast<usize>(simd256) & 255u) == 0u);
            TEST_CHECK(simd64[0] == 0xCDu && simd64[127] == 0xCDu);
            TEST_CHECK(dbg.live_blocks() == 2ULL && dbg.live_bytes() == 208ULL);
            TEST_CHECK(dbg.validate());
            da->free_bytes(simd64, 128u, 64u);
            da->free_bytes(simd256, 80u, 256u);
            TEST_CHECK(dbg.live_blocks() == 0ULL && dbg.live_bytes() == 0ULL);

            // 4b. InvalidFree on stack pointer (must NEVER segfault)
            cap.reset();
            u64 stack_var = 123ULL;
            da->free_bytes(&stack_var, sizeof(stack_var), alignof(u64));
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::InvalidFree &&
                       cap.last.address == &stack_var);

            // 4c. SizeMismatch & AlignMismatch
            cap.reset();
            void* mm_blk = da->try_alloc_bytes(48u, 32u);
            TEST_CHECK(mm_blk != nullptr);
            da->free_bytes(mm_blk, 64u, 16u);
            TEST_CHECK(cap.count == 2u &&
                       cap.kinds[0] == MemoryViolationKind::SizeMismatch &&
                       cap.kinds[1] == MemoryViolationKind::AlignMismatch &&
                       cap.last.expected_size == 48u && cap.last.expected_align == 32u);

            // 4d. DoubleFree while quarantined AND after quarantine eviction
            cap.reset();
            void* df_blk = da->try_alloc_bytes(32u, 16u);
            da->free_bytes(df_blk, 32u, 16u);
            TEST_CHECK(cap.count == 0u);
            da->free_bytes(df_blk, 32u, 16u);
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::DoubleFree);

            dbg.purge_quarantine();
            cap.reset();
            da->free_bytes(df_blk, 32u, 16u);
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::DoubleFree);

        const auto opaque_byte_at = [](void* base_ptr, isize byte_off) noexcept -> u8* {
            volatile usize raw_addr = reinterpret_cast<usize>(base_ptr);
            const usize addr = as<usize>(as<isize>(raw_addr) + byte_off);
            return reinterpret_cast<u8*>(addr);
        };

            // 4e. BufferOverflow (1-byte past end) + formatted violation output
            cap.reset();
            auto* ovf = static_cast<u8*>(da->try_alloc_bytes(25u, 16u));
            u8* ovf_tail = opaque_byte_at(ovf, 25);
            const u8 saved_tail = *ovf_tail;
            *ovf_tail = as<u8>(saved_tail ^ 0xFFu);
            TEST_CHECK(!dbg.validate());
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferOverflow &&
                       cap.last.fault_offset == 25);
            String v_text(system_allocator());
            format_memory_violation(v_text, cap.last);
            TEST_CHECK(v_text.as_ref().contains("BufferOverflow") && v_text.as_ref().contains("25 B"));
            *ovf_tail = saved_tail;
            TEST_CHECK(dbg.validate());
            da->free_bytes(ovf, 25u, 16u);

            // 4f. BufferUnderflow (1-byte before start)
            cap.reset();
            auto* udf = static_cast<u8*>(da->try_alloc_bytes(24u, 16u));
            u8* udf_head = opaque_byte_at(udf, -1);
            const u8 saved_head = *udf_head;
            *udf_head = as<u8>(saved_head ^ 0xFFu);
            TEST_CHECK(!dbg.validate());
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferUnderflow);
            *udf_head = saved_head;
            da->free_bytes(udf, 24u, 16u);

            // 4g. WriteAfterFree detected in quarantine
            cap.reset();
            auto* waf = static_cast<u8*>(da->try_alloc_bytes(40u, 16u));
            u8* waf_slot = opaque_byte_at(waf, 7);
            da->free_bytes(waf, 40u, 16u);
            TEST_CHECK(*waf_slot == 0xDDu);
            *waf_slot = 0x99u;
            TEST_CHECK(!dbg.validate());
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::WriteAfterFree &&
                       cap.last.fault_offset == 7);
            *waf_slot = 0xDDu;
            dbg.purge_quarantine();

            // 4h. Leak detection & IgnoreLeaksScope
            const u64 mark_id = dbg.current_alloc_id();
            void* ignored_blk = nullptr;
            {
                IgnoreLeaksScope ign;
                ignored_blk = da->try_alloc_bytes(64u, 16u);
            }
            void* leaked_blk = da->try_alloc_bytes(96u, 16u);
            String leak_str(system_allocator());
            TEST_CHECK(dbg.report_leaks(leak_str, mark_id) == 1u);
            TEST_CHECK(leak_str.as_ref().contains("96 B") && leak_str.as_ref().contains("[LEAK]"));
            da->free_bytes(leaked_blk, 96u, 16u);
            da->free_bytes(ignored_blk, 64u, 16u);
            TEST_CHECK(dbg.report_leaks({}, mark_id) == 0u);

            // 4i. Tombstone compaction under high alloc/free churn (DebugAllocator + MemoryTagScope)
            {
                MemoryTagScope churn_tag("Test/TombstoneChurn");
                Allocator* sys = system_allocator();
                for (u32 it = 0u; it < 20000u; ++it) {
                    void* p = da->try_alloc_bytes(32u, 16u);
                    if (p) da->free_bytes(p, 32u, 16u);
                    void* raw_p = sys->try_alloc_bytes(24u, 8u);
                    if (raw_p) sys->free_bytes(raw_p, 24u, 8u);
                }
                dbg.purge_quarantine();
                TEST_CHECK(dbg.live_blocks() == 0ULL && dbg.live_bytes() == 0ULL);
                TEST_CHECK(memory_tag_stats(churn_tag.tag_id()).live_bytes == 0ULL &&
                           memory_tag_stats(churn_tag.tag_id()).live_blocks == 0ULL);
            }
        }

        // 5. LeakCheckScope & cross-allocator container lifetime safety
        {
            cap.reset();
            Array<i32> pre_existing(system_allocator());
            pre_existing.push_back(10);
            String escaping;
            {
                LeakCheckScope scope;
                pre_existing.reserve(64u); // reallocates via its original system_allocator()
                {
                    Array<u64> clean_local;
                    clean_local.resize(32u, 7ULL);
                }
                {
                    IgnoreLeaksScope allow_escape;
                    escaping = String::from("survives LeakCheckScope safely");
                }
                TEST_CHECK(scope.check() == 0u);

                // Inner scope detecting an unfreed allocation
                {
                    LeakCheckScope inner(false);
                    void* tmp_leak = default_allocator()->try_alloc_bytes(72u, 16u);
                    String inner_rep(system_allocator());
                    TEST_CHECK(inner.check(inner_rep) == 1u && inner_rep.as_ref().contains("72 B"));
                    default_allocator()->free_bytes(tmp_leak, 72u, 16u);
                    TEST_CHECK(inner.check() == 0u);
                }
            }
            TEST_CHECK(cap.count == 0u);
            TEST_CHECK(escaping.as_ref() == "survives LeakCheckScope safely");
        }

        // 6. GuardPageAllocator: alignment, slack-canary overflow, double-free, and fault address diagnosis
        {
            GuardPageAllocator gpa(8u, true);
            Allocator* ga = gpa.allocator();

            auto* gp_buf = static_cast<u8*>(ga->try_alloc_bytes(50u, 64u));
            TEST_CHECK(gp_buf != nullptr && (reinterpret_cast<usize>(gp_buf) & 63u) == 0u);
            TEST_CHECK(gp_buf[0] == 0xCDu && gp_buf[49] == 0xCDu);

            // Slack gap between byte 50 and 64-byte page boundary has 14 canary bytes
            cap.reset();
            const u8 saved_slack = gp_buf[50];
            gp_buf[50] = as<u8>(saved_slack ^ 0xFFu);

            // Diagnose simulated trailing guard-page fault address (`gp_buf + 64`)
            MemoryViolation diag_v{};
            TEST_CHECK(gpa.diagnose_fault(gp_buf + 64u, diag_v) &&
                       diag_v.kind == MemoryViolationKind::GuardPageFault &&
                       diag_v.fault_offset == 64);

            ga->free_bytes(gp_buf, 50u, 64u);
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferOverflow &&
                       cap.last.fault_offset == 50);

            // After free, `gp_buf` is decommitted/PROT_NONE in quarantine; diagnose_fault identifies UAF with free_trace
            MemoryViolation uaf_v{};
            TEST_CHECK(gpa.diagnose_fault(gp_buf + 4u, uaf_v) &&
                       uaf_v.kind == MemoryViolationKind::GuardPageFault &&
                       uaf_v.fault_offset == 4);

            cap.reset();
            ga->free_bytes(gp_buf, 50u, 64u);
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::DoubleFree);

            // O(1) slot free-list + hash index scaling across table growth, quarantine eviction,
            // post-eviction DoubleFree detection, and lock-safe diagnose_fault
            GuardPageAllocator scale_gpa(4u, false);
            Allocator* sga = scale_gpa.allocator();
            void* first_evicted = sga->try_alloc_bytes(32u, 16u);
            TEST_CHECK(first_evicted != nullptr);
            sga->free_bytes(first_evicted, 32u, 16u);

            void* batch[160]{};
            for (usize i = 0u; i < 160u; ++i) {
                batch[i] = sga->try_alloc_bytes(24u + (i & 15u), 16u);
                TEST_CHECK(batch[i] != nullptr);
            }
            MemoryViolation scale_v{};
            TEST_CHECK(scale_gpa.diagnose_fault(static_cast<u8*>(batch[145]) + 64u, scale_v) &&
                       scale_v.kind == MemoryViolationKind::GuardPageFault);
            for (usize i = 0u; i < 160u; ++i) {
                sga->free_bytes(batch[i], 24u + (i & 15u), 16u);
            }
            TEST_CHECK(scale_gpa.live_blocks() == 0ULL && scale_gpa.live_bytes() == 0ULL);

            // `first_evicted` was evicted out of the 4-slot quarantine long ago, yet history ring catches DoubleFree
            cap.reset();
            sga->free_bytes(first_evicted, 32u, 16u);
            TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::DoubleFree);
        }

        // 7. Production Sampled (GWP-ASan) & Telemetry modes via configure_memory_diagnostics
        {
            const MemoryDiagMode prev_mode = memory_diagnostics_mode();
            cap.reset();
            MemoryDiagConfig sampled_cfg{};
            sampled_cfg.mode = MemoryDiagMode::Sampled;
            sampled_cfg.sample_rate = 4u;
            sampled_cfg.sampled_max_slots = 16u;
            configure_memory_diagnostics(sampled_cfg);
            TEST_CHECK(memory_diagnostics_mode() == MemoryDiagMode::Sampled);

            const u64 start_allocs = memory_stats().heap_total_allocs;
            {
                Array<String> items;
                items.reserve(24u);
                for (u32 i = 0u; i < 24u; ++i) {
                    items.push_back(String::from("sampled_gwp_asan_payload_item"));
                }
                TEST_CHECK(memory_stats().heap_live_bytes > 0ULL);
            }
            TEST_CHECK(memory_stats().heap_total_allocs > start_allocs);
            TEST_CHECK(cap.count == 0u);

            MemoryDiagConfig restore_cfg{};
            restore_cfg.mode = prev_mode;
            configure_memory_diagnostics(restore_cfg);
            TEST_CHECK(memory_diagnostics_mode() == prev_mode);
        }

        // 8. SourceLoc + MemoryTagScope: subsystem memory budgets, nested scopes, cross-scope/cross-thread frees,
        //    budget exceedance notifications, formatted budget table, and Tag+SourceLoc in leak reports
        {
            constexpr SourceLoc kCompileLoc = SourceLoc::current();
            static_assert(!kCompileLoc.empty() && kCompileLoc.line() > 0u);
            TEST_CHECK(StringRef(kCompileLoc.file_cstr()).contains("test_keel.cpp"));

            cap.reset();
            const MemoryTagId dsp_id = register_memory_tag("TestDiag/DSP_FFT");
            const MemoryTagId hdf_id = register_memory_tag("TestDiag/HDF5_Cache");
            TEST_CHECK(dsp_id != kUntaggedMemoryTag && hdf_id != kUntaggedMemoryTag && dsp_id != hdf_id);
            TEST_CHECK(register_memory_tag("TestDiag/DSP_FFT") == dsp_id);
            TEST_CHECK(memory_tag_name(dsp_id) == "TestDiag/DSP_FFT");

            set_memory_tag_budget(dsp_id, 1024ULL);

            Array<u8> cross_scope_buf;
            Array<u8> cross_thread_buf;
            {
                MemoryTagScope outer_tag(dsp_id);
                TEST_CHECK(MemoryTagScope::active_tag_id() == dsp_id);
                TEST_CHECK(!MemoryTagScope::active_location().empty());

                cross_scope_buf.resize(512u, 1u);
                const MemoryTagStats s1 = memory_tag_stats(dsp_id);
                TEST_CHECK(s1.live_bytes >= 512ULL && !s1.over_budget() && cap.count == 0u);

                // Nested inner tag attributes solely to inner subsystem and restores outer tag on exit
                {
                    MemoryTagScope inner_tag("TestDiag/HDF5_Cache");
                    TEST_CHECK(MemoryTagScope::active_tag_id() == hdf_id);
                    cross_thread_buf.resize(2048u, 2u);
                    TEST_CHECK(memory_tag_stats(hdf_id).live_bytes >= 2048ULL);
                }
                TEST_CHECK(MemoryTagScope::active_tag_id() == dsp_id);

                // Push DSP_FFT past its 1024 B budget -> triggers non-fatal TagBudgetExceeded
                Array<u8> over_buf;
                over_buf.resize(1024u, 3u);
                const MemoryTagStats s_over = memory_tag_stats(dsp_id);
                TEST_CHECK(s_over.over_budget() && s_over.budget_exceeded_count >= 1ULL);
                TEST_CHECK(cap.count >= 1u && cap.last.kind == MemoryViolationKind::TagBudgetExceeded &&
                           cap.last.tag_id == dsp_id && !cap.last.tag_loc.empty());

                String budget_table(system_allocator());
                format_memory_tag_report(budget_table);
                TEST_CHECK(budget_table.as_ref().contains("TestDiag/DSP_FFT") &&
                           budget_table.as_ref().contains("TestDiag/HDF5_Cache") &&
                           budget_table.as_ref().contains("[OVER BUDGET!]"));
            }
            TEST_CHECK(MemoryTagScope::active_tag_id() == kUntaggedMemoryTag);

            // Freeing `cross_scope_buf` outside MemoryTagScope and `cross_thread_buf` on another worker thread
            // must accurately return both tags' `live_bytes` back to 0 while preserving `peak_bytes`!
            cross_scope_buf = Array<u8>{};
            auto freer = Thread::spawn([buf = keel::move(cross_thread_buf)]() mutable {
                buf = Array<u8>{};
            });
            TEST_CHECK(freer.is_ok());
            if (freer.is_ok()) freer->join();

            const MemoryTagStats dsp_after = memory_tag_stats(dsp_id);
            const MemoryTagStats hdf_after = memory_tag_stats(hdf_id);
            TEST_CHECK(dsp_after.live_bytes == 0ULL && dsp_after.live_blocks == 0ULL && dsp_after.peak_bytes >= 1536ULL);
            TEST_CHECK(hdf_after.live_bytes == 0ULL && hdf_after.live_blocks == 0ULL && hdf_after.peak_bytes >= 2048ULL);
            set_memory_tag_budget(dsp_id, 0ULL);

            // Verify LeakCheckScope / leak report prints `Tag : ... (test_keel.cpp:LINE ...)`
            {
                LeakCheckScope tagged_leak_scope(false);
                void* blk = nullptr;
                {
                    MemoryTagScope leak_tag("TestDiag/TaggedLeakSource");
                    blk = default_allocator()->try_alloc_bytes(88u, 16u);
                }
                String rep(system_allocator());
                TEST_CHECK(tagged_leak_scope.check(rep) == 1u);
                TEST_CHECK(rep.as_ref().contains("TestDiag/TaggedLeakSource") &&
                           rep.as_ref().contains("test_keel.cpp:"));
                default_allocator()->free_bytes(blk, 88u, 16u);
                TEST_CHECK(tagged_leak_scope.check() == 0u);
            }

            // Verify tag inheritance & spike-free budget accounting on `realloc` outside `MemoryTagScope`,
            // plus `memory_stats()` consistency in `Off` mode across `Off`, `Sampled`, `FullVerify`, and `GuardPage`
            {
                const MemoryDiagMode saved_mode = memory_diagnostics_mode();
                const MemoryTagId inh_id = register_memory_tag("TestDiag/ReallocInherit");
                set_memory_tag_budget(inh_id, 1024ULL);

                const MemoryDiagMode modes_to_check[4]{
                    MemoryDiagMode::Off,
                    MemoryDiagMode::Sampled,
                    MemoryDiagMode::FullVerify,
                    MemoryDiagMode::GuardPage,
                };
                for (usize mi = 0u; mi < 4u; ++mi) {
                    cap.reset();
                    MemoryDiagConfig mcfg{};
                    mcfg.mode = modes_to_check[mi];
                    mcfg.sample_rate = 1u;
                    mcfg.sampled_max_slots = 16u;
                    configure_memory_diagnostics(mcfg);

                    void* rptr = nullptr;
                    {
                        MemoryTagScope tag_scope(inh_id);
                        rptr = default_allocator()->try_alloc_bytes(512u, 16u);
                    }
                    TEST_CHECK(rptr != nullptr);
                    TEST_CHECK(memory_tag_stats(inh_id).live_bytes == 512ULL);
                    // Even in `Off` mode, global `memory_stats().heap_live_bytes` must be >= tagged live bytes
                    TEST_CHECK(memory_stats().heap_live_bytes >= 512ULL);

                    // Reallocate 512 -> 768 B OUTSIDE `MemoryTagScope`:
                    // must inherit `inh_id` AND must NOT falsely spike to 512 + 768 = 1280 > 1024 budget!
                    rptr = default_allocator()->try_realloc_bytes(rptr, 512u, 768u, 16u);
                    TEST_CHECK(rptr != nullptr);
                    TEST_CHECK(memory_tag_stats(inh_id).live_bytes == 768ULL);
                    TEST_CHECK(cap.count == 0u);

                    default_allocator()->free_bytes(rptr, 768u, 16u);
                    TEST_CHECK(memory_tag_stats(inh_id).live_bytes == 0ULL);
                }

                set_memory_tag_budget(inh_id, 0ULL);
                MemoryDiagConfig restore_cfg{};
                restore_cfg.mode = saved_mode;
                configure_memory_diagnostics(restore_cfg);
            }
        }

        // 9. Arena & ArenaTemp (`get_scratch`) Deep Sanitizer (`FullVerify` redzones, 0xDD pop-poisoning,
        //    Write-After-Rewind, SizeMismatch, move-safety) + `CachingAllocator` bypass & pool-WAF checks
        {
            const auto opaque_byte_at = [](void* base_ptr, isize byte_off) noexcept -> u8* {
                volatile usize raw_addr = reinterpret_cast<usize>(base_ptr);
                const usize addr = as<usize>(as<isize>(raw_addr) + byte_off);
                return reinterpret_cast<u8*>(addr);
            };

            LeakCheckScope scope(false);

            // 9a. Arena 0xCD init-poison, 1-byte BufferOverflow on `~ArenaTemp`, 1-byte BufferUnderflow,
            //     SizeMismatch on `try_extend`, and Write-After-Rewind (`WriteAfterFree`) on popped scratch memory
            {
                Arena san_arena(usize{128} * 1024u, system_allocator());
                auto* base_p = static_cast<u8*>(san_arena.alloc(48u, 16u));
                TEST_CHECK(base_p != nullptr && base_p[0] == 0xCDu && base_p[47] == 0xCDu);
                TEST_CHECK(san_arena.used() == 48u);

                // SizeMismatch on try_extend
                cap.reset();
                TEST_CHECK(!san_arena.try_extend(base_p, 32u, 64u));
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::SizeMismatch &&
                           cap.last.expected_size == 48u && cap.last.actual_size == 32u);

                // Valid in-place growth preserves logical `used()`
                cap.reset();
                TEST_CHECK(san_arena.try_extend(base_p, 48u, 80u));
                TEST_CHECK(san_arena.used() == 80u && base_p[79] == 0xCDu && cap.count == 0u);

                // 1-byte BufferOverflow inside `ArenaTemp` caught automatically by `validate_heap()` AND `~ArenaTemp`
                u8* popped_probe = nullptr;
                {
                    MemoryTagScope arena_tag("TestDiag/ArenaScratchOverflow");
                    ArenaTemp tmp = san_arena.begin_temp();
                    auto* scratch_buf = static_cast<u8*>(tmp.arena().alloc(33u, 16u));
                    popped_probe = opaque_byte_at(scratch_buf, 5);
                    u8* tail_canary = opaque_byte_at(scratch_buf, 33);
                    const u8 saved_c = *tail_canary;
                    *tail_canary = as<u8>(saved_c ^ 0xFFu);

                    cap.reset();
                    TEST_CHECK(!validate_heap());
                    TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferOverflow &&
                               cap.last.fault_offset == 33 &&
                               memory_tag_name(cap.last.tag_id) == "TestDiag/ArenaScratchOverflow");

                    // Leave corrupted on exit to verify `~ArenaTemp` itself also catches it if validate_heap wasn't run
                    cap.reset();
                }
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferOverflow);
                TEST_CHECK(san_arena.used() == 80u);

                // Popped region was poisoned with 0xDD; writing through dangling `popped_probe` triggers WriteAfterFree!
                TEST_CHECK(*popped_probe == 0xDDu);
                *popped_probe = 0x77u;
                cap.reset();
                TEST_CHECK(!san_arena.validate());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::WriteAfterFree);
                *popped_probe = 0xDDu;
                TEST_CHECK(san_arena.validate());

                // 1-byte BufferUnderflow + Arena move constructor registration safety
                Arena moved_arena = keel::move(san_arena);
                u8* head_canary = opaque_byte_at(base_p, -1);
                const u8 saved_h = *head_canary;
                *head_canary = as<u8>(saved_h ^ 0xFFu);
                cap.reset();
                TEST_CHECK(!validate_heap());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferUnderflow);
                *head_canary = saved_h;
                TEST_CHECK(validate_heap());

                // Array<u8> backing storage on a misaligned Arena must still guarantee kDefaultAlign alignment
                keel::discard(moved_arena.alloc(3u, 1u));
                Array<u8> aligned_bytes(128u, u8{0x5Au}, moved_arena.allocator());
                TEST_CHECK((reinterpret_cast<usize>(aligned_bytes.data()) & (kDefaultAlign - 1u)) == 0u);
                aligned_bytes.resize(300u);
                TEST_CHECK((reinterpret_cast<usize>(aligned_bytes.data()) & (kDefaultAlign - 1u)) == 0u);

                // Overflow bump-chunk WriteAfterFree (`0xDD` pop-poison inside 1 MiB overflow chunk)
                Arena spill_arena(usize{64} * 1024u, system_allocator());
                // Exhaust primary 64 KiB slab so subsequent allocations bump inside a 1 MiB overflow chunk
                TEST_CHECK(spill_arena.alloc(usize{64} * 1024u, 16u) != nullptr);
                TEST_CHECK(spill_arena.alloc(128u, 16u) != nullptr);
                TEST_CHECK(spill_arena.overflow_used() == 128u);
                u8* ovf_popped = nullptr;
                {
                    ArenaTemp ovf_tmp = spill_arena.begin_temp();
                    auto* ovf_s = static_cast<u8*>(ovf_tmp.arena().alloc(64u, 16u));
                    ovf_popped = opaque_byte_at(ovf_s, 12);
                }
                TEST_CHECK(*ovf_popped == 0xDDu);
                *ovf_popped = 0x33u;
                cap.reset();
                TEST_CHECK(!validate_heap());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::WriteAfterFree);
                *ovf_popped = 0xDDu;
                TEST_CHECK(validate_heap());
            }

            // 9a-rt. Pre-warmed `Arena` / `get_scratch()` under `NoAllocScope` produces 0 false violations
            //        even in `FullVerify` (while cold OS commit or overflow spill IS caught!)
            {
                Arena rt_arena(usize{128} * 1024u, system_allocator());
                cap.reset();
                {
                    // Cold arena has 0 committed pages -> first touch commits 64 KiB from OS -> caught!
                    NoAllocScope cold_rt;
                    TEST_CHECK(rt_arena.alloc(256u, 16u) != nullptr);
#if !defined(__EMSCRIPTEN__)
                    TEST_CHECK(cold_rt.violations() == 1u);
#endif
                }
                rt_arena.reset();
                {
                    // Pre-warmed 64 KiB -> `ArenaTemp` + out-of-band `DiagNode` must trigger 0 violations!
                    cap.reset();
                    NoAllocScope warm_rt;
                    ArenaTemp tmp = rt_arena.begin_temp();
                    auto s = tmp.arena().alloc_slice<f32>(128u);
                    TEST_CHECK(s.size() == 128u);
                    TEST_CHECK(warm_rt.violations() == 0u && cap.count == 0u);
                }
            }

            // 9b. `default_caching_allocator()` auto-bypasses pooling during `LeakCheckScope` / `FullVerify`
            {
                cap.reset();
                Allocator* dca = default_caching_allocator();
                auto* pooled_buf = static_cast<u8*>(dca->try_alloc_bytes(usize{300} * 1024u, 64u));
                TEST_CHECK(pooled_buf != nullptr && pooled_buf[0] == 0xCDu);
                // Because pooling is bypassed to DebugAllocator, LeakCheckScope sees it as 1 live allocation!
                TEST_CHECK(scope.check() == 1u);

                u8* waf_byte = opaque_byte_at(pooled_buf, 16);
                dca->free_bytes(pooled_buf, usize{300} * 1024u, 64u);
                TEST_CHECK(scope.check() == 0u);
                TEST_CHECK(*waf_byte == 0xDDu);
                *waf_byte = 0x11u;
                cap.reset();
                TEST_CHECK(!validate_heap());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::WriteAfterFree);
                *waf_byte = 0xDDu;
                TEST_CHECK(validate_heap());
            }

            // 9c. Explicit `CachingAllocator`: preserves pooling while catching DoubleFree, pool WriteAfterFree,
            //     `NoAllocScope` on warm cache hits, and `MemoryTagScope` borrow/return attribution!
            {
                const MemoryTagId tag_a = register_memory_tag("TestDiag/CacheTagA");
                const MemoryTagId tag_b = register_memory_tag("TestDiag/CacheTagB");
                CachingAllocator ca(default_allocator(), 1024u, 8192u);
                Allocator* cap_alloc = ca.allocator();

                void* blk = nullptr;
                {
                    MemoryTagScope sa(tag_a);
                    blk = cap_alloc->try_alloc_bytes(2048u, 32u);
                    TEST_CHECK(blk != nullptr && memory_tag_stats(tag_a).live_bytes == 2048ULL);
                }
                // Returning `blk` to `ca`'s warm cache discharges `tag_a` back to 0 and poisons `blk` with 0xDD
                cap_alloc->free_bytes(blk, 2048u, 32u);
                TEST_CHECK(ca.cached_bytes() == 2048u);
                TEST_CHECK(memory_tag_stats(tag_a).live_bytes == 0ULL);

                // Double-free into `CachingAllocator` while block is already cached
                cap.reset();
                cap_alloc->free_bytes(blk, 2048u, 32u);
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::DoubleFree);

                // Writing to `blk` while it sits in `CachingAllocator` free-list is caught as WriteAfterFree on take!
                u8* cached_poke = opaque_byte_at(blk, 23);
                TEST_CHECK(*cached_poke == 0xDDu);
                *cached_poke = 0x55u;

                cap.reset();
                void* blk2 = nullptr;
                {
                    MemoryTagScope sb(tag_b);
                    NoAllocScope rt_no_alloc;
                    blk2 = cap_alloc->try_alloc_bytes(2048u, 32u);
                    TEST_CHECK(rt_no_alloc.violations() == 1u);
                }
                TEST_CHECK(blk2 == blk);
                TEST_CHECK(cap.count == 2u &&
                           cap.kinds[0] == MemoryViolationKind::NoAllocViolation &&
                           cap.kinds[1] == MemoryViolationKind::WriteAfterFree &&
                           cap.last.fault_offset == 23);
                TEST_CHECK(memory_tag_stats(tag_b).live_bytes == 2048ULL);

                cap_alloc->free_bytes(blk2, 2048u, 32u);
                TEST_CHECK(memory_tag_stats(tag_b).live_bytes == 0ULL);

                // `validate_heap()` also catches WriteAfterFree while `blk2` sits idle inside `ca`'s free-list!
                *cached_poke = 0x99u;
                cap.reset();
                TEST_CHECK(!validate_heap());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::WriteAfterFree &&
                           cap.last.fault_offset == 23);
                *cached_poke = 0xDDu;
                TEST_CHECK(validate_heap());

                // Best-fit reuse (1200 B request served from 2048 B cached block):
                // charges exact 1200 B to `tag_a`, places byte-exact tail canaries at [1200..2048),
                // catches 1-byte overflow at offset 1200, supports in-place realloc 1200 -> 1600,
                // and catches exact SizeMismatch on free!
                u8* bf = nullptr;
                {
                    MemoryTagScope sa2(tag_a);
                    bf = static_cast<u8*>(cap_alloc->try_alloc_bytes(1200u, 32u));
                    TEST_CHECK(bf == blk2 && bf[0] == 0xCDu && bf[1199] == 0xCDu);
                    TEST_CHECK(memory_tag_stats(tag_a).live_bytes == 1200ULL);
                }
                u8* bf_canary = opaque_byte_at(bf, 1200);
                const u8 saved_bf_c = *bf_canary;
                *bf_canary = as<u8>(saved_bf_c ^ 0xFFu);
                cap.reset();
                TEST_CHECK(!validate_heap());
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::BufferOverflow &&
                           cap.last.fault_offset == 1200);
                *bf_canary = saved_bf_c;
                TEST_CHECK(validate_heap());

                // In-place realloc 1200 -> 1600 inside 2048 B pooled capacity inherits `tag_a` and poisons [1200..1600)
                auto* bf_grown = static_cast<u8*>(cap_alloc->try_realloc_bytes(bf, 1200u, 1600u, 32u));
                TEST_CHECK(bf_grown == bf && bf_grown[1200] == 0xCDu && bf_grown[1599] == 0xCDu);
                TEST_CHECK(memory_tag_stats(tag_a).live_bytes == 1600ULL);

                // Wrong free size (1200 instead of 1600, or 512 < min_cache) is caught as SizeMismatch!
                cap.reset();
                cap_alloc->free_bytes(bf_grown, 512u, 32u);
                TEST_CHECK(cap.count == 1u && cap.last.kind == MemoryViolationKind::SizeMismatch &&
                           cap.last.expected_size == 1600u && cap.last.actual_size == 512u);
                TEST_CHECK(memory_tag_stats(tag_a).live_bytes == 0ULL);

                ca.release_cached();
            }

            TEST_CHECK(scope.check() == 0u);
        }

        // 9d. Pre-warmed `Arena` under `NoAllocScope` in `GuardPage` mode also produces 0 false violations
        {
            const MemoryDiagMode prev_mode = memory_diagnostics_mode();
            MemoryDiagConfig gcfg{};
            gcfg.mode = MemoryDiagMode::GuardPage;
            configure_memory_diagnostics(gcfg);
            {
                Arena gp_rt_arena(usize{128} * 1024u);
                {
                    ArenaTemp warm = gp_rt_arena.begin_temp();
                    TEST_CHECK(warm.arena().alloc(512u, 16u) != nullptr);
                }
                cap.reset();
                {
                    NoAllocScope gp_rt_guard;
                    ArenaTemp hot = gp_rt_arena.begin_temp();
                    auto s = hot.arena().alloc_slice<u64>(16u);
                    TEST_CHECK(s.size() == 16u);
                    TEST_CHECK(gp_rt_guard.violations() == 0u && cap.count == 0u);
                }
            }
            MemoryDiagConfig restore_cfg{};
            restore_cfg.mode = prev_mode;
            configure_memory_diagnostics(restore_cfg);
        }

        // 9e. `Array<u8>` on a misaligned `Arena` guarantees `kDefaultAlign` in `Off` mode too
        {
            Arena off_arena(usize{64} * 1024u);
            keel::discard(off_arena.alloc(3u, 1u));
            Array<u8> aligned_bytes(128u, u8{0x5Au}, off_arena.allocator());
            TEST_CHECK((reinterpret_cast<usize>(aligned_bytes.data()) & (kDefaultAlign - 1u)) == 0u);
            aligned_bytes.resize(300u);
            TEST_CHECK((reinterpret_cast<usize>(aligned_bytes.data()) & (kDefaultAlign - 1u)) == 0u);
        }

        // 10. Real hardware `PAGE_NOACCESS` / `PROT_NONE` fault tests in isolated child processes (`GuardPage` mode):
        //     (a) 1-byte silent READ overflow past heap allocation, and
        //     (b) silent READ from a dangling `StringRef` after `ArenaTemp` (`get_scratch()`) scope exit!
#if !defined(__EMSCRIPTEN__)
        if (!self_exe.empty()) {
            {
                const StringRef child_argv[] = {self_exe, "--crash-test-guard-heap-read"};
                auto res = process_run(ArrayRef<StringRef>(child_argv, 2u));
                TEST_CHECK(res.is_ok());
                if (res.is_ok()) {
                    TEST_CHECK(!res.value().ok());
                    const StringRef err = res.value().stderr_text.as_ref();
                    TEST_CHECK(err.contains("KEEL MEMORY VIOLATION: GuardPageFault"));
                    TEST_CHECK(err.contains("CrashTest/HeapReadGuard"));
                    TEST_CHECK(err.contains("fault offset 29 B"));
                    TEST_CHECK(err.contains("Detected at:"));
                    TEST_CHECK(err.contains("Allocated at:"));
                }
            }
            {
                const StringRef child_argv[] = {self_exe, "--crash-test-guard-scratch-read"};
                auto res = process_run(ArrayRef<StringRef>(child_argv, 2u));
                TEST_CHECK(res.is_ok());
                if (res.is_ok()) {
                    TEST_CHECK(!res.value().ok());
                    const StringRef err = res.value().stderr_text.as_ref();
                    TEST_CHECK(err.contains("KEEL MEMORY VIOLATION: GuardPageFault"));
                    TEST_CHECK(err.contains("CrashTest/ScratchDanglingRef"));
                    TEST_CHECK(err.contains("fault offset 0 B"));
                    TEST_CHECK(err.contains("Detected at:"));
                    TEST_CHECK(err.contains("Allocated at:"));
                    TEST_CHECK(err.contains("Previously freed at:"));
                }
            }
            {
                const StringRef child_argv[] = {self_exe, "--crash-test-full-scratch-underflow"};
                auto res = process_run(ArrayRef<StringRef>(child_argv, 2u));
                TEST_CHECK(res.is_ok());
                if (res.is_ok()) {
                    TEST_CHECK(!res.value().ok());
                    const StringRef err = res.value().stderr_text.as_ref();
                    TEST_CHECK(err.contains("KEEL MEMORY VIOLATION: BufferUnderflow"));
                    TEST_CHECK(err.contains("CrashTest/FullScratchUnderflow"));
                    TEST_CHECK(err.contains("fault offset -2 B"));
                    TEST_CHECK(err.contains("Detected at:"));
                    TEST_CHECK(err.contains("Allocated at:"));
                }
            }
        }
#endif

        set_memory_violation_handler(nullptr, nullptr);
    }

    test_value_text_protocols();
    test_fs_helpers_and_coalesced_watcher();

    println("keel tests finished: %d passed, %d failed", g_tests_passed, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
