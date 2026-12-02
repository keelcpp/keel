#include "keel/keel.h"

#include <string_view>   // keel-lint: ignore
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

    // 3. StringRef::find(StringRef) & find_first_of vs std::string_view (1 MiB text, 500 searches)
    String big_text;
    big_text.reserve(1024u * 1024u + 64u);
    while (big_text.size() < 1024u * 1024u) {
        big_text.append("{\"id\":12345,\"status\":\"processing_item\",\"path\":\"/var/log/service/worker.log\"},\n");
    }
    big_text.append("{\"id\":99999,\"target_signature\":\"KEEL_SIMD_NEEDLE_FOUND_HERE\"}");

    const StringRef k_hay = big_text.as_ref();
    const std::string_view sv_hay(big_text.data(), big_text.size()); // keel-lint: ignore
    const StringRef k_needle = "KEEL_SIMD_NEEDLE_FOUND_HERE";
    const std::string_view sv_needle(k_needle.data(), k_needle.size()); // keel-lint: ignore

    usize sink_pos = 0;
    const f64 keel_find_ms = measure_ms([&]() {
        usize acc = 0;
        for (i32 r = 0; r < 200; ++r) {
            acc += k_hay.find(k_needle, as<usize>(r & 7));
        }
        sink_pos = acc;
        KEEL_ASSERT(sink_pos > 0);
    }, 3);

    const f64 std_find_ms = measure_ms([&]() {
        usize acc = 0;
        for (i32 r = 0; r < 200; ++r) {
            acc += as<usize>(sv_hay.find(sv_needle, as<usize>(r & 7)));
        }
        sink_pos = acc;
        KEEL_ASSERT(sink_pos > 0);
    }, 3);

    const StringRef k_json_key = "\"target_signature\":";
    const std::string_view sv_json_key(k_json_key.data(), k_json_key.size()); // keel-lint: ignore

    const f64 keel_find_json_ms = measure_ms([&]() {
        usize acc = 0;
        for (i32 r = 0; r < 200; ++r) {
            acc += k_hay.find(k_json_key, as<usize>(r & 7));
        }
        sink_pos = acc;
        KEEL_ASSERT(sink_pos > 0);
    }, 3);

    const f64 std_find_json_ms = measure_ms([&]() {
        usize acc = 0;
        for (i32 r = 0; r < 200; ++r) {
            acc += as<usize>(sv_hay.find(sv_json_key, as<usize>(r & 7)));
        }
        sink_pos = acc;
        KEEL_ASSERT(sink_pos > 0);
    }, 3);

    const StringRef charset = "\r\n\t{}[]\":,;/";
    const std::string_view sv_charset(charset.data(), charset.size()); // keel-lint: ignore

    const f64 keel_ffo_ms = measure_ms([&]() {
        usize pos = 0;
        usize cnt = 0;
        while ((pos = k_hay.find_first_of(charset, pos)) != StringRef::npos) {
            ++cnt;
            ++pos;
        }
        KEEL_ASSERT(cnt > 1000);
    }, 5);

    const f64 std_ffo_ms = measure_ms([&]() {
        usize pos = 0;
        usize cnt = 0;
        while ((pos = as<usize>(sv_hay.find_first_of(sv_charset, pos))) != StringRef::npos) {
            ++cnt;
            ++pos;
        }
        KEEL_ASSERT(cnt > 1000);
    }, 5);

    println("=== keel vs std Benchmark ===");
    println("Array<i32> push_back (500k)           : %6.2f ms (std::vector:        %6.2f ms)", keel_arr_ms, std_vec_ms);
    println("HashMap<i64,i64> put+get (200k)       : %6.2f ms (std::unordered_map: %6.2f ms)", keel_map_ms, std_map_ms);
    println("StringRef::find rare (200 x 1 MiB)    : %6.2f ms (std::string_view:   %6.2f ms, %.2fx)",
            keel_find_ms, std_find_ms, std_find_ms / keel_find_ms);
    println("StringRef::find JSON key (200 x 1 MiB): %6.2f ms (std::string_view:   %6.2f ms, %.2fx)",
            keel_find_json_ms, std_find_json_ms, std_find_json_ms / keel_find_json_ms);
    println("StringRef::find_first_of (1 MiB)      : %6.2f ms (std::string_view:   %6.2f ms, %.2fx)",
            keel_ffo_ms, std_ffo_ms, std_ffo_ms / keel_ffo_ms);
    return 0;
}
