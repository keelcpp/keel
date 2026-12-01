#include "keel/keel.h"

#include <unordered_map> // keel-lint: ignore
#include <vector>        // keel-lint: ignore

using namespace keel;

namespace {

template <typename Fn> f64 measure_ms(Fn&& fn, i32 iterations = 1) {
    const u64 t0 = monotonic_ns();
    for (i32 i = 0; i < iterations; ++i) {
        fn();
    }
    const u64 t1 = monotonic_ns();
    return as<f64>(t1 - t0) / (1.0e6 * as<f64>(iterations));
}

} // namespace

int main() {
    constexpr i32 kCount = 500000;

    // 1. Array<i32> vs std::vector<i32> push_back
    const f64 keel_arr_ms = measure_ms([&]() {
        Array<i32> arr;
        for (i32 i = 0; i < kCount; ++i) arr.push_back(i);
        KEEL_ASSERT(arr.size() == as<usize>(kCount));
    }, 5);

    const f64 std_vec_ms = measure_ms([&]() {
        std::vector<i32> vec; // keel-lint: ignore
        for (i32 i = 0; i < kCount; ++i) vec.push_back(i);
        KEEL_ASSERT(as<i32>(vec.size()) == kCount);
    }, 5);

    // 2. HashMap<i64, i64> vs std::unordered_map<i64, i64> insert + lookup
    const f64 keel_map_ms = measure_ms([&]() {
        HashMap<i64, i64> map;
        for (i64 i = 0; i < 200000; ++i) {
            map.put(i * 2654435761LL, i);
        }
        i64 sum = 0;
        for (i64 i = 0; i < 200000; ++i) {
            if (i64* v = map.get(i * 2654435761LL)) sum += *v;
        }
        KEEL_ASSERT(sum > 0);
    }, 3);

    const f64 std_map_ms = measure_ms([&]() {
        std::unordered_map<i64, i64> map; // keel-lint: ignore
        for (i64 i = 0; i < 200000; ++i) {
            map[i * 2654435761LL] = i;
        }
        i64 sum = 0;
        for (i64 i = 0; i < 200000; ++i) {
            auto it = map.find(i * 2654435761LL);
            if (it != map.end()) sum += it->second;
        }
        KEEL_ASSERT(sum > 0);
    }, 3);

    println("=== keel vs std Benchmark ===");
    println("Array<i32> push_back (500k)           : %6.2f ms (std::vector: %6.2f ms)", keel_arr_ms, std_vec_ms);
    println("HashMap<i64,i64> put+get (200k)       : %6.2f ms (std::unordered_map: %6.2f ms)", keel_map_ms, std_map_ms);
    return 0;
}
