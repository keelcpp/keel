# Self-test for KeelGuidelines.cmake / KeelCheckGuidelines.cmake
# Exercises:
#   1. Clean code with C++14 digit separators, char/raw literals, block comments, UDL, main,
#      `// keel-lint: ignore`, and `#include <keel/...>` / `ALLOWED_ANGLE_PREFIXES`.
#   2. Multi-violation reporting with exact 1-based line numbers across empty lines,
#      multiline block comments, and odd digit separators (`1'000`).
#   3. `BAN_RAW_INTS HEADERS_ONLY` mode.
#   4. Per-file mtime/size incremental cache hit & invalidation.
#   5. `STANDALONE_HEADERS ON` with `KG_COMPILE_DEFS` and trailing-slash root boundary check.

if(NOT DEFINED CHECK_SCRIPT OR NOT EXISTS "${CHECK_SCRIPT}")
    message(FATAL_ERROR "CHECK_SCRIPT must point to KeelCheckGuidelines.cmake")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR must be provided")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src" "${WORK_DIR}/include/myproj")

# ---------------------------------------------------------------------------
# Case 1: Clean file with all tricky syntax + angle-bracket includes
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/include/myproj/clean.hpp"
"#pragma once
#include <keel/core.h>
#include <myproj/helper.hpp>

struct Counter {
    keel::u64 v = 1'000'000;
    keel::u64 h = 0xDEAD'BEEF;
    keel::u32 b = 0b1010'0101;
    char q = '\\'';
    char8_t c8 = u8'0';
    Counter operator++(int) noexcept { Counter c = *this; ++v; return c; }
};

constexpr keel::u64 operator\"\"_kb(unsigned long long n) noexcept { return n * 1024ULL; }
")

file(WRITE "${WORK_DIR}/include/myproj/helper.hpp"
"#pragma once
#include <keel/core.h>
#ifndef KEEL_TEST_REQUIRED_DEF
#error KEEL_TEST_REQUIRED_DEF must be propagated to STANDALONE_HEADERS
#endif
inline keel::usize helper_val() noexcept { return 1'000; }
")

file(WRITE "${WORK_DIR}/src/clean.cpp"
"#include <myproj/clean.hpp>
/* multiline comment with forbidden words:
   int size_t std::vector std::mt19937 #include <random>
*/
const char* raw = R\"delim(
int not_code = 1;
size_t also_not_code = 2;
std::vector<int> v;
)delim\";

int main(int argc, char** argv) {
    keel::unused(argc, argv);
    keel::u64 odd_sep = 1'000;
    int abi_fd = 0; // keel-lint: ignore
    keel::unused(odd_sep, abi_fd);
    return 0;
}
")

file(WRITE "${WORK_DIR}/cfg_clean.cmake"
"set(KG_TARGET \"test_clean\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_COMPILER_PATH \"${COMPILER_PATH}\")
set(KG_COMPILER_ID \"${COMPILER_ID}\")
set(KG_STD_INC_DIRS \"${STD_INC_DIRS}\")
set(KG_ALLOW_HEADERS \"\")
set(KG_FORBID_HEADERS \"\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_COMPILE_DEFS \"KEEL_TEST_REQUIRED_DEF=1\")
set(KG_EXCLUDE_FILES \"\")
set(KG_HEADERS_DIRS \"${WORK_DIR}/include\")
set(KG_ALLOWED_INCLUDE_ROOTS \"${WORK_DIR}/include;${KEEL_INCLUDE_DIR}\")
set(KG_FILES
    \"${WORK_DIR}/include/myproj/clean.hpp\"
    \"${WORK_DIR}/include/myproj/helper.hpp\"
    \"${WORK_DIR}/src/clean.cpp\"
)
")

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DCONFIG_FILE=${WORK_DIR}/cfg_clean.cmake"
        "-DRUN_STANDALONE_HEADERS=OFF"
        "-DSTAMP_FILE=${WORK_DIR}/clean.stamp"
        "-DKEEL_GUIDELINES_VERBOSE=ON"
        -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT1
    ERROR_VARIABLE ERR1
    RESULT_VARIABLE RES1
)
if(NOT RES1 EQUAL 0)
    message(FATAL_ERROR "Case 1 (clean) failed unexpectedly:\n${OUT1}\n${ERR1}")
endif()
if(NOT "${OUT1}" MATCHES "checked=3, cached=0")
    message(FATAL_ERROR "Case 1 expected 'checked=3, cached=0', got:\n${OUT1}")
endif()

# ---------------------------------------------------------------------------
# Case 2: Incremental per-file cache (2nd run hits cache, 3rd re-checks 1 file)
# ---------------------------------------------------------------------------
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DCONFIG_FILE=${WORK_DIR}/cfg_clean.cmake"
        "-DRUN_STANDALONE_HEADERS=OFF"
        "-DSTAMP_FILE=${WORK_DIR}/clean.stamp"
        "-DKEEL_GUIDELINES_VERBOSE=ON"
        -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT2
    ERROR_VARIABLE ERR2
    RESULT_VARIABLE RES2
)
if(NOT RES2 EQUAL 0 OR NOT "${OUT2}" MATCHES "checked=0, cached=3")
    message(FATAL_ERROR "Case 2a (full cache hit) failed:\n${OUT2}\n${ERR2}")
endif()

file(APPEND "${WORK_DIR}/src/clean.cpp" "\n// appended comment changing size\n")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DCONFIG_FILE=${WORK_DIR}/cfg_clean.cmake"
        "-DRUN_STANDALONE_HEADERS=OFF"
        "-DSTAMP_FILE=${WORK_DIR}/clean.stamp"
        "-DKEEL_GUIDELINES_VERBOSE=ON"
        -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT3
    ERROR_VARIABLE ERR3
    RESULT_VARIABLE RES3
)
if(NOT RES3 EQUAL 0 OR NOT "${OUT3}" MATCHES "checked=1, cached=2")
    message(FATAL_ERROR "Case 2b (partial cache hit) failed:\n${OUT3}\n${ERR3}")
endif()

# ---------------------------------------------------------------------------
# Case 3: Multi-violation + exact line numbers across multiline comment,
#         empty line, and odd digit separator `1'000`
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad.cpp"
"#include <random>
/* multiline
   block comment */
keel::u64 n = 1'000;
std::mt19937 rng;

size_t bad_sz = 0;
int also_bad = 1;
")

file(WRITE "${WORK_DIR}/cfg_bad.cmake"
"set(KG_TARGET \"test_bad\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/\")
set(KG_FILES \"${WORK_DIR}/src/bad.cpp\")
")

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DCONFIG_FILE=${WORK_DIR}/cfg_bad.cmake"
        "-DRUN_STANDALONE_HEADERS=OFF"
        -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BAD
    ERROR_VARIABLE ERR_BAD
    RESULT_VARIABLE RES_BAD
)
set(COMB_BAD "${OUT_BAD}\n${ERR_BAD}")
if(RES_BAD EQUAL 0)
    message(FATAL_ERROR "Case 3 (bad.cpp) unexpectedly passed!")
endif()
foreach(NEED IN ITEMS "src/bad.cpp:1:" "src/bad.cpp:5:" "src/bad.cpp:7:" "src/bad.cpp:8:")
    string(FIND "${COMB_BAD}" "${NEED}" FPOS)
    if(FPOS EQUAL -1)
        message(FATAL_ERROR "Case 3 missing expected diagnostic '${NEED}' in output:\n${COMB_BAD}")
    endif()
endforeach()

# ---------------------------------------------------------------------------
# Case 4: BAN_RAW_INTS HEADERS_ONLY allows `int` in .cpp but rejects in .hpp
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/cpp_int.cpp"
"int legacy_cpp_fn() { return 0; }
")
file(WRITE "${WORK_DIR}/include/myproj/hdr_int.hpp"
"#pragma once
int bad_header_fn();
")

file(WRITE "${WORK_DIR}/cfg_hdr_only_pass.cmake"
"set(KG_TARGET \"test_hdr_only_pass\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"HEADERS_ONLY\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/include/myproj/clean.hpp\"
    \"${WORK_DIR}/src/cpp_int.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_hdr_only_pass.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_H1 ERROR_VARIABLE ERR_H1 RESULT_VARIABLE RES_H1
)
if(NOT RES_H1 EQUAL 0)
    message(FATAL_ERROR "Case 4a (HEADERS_ONLY pass) failed:\n${OUT_H1}\n${ERR_H1}")
endif()

file(WRITE "${WORK_DIR}/cfg_hdr_only_fail.cmake"
"set(KG_TARGET \"test_hdr_only_fail\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"HEADERS_ONLY\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/include/myproj/hdr_int.hpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_hdr_only_fail.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_H2 ERROR_VARIABLE ERR_H2 RESULT_VARIABLE RES_H2
)
if(RES_H2 EQUAL 0 OR NOT "${OUT_H2}\n${ERR_H2}" MATCHES "include/myproj/hdr_int.hpp:2:")
    message(FATAL_ERROR "Case 4b (HEADERS_ONLY fail) did not report hdr_int.hpp:2:\n${OUT_H2}\n${ERR_H2}")
endif()

# ---------------------------------------------------------------------------
# Case 5: STANDALONE_HEADERS ON with COMPILE_DEFINITIONS
# ---------------------------------------------------------------------------
file(REMOVE "${WORK_DIR}/include/myproj/hdr_int.hpp")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DCONFIG_FILE=${WORK_DIR}/cfg_clean.cmake"
        "-DRUN_STANDALONE_HEADERS=ON"
        -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_SA
    ERROR_VARIABLE ERR_SA
    RESULT_VARIABLE RES_SA
)
if(NOT RES_SA EQUAL 0)
    message(FATAL_ERROR "Case 5 (STANDALONE_HEADERS with COMPILE_DEFS) failed:\n${OUT_SA}\n${ERR_SA}")
endif()

# ---------------------------------------------------------------------------
# Case 6: BAN_RAW_FLOATS rejects float/double, allows keel::f32/f64 and keel-lint: ignore
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_float.cpp"
"#include <keel/core.h>
double bad_val = 1.0;
float bad_f = 2.0f;
keel::f64 ok_val = 3.0;
double ignored_val = 4.0; // keel-lint: ignore
")
file(WRITE "${WORK_DIR}/cfg_bad_float.cmake"
"set(KG_TARGET \"test_bad_float\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/bad_float.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_float.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BF ERROR_VARIABLE ERR_BF RESULT_VARIABLE RES_BF
)
set(COMBINED_BF "${OUT_BF}\n${ERR_BF}")
if(RES_BF EQUAL 0 OR NOT COMBINED_BF MATCHES "src/bad_float.cpp:2:" OR NOT COMBINED_BF MATCHES "src/bad_float.cpp:3:" OR COMBINED_BF MATCHES "src/bad_float.cpp:5:")
    message(FATAL_ERROR "Case 6 (BAN_RAW_FLOATS) failed:\n${COMBINED_BF}")
endif()

# ---------------------------------------------------------------------------
# Case 7: Non-standard math macros (_USE_MATH_DEFINES / M_PI) rejected
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_math_macro.cpp"
"#define _USE_MATH_DEFINES
#include <keel/math.h>
keel::f64 a = M_PI;
keel::f64 b = keel::kPi;
")
file(WRITE "${WORK_DIR}/cfg_bad_math.cmake"
"set(KG_TARGET \"test_bad_math\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/bad_math_macro.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_math.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BM ERROR_VARIABLE ERR_BM RESULT_VARIABLE RES_BM
)
set(COMBINED_BM "${OUT_BM}\n${ERR_BM}")
if(RES_BM EQUAL 0 OR NOT COMBINED_BM MATCHES "src/bad_math_macro.cpp:1:" OR NOT COMBINED_BM MATCHES "src/bad_math_macro.cpp:3:" OR COMBINED_BM MATCHES "src/bad_math_macro.cpp:4:")
    message(FATAL_ERROR "Case 7 (math macros) failed:\n${COMBINED_BM}")
endif()

# ---------------------------------------------------------------------------
# Case 8: Strict keel-only math / memcpy / limits / ~u64{0} / INFINITY / NAN
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_strict_keel.cpp"
"#include <cmath>
#include <keel/math.h>
#include <keel/memory.h>
void f(keel::f64* dst, const keel::f64* src) {
    keel::f64 a = std::floor(src[0]);
    std::memcpy(dst, src, sizeof(keel::f64));
    keel::u64 m1 = std::numeric_limits<keel::u64>::max();
    keel::u64 m2 = ~keel::u64{0};
    keel::f64 inf = INFINITY;
    keel::f64 ok = keel::floor(src[0]) + keel::kInf;
    keel::u64 okm = keel::Limits<keel::u64>::kMax;
    keel::unused(a, m1, m2, inf, ok, okm);
}
")
file(WRITE "${WORK_DIR}/cfg_bad_strict.cmake"
"set(KG_TARGET \"test_bad_strict\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/bad_strict_keel.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_strict.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BS ERROR_VARIABLE ERR_BS RESULT_VARIABLE RES_BS
)
set(COMBINED_BS "${OUT_BS}\n${ERR_BS}")
if(RES_BS EQUAL 0
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:1:"
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:5:"
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:6:"
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:7:"
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:8:"
    OR NOT COMBINED_BS MATCHES "src/bad_strict_keel.cpp:9:"
    OR COMBINED_BS MATCHES "src/bad_strict_keel.cpp:10:"
    OR COMBINED_BS MATCHES "src/bad_strict_keel.cpp:11:")
    message(FATAL_ERROR "Case 8 (strict keel rules) failed:\n${COMBINED_BS}")
endif()

# ---------------------------------------------------------------------------
# Case 9: Concurrency types must use keel::Atomic / keel::Thread / keel::Mutex
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_concurrency.cpp"
"#include <atomic>
#include <thread>
#include <mutex>
#include <keel/atomic.h>
#include <keel/sync.h>
#include <keel/thread.h>
void g() {
    std::atomic<keel::i32> a{0};
    std::mutex m;
    std::lock_guard<std::mutex> lk(m);
    std::thread t;
    keel::Atomic<keel::i32> ka{0};
    keel::Mutex km;
    keel::LockGuard<keel::Mutex> klk(km);
    keel::Thread kt;
    keel::unused(a, lk, t, ka, klk, kt);
}
")
file(WRITE "${WORK_DIR}/cfg_bad_conc.cmake"
"set(KG_TARGET \"test_bad_conc\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/bad_concurrency.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_conc.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BC ERROR_VARIABLE ERR_BC RESULT_VARIABLE RES_BC
)
set(COMBINED_BC "${OUT_BC}\n${ERR_BC}")
if(RES_BC EQUAL 0
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:1:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:2:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:3:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:8:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:9:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:10:"
    OR NOT COMBINED_BC MATCHES "src/bad_concurrency.cpp:11:"
    OR COMBINED_BC MATCHES "src/bad_concurrency.cpp:12:"
    OR COMBINED_BC MATCHES "src/bad_concurrency.cpp:13:"
    OR COMBINED_BC MATCHES "src/bad_concurrency.cpp:14:"
    OR COMBINED_BC MATCHES "src/bad_concurrency.cpp:15:")
    message(FATAL_ERROR "Case 9 (keel concurrency rules) failed:\n${COMBINED_BC}")
endif()

# ---------------------------------------------------------------------------
# Case 10: Algorithms, utilities, tuple/pair, traits, deque, charconv must use keel::*
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_stl_algo_util.cpp"
"#include <algorithm>
#include <numeric>
#include <tuple>
#include <utility>
#include <type_traits>
#include <deque>
#include <charconv>
#include <csignal>
#include <keel/core.h>
#include <keel/algo.h>
#include <keel/tuple.h>
#include <keel/os_signal.h>
void h() {
    auto a = std::min(1, 2);
    auto b = std::move(a);
    std::pair<keel::i32, keel::i32> p{1, 2};
    std::tuple<keel::i32, keel::i32> t{1, 2};
    keel::i32 arr[2] = {2, 1};
    std::sort(arr, arr + 2);
    std::iota(arr, arr + 2, 0);
    constexpr bool same = std::is_same_v<keel::i32, keel::i32>;
    std::deque<keel::i32> dq;
    keel::discard(std::raise(0));
    auto ka = keel::min(keel::i32{1}, keel::i32{2});
    auto kb = keel::move(ka);
    keel::Pair<keel::i32, keel::i32> kp{1, 2};
    keel::Tuple<keel::i32, keel::i32> kt{1, 2};
    keel::sort(arr, arr + 2);
    keel::iota(arr, arr + 2, keel::i32{0});
    constexpr bool ksame = keel::IsSame<keel::i32, keel::i32>;
    keel::discard(keel::os_signal_raise(keel::OsSignal::User1));
    keel::unused(b, p, t, same, dq);
    keel::unused(kb, kp, kt, ksame);
}
")
file(WRITE "${WORK_DIR}/cfg_bad_algo.cmake"
"set(KG_TARGET \"test_bad_algo\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_ALLOW_STDEXCEPT ON)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/bad_stl_algo_util.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_algo.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BA ERROR_VARIABLE ERR_BA RESULT_VARIABLE RES_BA
)
set(COMBINED_BA "${OUT_BA}\n${ERR_BA}")
if(RES_BA EQUAL 0
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:1:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:2:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:3:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:4:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:5:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:6:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:7:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:8:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:14:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:15:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:16:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:17:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:19:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:20:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:21:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:22:"
    OR NOT COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:23:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:24:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:25:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:26:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:27:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:28:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:29:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:30:"
    OR COMBINED_BA MATCHES "src/bad_stl_algo_util.cpp:31:")
    message(FATAL_ERROR "Case 10 (keel algo/util/tuple/traits rules) failed:\n${COMBINED_BA}")
endif()

# ---------------------------------------------------------------------------
# Case 11: Strict C stdlib headers/calls, using namespace std, arithmetic static_cast,
#          and no <cassert>/<cstring> in headers
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/include/myproj/bad_hdr_c.hpp"
"#pragma once
#include <cassert>
#include <cstring>
")
file(WRITE "${WORK_DIR}/src/bad_strict_c_and_cast.cpp"
"#include <cstdlib>
#include <cstdio>
#include <stdlib.h>
#include <ranges>
#include <keel/core.h>
using namespace std;
struct FakeAlloc { void (*free)(void*) = nullptr; };
void strict_fn(FakeAlloc* a, void* p, keel::f64 x) {
    void* q = malloc(16);
    ::free(q);
    printf(\"hi\");
    a->free(p);
    FakeAlloc fa;
    fa.free(p);
    keel::i32 bad_cast = static_cast<keel::i32>(x);
    keel::i32 ok_cast = keel::as<keel::i32>(x);
    void* ok_ptr = static_cast<void*>(p);
    bool ok_bool = static_cast<bool>(p);
    keel::unused(bad_cast, ok_cast, ok_ptr, ok_bool);
}
")
file(WRITE "${WORK_DIR}/cfg_bad_strict_c.cmake"
"set(KG_TARGET \"test_bad_strict_c\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/include/myproj/bad_hdr_c.hpp\"
    \"${WORK_DIR}/src/bad_strict_c_and_cast.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_strict_c.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BC2 ERROR_VARIABLE ERR_BC2 RESULT_VARIABLE RES_BC2
)
set(COMBINED_BC2 "${OUT_BC2}\n${ERR_BC2}")
if(RES_BC2 EQUAL 0
    OR NOT COMBINED_BC2 MATCHES "include/myproj/bad_hdr_c.hpp:2:"
    OR NOT COMBINED_BC2 MATCHES "include/myproj/bad_hdr_c.hpp:3:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:1:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:2:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:3:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:4:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:6:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:7:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:9:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:10:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:11:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:12:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:14:"
    OR NOT COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:15:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:16:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:17:"
    OR COMBINED_BC2 MATCHES "src/bad_strict_c_and_cast.cpp:18:")
    message(FATAL_ERROR "Case 11 (strict C stdlib / static_cast / header rules) failed:\n${COMBINED_BC2}")
endif()

# ---------------------------------------------------------------------------
# Case 12: BAN_PLATFORM_MACROS ON rejects #ifdef _WIN32 / __APPLE__ / __linux__
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/src/bad_plat_macro.cpp"
"#include <keel/core.h>
void check_os() {
#if defined(_WIN32)
    keel::i32 a = 1;
    keel::unused(a);
#elif defined(__APPLE__)
    keel::i32 b = 2;
    keel::unused(b);
#endif
    const char* s = \"_WIN32 inside string literal is allowed\";
    keel::unused(s);
}
")
file(WRITE "${WORK_DIR}/cfg_bad_plat.cmake"
"set(KG_TARGET \"test_bad_plat\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_BAN_PLATFORM_MACROS \"ALL\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/src/bad_plat_macro.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_bad_plat.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_BP ERROR_VARIABLE ERR_BP RESULT_VARIABLE RES_BP
)
set(COMBINED_BP "${OUT_BP}\n${ERR_BP}")
if(RES_BP EQUAL 0
    OR NOT COMBINED_BP MATCHES "src/bad_plat_macro.cpp:3: forbidden platform macro '_WIN32'"
    OR NOT COMBINED_BP MATCHES "src/bad_plat_macro.cpp:6: forbidden platform macro '__APPLE__'"
    OR COMBINED_BP MATCHES "src/bad_plat_macro.cpp:10:")
    message(FATAL_ERROR "Case 12 (BAN_PLATFORM_MACROS) failed:\n${COMBINED_BP}")
endif()

# ---------------------------------------------------------------------------
# Case 13: BAN_VOID_CAST rejects (void) and static_cast<void> while allowing
#          keel::unused, keel::discard, [[maybe_unused]], and C fn(void)
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/include/myproj/void_hdr.hpp"
"#pragma once
#include <keel/core.h>
[[nodiscard]] inline keel::i32 get_val() noexcept { return 42; }
inline void ok_void_param(void) noexcept {}
inline void bad_hdr_void() {
    (void)get_val();
}
")
file(WRITE "${WORK_DIR}/src/void_test.cpp"
"#include <keel/core.h>
[[nodiscard]] keel::i32 produce() noexcept { return 1; }
extern \"C\" void c_abi_fn(void);
void ok_cb(void (*cb)(void) noexcept) noexcept { keel::unused(cb); }
void bad_voids([[maybe_unused]] keel::i32 ok_arg, keel::i32 x) {
    keel::unused(ok_arg);
    keel::discard(produce());
    (void)x;
    if (x > 0) (void)produce(); else (void)produce();
    ((void)0);
    static_cast<void>(x);
    static_cast<void>(produce());
    (void)x; // keel-lint: ignore
    const char* lit = \"(void)x static_cast<void>(0)\";
    keel::unused(lit);
}
")

file(WRITE "${WORK_DIR}/cfg_void_all.cmake"
"set(KG_TARGET \"test_void_all\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_BAN_VOID_CAST \"ALL\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/include/myproj/void_hdr.hpp\"
    \"${WORK_DIR}/src/void_test.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_void_all.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_VA ERROR_VARIABLE ERR_VA RESULT_VARIABLE RES_VA
)
set(COMBINED_VA "${OUT_VA}\n${ERR_VA}")
if(RES_VA EQUAL 0
    OR NOT COMBINED_VA MATCHES "include/myproj/void_hdr\\.hpp:6: forbidden void cast"
    OR COMBINED_VA MATCHES "include/myproj/void_hdr\\.hpp:4:"
    OR NOT COMBINED_VA MATCHES "src/void_test\\.cpp:8: forbidden void cast"
    OR NOT COMBINED_VA MATCHES "src/void_test\\.cpp:9: forbidden void cast"
    OR NOT COMBINED_VA MATCHES "src/void_test\\.cpp:10: forbidden void cast"
    OR NOT COMBINED_VA MATCHES "src/void_test\\.cpp:11: forbidden void cast"
    OR NOT COMBINED_VA MATCHES "src/void_test\\.cpp:12: forbidden void cast"
    OR COMBINED_VA MATCHES "src/void_test\\.cpp:3:"
    OR COMBINED_VA MATCHES "src/void_test\\.cpp:4:"
    OR COMBINED_VA MATCHES "src/void_test\\.cpp:7:"
    OR COMBINED_VA MATCHES "src/void_test\\.cpp:13:"
    OR COMBINED_VA MATCHES "src/void_test\\.cpp:14:")
    message(FATAL_ERROR "Case 13a (BAN_VOID_CAST ALL) failed:\n${COMBINED_VA}")
endif()

file(WRITE "${WORK_DIR}/src/void_cpp_only.cpp"
"#include <keel/core.h>
void legacy_fn(keel::i32 v) { (void)v; }
")
file(WRITE "${WORK_DIR}/cfg_void_hdr_only.cmake"
"set(KG_TARGET \"test_void_hdr_only\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_BAN_VOID_CAST \"HEADERS_ONLY\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/src/void_cpp_only.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_void_hdr_only.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_VH ERROR_VARIABLE ERR_VH RESULT_VARIABLE RES_VH
)
if(NOT RES_VH EQUAL 0)
    message(FATAL_ERROR "Case 13b (BAN_VOID_CAST HEADERS_ONLY) unexpectedly failed on .cpp:\n${OUT_VH}\n${ERR_VH}")
endif()

# Case 13c: BAN_VOID_CAST defaults to ALL when omitted
file(WRITE "${WORK_DIR}/cfg_void_default.cmake"
"set(KG_TARGET \"test_void_default\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/src/void_cpp_only.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_void_default.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_VD ERROR_VARIABLE ERR_VD RESULT_VARIABLE RES_VD
)
set(COMBINED_VD "${OUT_VD}\n${ERR_VD}")
if(RES_VD EQUAL 0 OR NOT COMBINED_VD MATCHES "src/void_cpp_only\\.cpp:2: forbidden void cast")
    message(FATAL_ERROR "Case 13c (BAN_VOID_CAST default ALL) failed:\n${COMBINED_VD}")
endif()

# Case 13d: BAN_VOID_CAST OFF permits legacy void casts
file(WRITE "${WORK_DIR}/cfg_void_off.cmake"
"set(KG_TARGET \"test_void_off\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_FLOATS \"ALL\")
set(KG_BAN_ARITHMETIC_STATIC_CAST \"ALL\")
set(KG_BAN_VOID_CAST \"OFF\")
set(KG_ALLOW_STDEXCEPT OFF)
set(KG_ALLOW_STDEXCEPT_IN_HEADERS OFF)
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES
    \"${WORK_DIR}/include/myproj/void_hdr.hpp\"
    \"${WORK_DIR}/src/void_test.cpp\"
)
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_void_off.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_VO ERROR_VARIABLE ERR_VO RESULT_VARIABLE RES_VO
)
if(NOT RES_VO EQUAL 0)
    message(FATAL_ERROR "Case 13d (BAN_VOID_CAST OFF) unexpectedly failed:\n${OUT_VO}\n${ERR_VO}")
endif()

# ---------------------------------------------------------------------------
# Case 14: BAN_RAW_NEW_DELETE allows placement new & `= delete;`, rejects raw new/delete & platform allocs
# ---------------------------------------------------------------------------
file(WRITE "${WORK_DIR}/include/myproj/new_clean.hpp"
"#pragma once
#include <new>
#include <keel/core.h>

struct PlacementOk {
    PlacementOk() = default;
    PlacementOk(const PlacementOk&) = delete;
    PlacementOk& operator=(const PlacementOk&) =
        delete;
    static void* operator new(keel::usize) = delete;
    static void* operator new[](keel::usize) noexcept = delete;
    static void operator delete(void*) noexcept = delete;
    static void operator delete[](void*) =
        delete;

    static PlacementOk* construct_at(void* mem) noexcept {
        keel::usize new_cap = 1;
        bool is_deleted = false;
        keel::unused(new_cap, is_deleted);
        return ::new (mem) PlacementOk();
    }
};
")

file(WRITE "${WORK_DIR}/src/new_bad.cpp"
"#include <myproj/new_clean.hpp>

void bad_allocs() {
    auto* p = new keel::i32(1);
    auto* arr = new keel::i32[8];
    delete p;
    delete[] arr;
    void* raw = _aligned_malloc(64, 64);
    _aligned_free(raw);
}
struct BadCustomNew {
    static void* operator new(keel::usize sz) { return nullptr; }
};
")

file(WRITE "${WORK_DIR}/cfg_new_clean.cmake"
"set(KG_TARGET \"test_new_clean\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_BAN_RAW_NEW_DELETE \"ALL\")
set(KG_ALLOW_HEADERS \"new\")
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/include/myproj/new_clean.hpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_new_clean.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_NC ERROR_VARIABLE ERR_NC RESULT_VARIABLE RES_NC
)
if(NOT RES_NC EQUAL 0)
    message(FATAL_ERROR "Case 14a (placement new + = delete clean) failed:\n${OUT_NC}\n${ERR_NC}")
endif()

file(WRITE "${WORK_DIR}/cfg_new_bad.cmake"
"set(KG_TARGET \"test_new_bad\")
set(KG_SCOPE \"ALL\")
set(KG_BAN_STL ON)
set(KG_BAN_RAW_INTS \"ALL\")
set(KG_ALLOW_HEADERS \"new\")
set(KG_SOURCE_ROOT \"${WORK_DIR}\")
set(KG_BINARY_DIR \"${WORK_DIR}/bin\")
set(KG_ALLOWED_ANGLE_PREFIXES \"keel/;myproj/\")
set(KG_FILES \"${WORK_DIR}/src/new_bad.cpp\")
")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCONFIG_FILE=${WORK_DIR}/cfg_new_bad.cmake" "-DRUN_STANDALONE_HEADERS=OFF" -P "${CHECK_SCRIPT}"
    OUTPUT_VARIABLE OUT_NB ERROR_VARIABLE ERR_NB RESULT_VARIABLE RES_NB
)
set(COMBINED_NB "${OUT_NB}\n${ERR_NB}")
if(RES_NB EQUAL 0)
    message(FATAL_ERROR "Case 14b (BAN_RAW_NEW_DELETE) unexpectedly passed!")
endif()
foreach(NEED IN ITEMS "src/new_bad.cpp:4:" "src/new_bad.cpp:5:" "src/new_bad.cpp:6:" "src/new_bad.cpp:7:" "src/new_bad.cpp:8:" "src/new_bad.cpp:9:" "src/new_bad.cpp:12:")
    string(FIND "${COMBINED_NB}" "${NEED}" NPOS)
    if(NPOS EQUAL -1)
        message(FATAL_ERROR "Case 14b missing expected diagnostic '${NEED}':\n${COMBINED_NB}")
    endif()
endforeach()

message(STATUS "All KeelGuidelines self-tests passed.")
