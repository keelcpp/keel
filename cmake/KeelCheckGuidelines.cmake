# ==============================================================================
# KeelCheckGuidelines.cmake
# Standalone CMake script (`cmake -DCONFIG_FILE=... -P KeelCheckGuidelines.cmake`)
# enforcing keel & downstream ecosystem coding guidelines:
#   1. Zero-STL & zero-<cstdint>/<cstddef> include discipline (with C++ <exception> allowed)
#   2. Fixed-width & pointer-sized keel::* integer discipline (no raw int/size_t/uint32_t)
#   3. Header hygiene (no `using namespace` in headers; angle-bracket project prefixes)
#   4. Per-file mtime/size incremental cache + full multi-violation reporting with file:line
#   5. Optional standalone header compilation & transitive system-header leak check
# ==============================================================================

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED CONFIG_FILE OR NOT EXISTS "${CONFIG_FILE}")
    message(FATAL_ERROR "KeelCheckGuidelines.cmake: CONFIG_FILE must point to an existing config file.")
endif()

include("${CONFIG_FILE}")

# Normalize KG_BAN_RAW_INTS to ALL / HEADERS_ONLY / OFF (backward-compatible with ON/OFF)
if(NOT DEFINED KG_BAN_RAW_INTS)
    set(_BAN_RAW_INTS_MODE "ALL")
else()
    string(TOUPPER "${KG_BAN_RAW_INTS}" _BRI_UPPER)
    if(_BRI_UPPER STREQUAL "ON" OR _BRI_UPPER STREQUAL "TRUE" OR _BRI_UPPER STREQUAL "1" OR _BRI_UPPER STREQUAL "ALL")
        set(_BAN_RAW_INTS_MODE "ALL")
    elseif(_BRI_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_RAW_INTS_MODE "HEADERS_ONLY")
    else()
        set(_BAN_RAW_INTS_MODE "OFF")
    endif()
endif()

# Normalize KG_BAN_RAW_FLOATS to ALL / HEADERS_ONLY / OFF
if(NOT DEFINED KG_BAN_RAW_FLOATS)
    set(_BAN_RAW_FLOATS_MODE "ALL")
else()
    string(TOUPPER "${KG_BAN_RAW_FLOATS}" _BRF_UPPER)
    if(_BRF_UPPER STREQUAL "ON" OR _BRF_UPPER STREQUAL "TRUE" OR _BRF_UPPER STREQUAL "1" OR _BRF_UPPER STREQUAL "ALL")
        set(_BAN_RAW_FLOATS_MODE "ALL")
    elseif(_BRF_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_RAW_FLOATS_MODE "HEADERS_ONLY")
    else()
        set(_BAN_RAW_FLOATS_MODE "OFF")
    endif()
endif()

# Normalize KG_BAN_ARITHMETIC_STATIC_CAST to ALL / HEADERS_ONLY / OFF
if(NOT DEFINED KG_BAN_ARITHMETIC_STATIC_CAST)
    set(_BAN_ARITH_CAST_MODE "ALL")
else()
    string(TOUPPER "${KG_BAN_ARITHMETIC_STATIC_CAST}" _BAC_UPPER)
    if(_BAC_UPPER STREQUAL "ON" OR _BAC_UPPER STREQUAL "TRUE" OR _BAC_UPPER STREQUAL "1" OR _BAC_UPPER STREQUAL "ALL")
        set(_BAN_ARITH_CAST_MODE "ALL")
    elseif(_BAC_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_ARITH_CAST_MODE "HEADERS_ONLY")
    else()
        set(_BAN_ARITH_CAST_MODE "OFF")
    endif()
endif()

# Normalize KG_BAN_VOID_CAST to ALL / HEADERS_ONLY / OFF
if(NOT DEFINED KG_BAN_VOID_CAST)
    set(_BAN_VOID_CAST_MODE "ALL")
else()
    string(TOUPPER "${KG_BAN_VOID_CAST}" _BVC_UPPER)
    if(_BVC_UPPER STREQUAL "ON" OR _BVC_UPPER STREQUAL "TRUE" OR _BVC_UPPER STREQUAL "1" OR _BVC_UPPER STREQUAL "ALL")
        set(_BAN_VOID_CAST_MODE "ALL")
    elseif(_BVC_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_VOID_CAST_MODE "HEADERS_ONLY")
    else()
        set(_BAN_VOID_CAST_MODE "OFF")
    endif()
endif()

# Normalize KG_BAN_RAW_NEW_DELETE to ALL / HEADERS_ONLY / OFF
if(NOT DEFINED KG_BAN_RAW_NEW_DELETE)
    set(_BAN_RAW_NEW_MODE "ALL")
else()
    string(TOUPPER "${KG_BAN_RAW_NEW_DELETE}" _BRN_UPPER)
    if(_BRN_UPPER STREQUAL "ON" OR _BRN_UPPER STREQUAL "TRUE" OR _BRN_UPPER STREQUAL "1" OR _BRN_UPPER STREQUAL "ALL")
        set(_BAN_RAW_NEW_MODE "ALL")
    elseif(_BRN_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_RAW_NEW_MODE "HEADERS_ONLY")
    else()
        set(_BAN_RAW_NEW_MODE "OFF")
    endif()
endif()

# Normalize KG_BAN_PLATFORM_MACROS to ALL / HEADERS_ONLY / OFF (defaults to OFF for OS-abstraction layers)
if(NOT DEFINED KG_BAN_PLATFORM_MACROS)
    set(_BAN_PLAT_MACROS_MODE "OFF")
else()
    string(TOUPPER "${KG_BAN_PLATFORM_MACROS}" _BPM_UPPER)
    if(_BPM_UPPER STREQUAL "ON" OR _BPM_UPPER STREQUAL "TRUE" OR _BPM_UPPER STREQUAL "1" OR _BPM_UPPER STREQUAL "ALL")
        set(_BAN_PLAT_MACROS_MODE "ALL")
    elseif(_BPM_UPPER STREQUAL "HEADERS_ONLY")
        set(_BAN_PLAT_MACROS_MODE "HEADERS_ONLY")
    else()
        set(_BAN_PLAT_MACROS_MODE "OFF")
    endif()
endif()

if(NOT DEFINED KG_ALLOWED_ANGLE_PREFIXES)
    set(KG_ALLOWED_ANGLE_PREFIXES "keel/")
endif()

# Strip C++11 raw string literals `R"delim(...)delim"` in O(N), preserving newline count
function(keel_strip_raw_strings INPUT_TEXT OUT_VAR)
    set(ACCUM "")
    set(REM "${INPUT_TEXT}")
    while(TRUE)
        string(FIND "${REM}" "R\"" POS)
        if(POS EQUAL -1)
            string(APPEND ACCUM "${REM}")
            break()
        endif()

        # Ensure `R` is not preceded by an identifier character (except valid prefixes u8, u, U, L)
        set(IS_RAW_PREFIX TRUE)
        if(POS GREATER 0)
            math(EXPR PREV1 "${POS} - 1")
            string(SUBSTRING "${REM}" ${PREV1} 1 CH1)
            if(CH1 MATCHES "[A-Za-z0-9_]")
                set(IS_RAW_PREFIX FALSE)
                if(CH1 STREQUAL "u" OR CH1 STREQUAL "U" OR CH1 STREQUAL "L")
                    if(PREV1 EQUAL 0)
                        set(IS_RAW_PREFIX TRUE)
                    else()
                        math(EXPR PREV2 "${PREV1} - 1")
                        string(SUBSTRING "${REM}" ${PREV2} 1 CH2)
                        if(NOT CH2 MATCHES "[A-Za-z0-9_]")
                            set(IS_RAW_PREFIX TRUE)
                        endif()
                    endif()
                elseif(CH1 STREQUAL "8" AND POS GREATER 1)
                    math(EXPR PREV2 "${POS} - 2")
                    string(SUBSTRING "${REM}" ${PREV2} 1 CH2)
                    if(CH2 STREQUAL "u")
                        if(PREV2 EQUAL 0)
                            set(IS_RAW_PREFIX TRUE)
                        else()
                            math(EXPR PREV3 "${POS} - 3")
                            string(SUBSTRING "${REM}" ${PREV3} 1 CH3)
                            if(NOT CH3 MATCHES "[A-Za-z0-9_]")
                                set(IS_RAW_PREFIX TRUE)
                            endif()
                        endif()
                    endif()
                endif()
            endif()
        endif()

        math(EXPR DELIM_START "${POS} + 2")
        if(NOT IS_RAW_PREFIX)
            string(SUBSTRING "${REM}" 0 ${DELIM_START} SKIP_HEAD)
            string(APPEND ACCUM "${SKIP_HEAD}")
            string(SUBSTRING "${REM}" ${DELIM_START} -1 REM)
            continue()
        endif()

        string(SUBSTRING "${REM}" ${DELIM_START} -1 AFTER_RQUOTE)
        string(FIND "${AFTER_RQUOTE}" "(" REL_OPEN_PAREN)
        if(REL_OPEN_PAREN EQUAL -1)
            string(APPEND ACCUM "${REM}")
            break()
        endif()

        if(REL_OPEN_PAREN GREATER 16)
            string(SUBSTRING "${REM}" 0 ${DELIM_START} SKIP_HEAD)
            string(APPEND ACCUM "${SKIP_HEAD}")
            string(SUBSTRING "${REM}" ${DELIM_START} -1 REM)
            continue()
        endif()

        if(REL_OPEN_PAREN GREATER 0)
            string(SUBSTRING "${AFTER_RQUOTE}" 0 ${REL_OPEN_PAREN} DELIM)
            if(DELIM MATCHES "[ \t\r\n\\\\)]")
                string(SUBSTRING "${REM}" 0 ${DELIM_START} SKIP_HEAD)
                string(APPEND ACCUM "${SKIP_HEAD}")
                string(SUBSTRING "${REM}" ${DELIM_START} -1 REM)
                continue()
            endif()
        else()
            set(DELIM "")
        endif()

        set(CLOSER ")${DELIM}\"")
        math(EXPR BODY_OFFSET "${REL_OPEN_PAREN} + 1")
        string(SUBSTRING "${AFTER_RQUOTE}" ${BODY_OFFSET} -1 BODY_AND_REST)
        string(FIND "${BODY_AND_REST}" "${CLOSER}" REL_CLOSE_POS)
        if(REL_CLOSE_POS EQUAL -1)
            string(APPEND ACCUM "${REM}")
            break()
        endif()

        string(SUBSTRING "${REM}" 0 ${POS} PREFIX_PART)
        string(SUBSTRING "${BODY_AND_REST}" 0 ${REL_CLOSE_POS} RAW_BODY)
        string(REGEX REPLACE "[^\n]+" "" RAW_NLS "${RAW_BODY}")
        string(APPEND ACCUM "${PREFIX_PART}\"\"${RAW_NLS}")

        string(LENGTH "${CLOSER}" CLOSER_LEN)
        math(EXPR REST_OFFSET "${REL_CLOSE_POS} + ${CLOSER_LEN}")
        string(SUBSTRING "${BODY_AND_REST}" ${REST_OFFSET} -1 REM)
    endwhile()

    set(${OUT_VAR} "${ACCUM}" PARENT_SCOPE)
endfunction()

# Strip C++14 numeric digit separators (e.g. `1'000'000`, `0xFF'AA`) before char-literal matching,
# without ever touching char literals (`'a'`, `u8'0'`) or words (`"don't"`).
function(keel_strip_digit_separators INPUT_TEXT OUT_VAR)
    set(TXT "${INPUT_TEXT}")
    string(FIND "${TXT}" "'" HAS_APOS)
    if(NOT HAS_APOS EQUAL -1)
        while(TXT MATCHES "(^|[^A-Za-z0-9_])[0-9][0-9A-Za-z_]*'[0-9A-Za-z_]")
            string(REGEX REPLACE
                "((^|[^A-Za-z0-9_])[0-9][0-9A-Za-z_]*)'([0-9A-Za-z_])"
                "\\1\\3"
                TXT
                "${TXT}"
            )
        endwhile()
    endif()
    set(${OUT_VAR} "${TXT}" PARENT_SCOPE)
endfunction()

# Strip comments, strings, and char literals while preserving exact line numbers (slow-path used
# when a file has multiline block comments and at least one violation to report with file:line).
function(keel_clean_preserve_lines INPUT_TEXT OUT_VAR)
    set(ACCUM "")
    set(REM "${INPUT_TEXT}")
    set(TOKEN_RX "(/\\*[^*]*\\*+([^/*][^*]*\\*+)*/|//[^\n]*|\"[^\"\\\\]*(\\\\.[^\"\\\\]*)*\"|'[^'\\\\]*(\\\\.[^'\\\\]*)*')")
    while(TRUE)
        string(REGEX MATCH "${TOKEN_RX}" MATCHED "${REM}")
        if(MATCHED STREQUAL "")
            string(APPEND ACCUM "${REM}")
            break()
        endif()
        string(FIND "${REM}" "${MATCHED}" MPOS)
        if(MPOS GREATER 0)
            string(SUBSTRING "${REM}" 0 ${MPOS} HEAD)
            string(APPEND ACCUM "${HEAD}")
        endif()
        string(REGEX REPLACE "[^\n]+" "" MATCH_NLS "${MATCHED}")
        string(APPEND ACCUM " ${MATCH_NLS}")
        string(LENGTH "${MATCHED}" MLEN)
        math(EXPR NEXT_POS "${MPOS} + ${MLEN}")
        string(SUBSTRING "${REM}" ${NEXT_POS} -1 REM)
    endwhile()
    set(${OUT_VAR} "${ACCUM}" PARENT_SCOPE)
endfunction()

# Strip embedded Emscripten JS bodies (`EM_JS`, `EM_ASYNC_JS`, `EM_ASM*`) preserving exact line numbers.
function(keel_strip_emscripten_js INPUT_TEXT OUT_VAR)
    string(FIND "${INPUT_TEXT}" "EM_" _HAS_EM)
    if(_HAS_EM EQUAL -1)
        set(${OUT_VAR} "${INPUT_TEXT}" PARENT_SCOPE)
        return()
    endif()

    set(_ACCUM "")
    set(_REM "${INPUT_TEXT}")
    set(_EM_RX "(^|[^A-Za-z0-9_])(MAIN_THREAD_ASYNC_|MAIN_THREAD_)?EM_(ASYNC_JS|JS|ASM(_INT|_PTR|_DOUBLE|_ARGS)?)[ \t\n]*\\(")
    while(TRUE)
        string(REGEX MATCH "${_EM_RX}" _EM_MATCH "${_REM}")
        if(_EM_MATCH STREQUAL "")
            string(APPEND _ACCUM "${_REM}")
            break()
        endif()
        string(FIND "${_REM}" "${_EM_MATCH}" _MPOS)
        string(LENGTH "${_EM_MATCH}" _MLEN)
        math(EXPR _AFTER_POS "${_MPOS} + ${_MLEN}")
        string(SUBSTRING "${_REM}" 0 ${_AFTER_POS} _HEAD_PART)
        string(APPEND _ACCUM "${_HEAD_PART}")
        string(SUBSTRING "${_REM}" ${_AFTER_POS} -1 _REM)

        string(FIND "${_REM}" "{" _OBRACE)
        if(_OBRACE EQUAL -1 OR _OBRACE GREATER 512)
            continue()
        endif()

        math(EXPR _BODY_START "${_OBRACE} + 1")
        string(SUBSTRING "${_REM}" 0 ${_BODY_START} _SIG_PART)
        string(APPEND _ACCUM "${_SIG_PART}")
        string(SUBSTRING "${_REM}" ${_BODY_START} -1 _REM)

        string(FIND "${_REM}" "\n" _FIRST_NL)
        if(NOT _FIRST_NL EQUAL -1)
            string(SUBSTRING "${_REM}" 0 ${_FIRST_NL} _REST_LINE)
            if(_REST_LINE MATCHES "^[ \t]*//[ \t]*keel-lint:[ \t]*ignore")
                string(APPEND _ACCUM "${_REST_LINE}")
                string(SUBSTRING "${_REM}" ${_FIRST_NL} -1 _REM)
            endif()
        endif()

        set(_DEPTH 1)
        while(_DEPTH GREATER 0)
            string(FIND "${_REM}" "{" _NEXT_OPEN)
            string(FIND "${_REM}" "}" _NEXT_CLOSE)
            if(_NEXT_CLOSE EQUAL -1)
                string(APPEND _ACCUM "${_REM}")
                set(_REM "")
                break()
            endif()
            if(NOT _NEXT_OPEN EQUAL -1 AND _NEXT_OPEN LESS _NEXT_CLOSE)
                math(EXPR _ADV "${_NEXT_OPEN} + 1")
                string(SUBSTRING "${_REM}" 0 ${_ADV} _SEG)
                string(REGEX REPLACE "[^\n]+" "" _SEG_NLS "${_SEG}")
                string(APPEND _ACCUM "${_SEG_NLS}")
                string(SUBSTRING "${_REM}" ${_ADV} -1 _REM)
                math(EXPR _DEPTH "${_DEPTH} + 1")
            else()
                string(SUBSTRING "${_REM}" 0 ${_NEXT_CLOSE} _SEG)
                string(REGEX REPLACE "[^\n]+" "" _SEG_NLS "${_SEG}")
                string(APPEND _ACCUM "${_SEG_NLS}")
                math(EXPR _ADV "${_NEXT_CLOSE} + 1")
                string(SUBSTRING "${_REM}" ${_ADV} -1 _REM)
                math(EXPR _DEPTH "${_DEPTH} - 1")
                if(_DEPTH EQUAL 0)
                    string(APPEND _ACCUM "}")
                endif()
            endif()
        endwhile()
    endwhile()

    set(${OUT_VAR} "${_ACCUM}" PARENT_SCOPE)
endfunction()

# Prepare preprocessed code for scanning: normalize CRLF, strip `// keel-lint: ignore` lines,
# raw strings, digit separators, and UDL boilerplate.
function(keel_preprocess_source RAW_INPUT OUT_NO_RAW OUT_PRE_CLEAN)
    string(REPLACE "\r\n" "\n" NORM "${RAW_INPUT}")
    string(REPLACE "\r" "\n" NORM "${NORM}")

    # 0. Strip embedded Emscripten JavaScript bodies (`EM_JS`, `EM_ASYNC_JS`, `EM_ASM*`) BEFORE
    #    per-line `// keel-lint: ignore` so ignoring the `EM_JS(...)` header line never orphans the JS body.
    keel_strip_emscripten_js("${NORM}" NORM)

    # 1. Honor per-line `// keel-lint: ignore` escape hatch (preserving line count)
    string(FIND "${NORM}" "keel-lint:" HAS_LINT_PRAGMA)
    if(NOT HAS_LINT_PRAGMA EQUAL -1)
        string(REGEX REPLACE "[^\n]*//[ \t]*keel-lint:[ \t]*ignore[^\n]*" "" NORM "${NORM}")
    endif()

    # 2. Strip raw string literals `R"delim(...)delim"` (preserving newlines)
    string(FIND "${NORM}" "R\"" HAS_RAW_STR)
    if(NOT HAS_RAW_STR EQUAL -1)
        keel_strip_raw_strings("${NORM}" NO_RAW)
    else()
        set(NO_RAW "${NORM}")
    endif()

    # 3. Strip C++14 numeric digit separators (`1'000`) before char-literal stripping
    keel_strip_digit_separators("${NO_RAW}" NO_SEP)

    # 4. Allow ISO C++ standard-mandated UDL signatures (`operator""_foo(unsigned long long)`)
    string(REGEX REPLACE
        "operator[ \t]*\"\"[ \t]*_[A-Za-z0-9_]*[ \t]*\\([ \t]*(unsigned[ \t]+long[ \t]+long|long[ \t]+double)([^)]*)\\)"
        "operator_udl()"
        PRE_CLEAN
        "${NO_SEP}"
    )

    set(${OUT_NO_RAW} "${NO_RAW}" PARENT_SCOPE)
    set(${OUT_PRE_CLEAN} "${PRE_CLEAN}" PARENT_SCOPE)
endfunction()

function(keel_is_allowed_angle_header INC_NAME OUT_ALLOWED)
    if(INC_NAME IN_LIST ALLOWED_HEADER_STD_INCLUDES)
        set(${OUT_ALLOWED} TRUE PARENT_SCOPE)
        return()
    endif()
    foreach(_PFX IN LISTS KG_ALLOWED_ANGLE_PREFIXES)
        if(NOT _PFX STREQUAL "")
            string(FIND "${INC_NAME}" "${_PFX}" _POS)
            if(_POS EQUAL 0)
                set(${OUT_ALLOWED} TRUE PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()
    set(${OUT_ALLOWED} FALSE PARENT_SCOPE)
endfunction()

set(ALLOWED_HEADER_STD_INCLUDES
    "exception"
    "initializer_list"
    "new"
)
if(KG_ALLOW_STDEXCEPT_IN_HEADERS)
    list(APPEND ALLOWED_HEADER_STD_INCLUDES "stdexcept")
endif()
if(KG_ALLOW_HEADERS)
    list(APPEND ALLOWED_HEADER_STD_INCLUDES ${KG_ALLOW_HEADERS})
endif()

set(FORBIDDEN_CPP_STD_INCLUDES
    "algorithm"
    "any"
    "array"
    "assert.h"
    "atomic"
    "barrier"
    "bit"
    "bitset"
    "cassert"
    "cctype"
    "cerrno"
    "cfenv"
    "cfloat"
    "charconv"
    "chrono"
    "cinttypes"
    "climits"
    "clocale"
    "cmath"
    "codecvt"
    "compare"
    "complex"
    "complex.h"
    "concepts"
    "condition_variable"
    "coroutine"
    "csetjmp"
    "csignal"
    "cstdarg"
    "cstdbool"
    "cstddef"
    "cstdint"
    "cstdio"
    "cstdlib"
    "cstring"
    "ctime"
    "ctype.h"
    "cuchar"
    "cwchar"
    "cwctype"
    "deque"
    "errno.h"
    "execution"
    "expected"
    "fenv.h"
    "filesystem"
    "flat_map"
    "flat_set"
    "float.h"
    "format"
    "forward_list"
    "fstream"
    "functional"
    "future"
    "generator"
    "inttypes.h"
    "iomanip"
    "ios"
    "iosfwd"
    "iostream"
    "istream"
    "iterator"
    "latch"
    "limits"
    "limits.h"
    "list"
    "locale"
    "map"
    "math.h"
    "mdspan"
    "memory"
    "memory_resource"
    "mutex"
    "numbers"
    "numeric"
    "optional"
    "ostream"
    "print"
    "queue"
    "random"
    "ranges"
    "ratio"
    "regex"
    "scoped_allocator"
    "semaphore"
    "set"
    "setjmp.h"
    "shared_mutex"
    "signal.h"
    "source_location"
    "span"
    "spanstream"
    "sstream"
    "stack"
    "stdarg.h"
    "stdbool.h"
    "stddef.h"
    "stdfloat"
    "stdint.h"
    "stdio.h"
    "stdlib.h"
    "stop_token"
    "streambuf"
    "string"
    "string.h"
    "string_view"
    "strstream"
    "syncstream"
    "system_error"
    "tgmath.h"
    "thread"
    "time.h"
    "tuple"
    "type_traits"
    "typeindex"
    "typeinfo"
    "uchar.h"
    "unordered_map"
    "unordered_set"
    "utility"
    "valarray"
    "variant"
    "vector"
    "wchar.h"
    "wctype.h"
)
if(NOT KG_ALLOW_STDEXCEPT)
    list(APPEND FORBIDDEN_CPP_STD_INCLUDES "stdexcept")
endif()
if(KG_ALLOW_HEADERS)
    list(REMOVE_ITEM FORBIDDEN_CPP_STD_INCLUDES ${KG_ALLOW_HEADERS})
endif()

set(FORBIDDEN_STD_TYPES_BASE
    "string|wstring|u8string|string_view|vector|deque|list|forward_list|queue|priority_queue|stack|bitset|span|optional|nullopt|array|function|unique_ptr|shared_ptr|weak_ptr|variant|monostate|any|expected|unordered_map|unordered_set|map|set|source_location|type_index|chrono|complex|pmr|memory_resource|numeric_limits|bit_cast|bit_width|bit_ceil|bit_floor|has_single_bit|countl_zero|countl_one|countr_zero|countr_one|popcount|rotl|rotr|byteswap|endian|malloc|calloc|realloc|free|printf|fprintf|sprintf|snprintf|vsnprintf|puts|putchar|fopen|fclose|fread|fwrite|fflush|remove|rename|cout|cerr|clog|cin|endl|ifstream|ofstream|fstream|stringstream|istringstream|ostringstream|ios|regex|smatch|cmatch|filesystem|format|format_to|ranges|views|hash|memcpy|memmove|memset|memcmp|strlen|strcmp|strncmp|strcpy|strncpy|qsort|bsearch|exit|abort|_Exit|getenv|system|time|clock|size_t|ptrdiff_t|int8_t|int16_t|int32_t|int64_t|uint8_t|uint16_t|uint32_t|uint64_t|intptr_t|uintptr_t|intmax_t|uintmax_t|byte|nullptr_t|transform|abs|floor|floorf|ceil|ceilf|round|roundf|trunc|truncf|lround|llround|nearbyint|rint|fabs|fabsf|fmin|fminf|fmax|fmaxf|fmod|fmodf|remainder|fma|fmaf|fdim|sqrt|sqrtf|cbrt|cbrtf|hypot|hypotf|pow|powf|exp|expf|exp2|exp2f|expm1|expm1f|log|logf|log2|log2f|log10|log10f|log1p|log1pf|sin|sinf|cos|cosf|tan|tanf|asin|asinf|acos|acosf|atan|atanf|atan2|atan2f|sinh|sinhf|cosh|coshf|tanh|tanhf|asinh|asinhf|acosh|acoshf|atanh|atanhf|erf|erff|erfc|erfcf|tgamma|tgammaf|lgamma|lgammaf|isnan|isinf|isfinite|signbit|copysign|copysignf|nextafter|nextafterf|ldexp|ldexpf|frexp|frexpf|modf|modff|nan|nanf|mt19937|mt19937_64|minstd_rand|minstd_rand0|ranlux24|ranlux48|knuth_b|default_random_engine|random_device|seed_seq|shuffle|uniform_int_distribution|uniform_real_distribution|bernoulli_distribution|binomial_distribution|geometric_distribution|negative_binomial_distribution|poisson_distribution|exponential_distribution|gamma_distribution|weibull_distribution|extreme_value_distribution|normal_distribution|lognormal_distribution|chi_squared_distribution|cauchy_distribution|fisher_f_distribution|student_t_distribution|discrete_distribution|piecewise_constant_distribution|piecewise_linear_distribution|atomic|atomic_flag|atomic_ref|memory_order|memory_order_relaxed|memory_order_consume|memory_order_acquire|memory_order_release|memory_order_acq_rel|memory_order_seq_cst|thread|jthread|this_thread|mutex|recursive_mutex|timed_mutex|recursive_timed_mutex|shared_mutex|shared_timed_mutex|lock_guard|unique_lock|shared_lock|scoped_lock|condition_variable|condition_variable_any|once_flag|call_once|future|promise|packaged_task|async|latch|barrier|counting_semaphore|binary_semaphore|signal|raise|move|forward|swap|exchange|pair|make_pair|tuple|make_tuple|tie|forward_as_tuple|tuple_size|tuple_size_v|tuple_element|tuple_element_t|min|max|clamp|sort|stable_sort|nth_element|partial_sort|lower_bound|upper_bound|binary_search|reverse|rotate|fill|fill_n|iota|copy|copy_n|equal|find|find_if|count|count_if|min_element|max_element|minmax|minmax_element|unique|remove|remove_if|replace|replace_if|next_permutation|prev_permutation|push_heap|pop_heap|make_heap|sort_heap|accumulate|gcd|lcm|all_of|any_of|none_of|for_each|to_chars|from_chars|is_same|is_same_v|is_integral|is_integral_v|is_floating_point|is_floating_point_v|is_arithmetic|is_arithmetic_v|is_unsigned|is_unsigned_v|is_signed|is_signed_v|is_enum|is_enum_v|is_pointer|is_pointer_v|is_reference|is_reference_v|is_const|is_const_v|is_base_of|is_base_of_v|is_trivially_copyable|is_trivially_copyable_v|is_trivially_destructible|is_trivially_destructible_v|is_constructible|is_constructible_v|is_convertible|is_convertible_v|remove_cv|remove_cv_t|remove_const|remove_const_t|remove_reference|remove_reference_t|remove_cvref|remove_cvref_t|remove_pointer|remove_pointer_t|decay|decay_t|conditional|conditional_t|underlying_type|underlying_type_t|enable_if|enable_if_t|true_type|false_type"
)
set(FORBIDDEN_STD_REGEX_HDR
    "std::(${FORBIDDEN_STD_TYPES_BASE}|runtime_error|logic_error|invalid_argument|out_of_range)([^A-Za-z0-9_]|$)"
)
if(KG_ALLOW_STDEXCEPT_IN_HEADERS)
    set(FORBIDDEN_STD_REGEX_HDR "std::(${FORBIDDEN_STD_TYPES_BASE})([^A-Za-z0-9_]|$)")
endif()

if(KG_ALLOW_STDEXCEPT)
    set(FORBIDDEN_STD_REGEX_CPP "std::(${FORBIDDEN_STD_TYPES_BASE})([^A-Za-z0-9_]|$)")
else()
    set(FORBIDDEN_STD_REGEX_CPP
        "std::(${FORBIDDEN_STD_TYPES_BASE}|runtime_error|logic_error|invalid_argument|out_of_range)([^A-Za-z0-9_]|$)"
    )
endif()

set(FORBIDDEN_RAW_INT_REGEX
    "(^|[^A-Za-z0-9_])(u?int((_fast|_least)?(8|16|32|64)|ptr|max)_t|s?size_t|ptrdiff_t|short|long|unsigned|signed|int)([^A-Za-z0-9_]|$)"
)
set(FORBIDDEN_RAW_FLOAT_REGEX
    "(^|[^A-Za-z0-9_])(float|double)([^A-Za-z0-9_]|$)"
)
set(FORBIDDEN_MATH_MACRO_REGEX
    "(^|[^A-Za-z0-9_])(_USE_MATH_DEFINES|M_PI|M_PI_2|M_PI_4|M_1_PI|M_2_PI|M_SQRT2|M_SQRT1_2|M_E|M_LN2|M_LN10|HUGE_VAL|HUGE_VALF|INFINITY|NAN)([^A-Za-z0-9_]|$)"
)
set(FORBIDDEN_TILDE_ZERO_REGEX
    "~[ \t]*(keel::)?(u8|u16|u32|u64|usize)[ \t]*[{(][ \t]*0[uUlL]*[ \t]*[})]"
)
set(FORBIDDEN_USING_NS_STD_REGEX
    "(^|[^A-Za-z0-9_])using[ \t]+namespace[ \t]+(::[ \t]*)?std([^A-Za-z0-9_]|$)"
)
set(FORBIDDEN_C_STDLIB_CALL_REGEX
    "(^|[^A-Za-z0-9_.:>])(::[ \t]*)?(malloc|calloc|realloc|free|_aligned_malloc|_aligned_realloc|_aligned_free|aligned_alloc|posix_memalign|memalign|valloc|pvalloc|strdup|_strdup|strndup|printf|fprintf|sprintf|snprintf|vsnprintf|memcpy|memmove|memset|memcmp|strlen|strcmp|strncmp|strcpy|strncpy|assert|qsort|bsearch)[ \t]*\\("
)
set(FORBIDDEN_RAW_NEW_DELETE_REGEX
    "(^|[^A-Za-z0-9_])(new|delete)([^A-Za-z0-9_]|$)"
)
set(FORBIDDEN_ARITH_STATIC_CAST_REGEX
    "(^|[^A-Za-z0-9_])static_cast[ \t]*<[ \t]*(const[ \t]+)?(keel::)?(i8|i16|i32|i64|u8|u16|u32|u64|isize|usize|f32|f64)[ \t]*>"
)
set(FORBIDDEN_VOID_CAST_REGEX
    "(\\([ \t]*void[ \t]*\\)|(^|[^A-Za-z0-9_])static_cast[ \t]*<[ \t]*void[ \t]*>)"
)
set(FORBIDDEN_PLATFORM_MACRO_REGEX
    "(^|[^A-Za-z0-9_])(_WIN32|_WIN64|WIN32|__WINDOWS__|_MSC_VER|__APPLE__|__MACH__|__linux__|__gnu_linux__|__unix__|__unix|__FreeBSD__|__OpenBSD__|__NetBSD__|__ANDROID__|__EMSCRIPTEN__)([^A-Za-z0-9_]|$)"
)

# Per-file incremental mtime/size cache (enabled when STAMP_FILE is provided and not running standalone headers)
set(USE_FILE_CACHE FALSE)
set(CACHE_FILE "")
set(CURRENT_CACHE_KEY "")
if(DEFINED STAMP_FILE AND NOT "${STAMP_FILE}" STREQUAL "" AND NOT RUN_STANDALONE_HEADERS)
    set(USE_FILE_CACHE TRUE)
    set(CACHE_FILE "${STAMP_FILE}.cache.cmake")
    file(SHA256 "${CONFIG_FILE}" _CFG_SHA)
    file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _SCR_SHA)
    set(CURRENT_CACHE_KEY "${_CFG_SHA}_${_SCR_SHA}")
    if(EXISTS "${CACHE_FILE}")
        include("${CACHE_FILE}")
    endif()
    if(NOT DEFINED KG_CACHE_KEY OR NOT KG_CACHE_KEY STREQUAL "${CURRENT_CACHE_KEY}")
        set(CACHE_VALID FALSE)
    else()
        set(CACHE_VALID TRUE)
    endif()
endif()

set(NEW_CACHE_LINES "# Auto-generated keel guidelines per-file cache\nset(KG_CACHE_KEY \"${CURRENT_CACHE_KEY}\")\n")
set(ALL_VIOLATIONS "")
set(CHECKED_COUNT 0)
set(CACHED_COUNT 0)

# Strip C-style empty parameter lists like `int f(void);` / `void (*cb)(void) noexcept`
# while preserving void casts like `(void)x`, `else (void)fn()`, and `((void)0)`.
function(keel_strip_c_void_param_lists INPUT_TEXT OUT_VAR)
    string(REGEX REPLACE
        "([A-Za-z0-9_\\)])[ \t]*\\([ \t]*void[ \t]*\\)([ \t]*(\n|\r|;|\\{|\\)|>|,|=|->|const([^A-Za-z0-9_]|$)|noexcept([^A-Za-z0-9_]|$)|override([^A-Za-z0-9_]|$)|final([^A-Za-z0-9_]|$)|$))"
        "\\1()\\2"
        _STRIPPED
        "${INPUT_TEXT}"
    )
    set(${OUT_VAR} "${_STRIPPED}" PARENT_SCOPE)
endfunction()

# Strip `#include <new>`, deleted function/operator specifiers `= delete;`, and true placement `new (ptr) T`
# while preserving raw allocating `new`, `new[]`, `new (std::nothrow)`, `operator new`, `delete`, and `delete[]`.
function(keel_strip_allowed_new_delete INPUT_TEXT OUT_VAR)
    set(_S "${INPUT_TEXT}")
    string(REGEX REPLACE "(^|\n)[ \t]*#[ \t]*include[ \t]*<[^>]*>" "\\1 " _S "${_S}")
    string(REGEX REPLACE
        "operator[ \t]+(new|delete)([ \t]*\\[[ \t]*\\])?[ \t]*\\([^;\n{}]*\\)[ \t]*(noexcept([ \t]*\\([^)]*\\))?[ \t]*)?=[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;"
        "keel_deleted_alloc_op();"
        _S
        "${_S}"
    )
    string(REGEX REPLACE
        "operator[ \t]+(new|delete)([ \t]*\\[[ \t]*\\])?[ \t]*\\([^;\n{}]*\\)[ \t]*(noexcept([ \t]*\\([^)]*\\))?[ \t]*)?=[ \t]*(\r?\n)[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;"
        "keel_deleted_alloc_op() = 0;\\6;"
        _S
        "${_S}"
    )
    string(REGEX REPLACE "=[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;" "= 0;" _S "${_S}")
    string(REGEX REPLACE "=[ \t]*(\r?\n)[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;" "= 0;\\1;" _S "${_S}")
    string(REGEX REPLACE "(\\.|->)[ \t]*delete[ \t]*\\(" "\\1keel_member_delete(" _S "${_S}")
    string(REGEX REPLACE "(^|[^A-Za-z0-9_])(::[ \t]*)?new[ \t]*\\([ \t]*(::[ \t]*)?(std[ \t]*::[ \t]*)?(nothrow|align_val_t)" "\\1raw_new_alloc(" _S "${_S}")
    string(REGEX REPLACE "operator[ \t]+new([ \t]*\\[[ \t]*\\])?[ \t]*\\(" "raw_operator_new(" _S "${_S}")
    string(REGEX REPLACE "(^|[^A-Za-z0-9_])(::[ \t]*)?new[ \t]*\\(" "\\1keel_placement_new(" _S "${_S}")
    string(REGEX REPLACE "raw_new_alloc\\(" "new (" _S "${_S}")
    string(REGEX REPLACE "raw_operator_new\\(" "operator new(" _S "${_S}")
    set(${OUT_VAR} "${_S}" PARENT_SCOPE)
endfunction()

# Collect all violations inside a single file with exact 1-based line numbers
function(keel_collect_file_violations REL_FILE IS_HEADER CHECK_RAW_INTS CHECK_RAW_FLOATS CHECK_ARITH_CAST CHECK_VOID_CAST CHECK_RAW_NEW CHECK_PLAT_MACROS NO_RAW_CONTENT PRE_CLEAN OUT_VIOLATIONS)
    set(_FILE_VIOLS "")

    # Preserve exact line numbers even if multiline /* ... */ comments exist
    string(FIND "${PRE_CLEAN}" "/*" HAS_BLOCK_CMT)
    if(NOT HAS_BLOCK_CMT EQUAL -1)
        keel_clean_preserve_lines("${PRE_CLEAN}" LINE_CLEAN)
    else()
        string(REGEX REPLACE
            "(//[^\n]*|\"[^\"\\\\]*(\\\\.[^\"\\\\]*)*\"|'[^'\\\\]*(\\\\.[^'\\\\]*)*')"
            " "
            LINE_CLEAN
            "${PRE_CLEAN}"
        )
    endif()

    if(KG_FORBID_HEADERS)
        string(FIND "${NO_RAW_CONTENT}" "/*" HAS_RAW_BLOCK_CMT)
        if(NOT HAS_RAW_BLOCK_CMT EQUAL -1)
            set(_INC_SCAN "${NO_RAW_CONTENT}")
            # Strip comments while preserving newlines, keeping quoted include paths intact
            set(_INC_ACCUM "")
            set(_INC_REM "${_INC_SCAN}")
            while(TRUE)
                string(REGEX MATCH "(/\\*[^*]*\\*+([^/*][^*]*\\*+)*/|//[^\n]*)" _CMT "${_INC_REM}")
                if(_CMT STREQUAL "")
                    string(APPEND _INC_ACCUM "${_INC_REM}")
                    break()
                endif()
                string(FIND "${_INC_REM}" "${_CMT}" _CPOS)
                if(_CPOS GREATER 0)
                    string(SUBSTRING "${_INC_REM}" 0 ${_CPOS} _CHEAD)
                    string(APPEND _INC_ACCUM "${_CHEAD}")
                endif()
                string(REGEX REPLACE "[^\n]+" "" _CNLS "${_CMT}")
                string(APPEND _INC_ACCUM " ${_CNLS}")
                string(LENGTH "${_CMT}" _CLEN)
                math(EXPR _CNEXT "${_CPOS} + ${_CLEN}")
                string(SUBSTRING "${_INC_REM}" ${_CNEXT} -1 _INC_REM)
            endwhile()
            set(NO_CMT_INC "${_INC_ACCUM}")
        else()
            string(REGEX REPLACE "//[^\n]*" " " NO_CMT_INC "${NO_RAW_CONTENT}")
        endif()

        string(REPLACE "\\" "__KEEL_BS__" _INC_SAFE "${NO_CMT_INC}")
        string(REPLACE ";" "__KEEL_SEMI__" _INC_SAFE "${_INC_SAFE}")
        string(REPLACE "\n" ";@" _INC_LINES "@${_INC_SAFE}")
        set(_LNO 0)
        foreach(_RL IN LISTS _INC_LINES)
            math(EXPR _LNO "${_LNO} + 1")
            string(SUBSTRING "${_RL}" 1 -1 _LINE)
            string(REPLACE "__KEEL_SEMI__" ";" _LINE "${_LINE}")
            string(REPLACE "__KEEL_BS__" "\\" _LINE "${_LINE}")
            if(_LINE MATCHES "^[ \t]*#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"]")
                set(_INC_NAME "${CMAKE_MATCH_1}")
                if(_INC_NAME IN_LIST KG_FORBID_HEADERS AND NOT _INC_NAME IN_LIST KG_ALLOW_HEADERS)
                    list(APPEND _FILE_VIOLS
                        "${REL_FILE}:${_LNO}: forbidden '#include <${_INC_NAME}>'. Use high-level ecosystem abstractions or add to ALLOW_HEADERS."
                    )
                endif()
            endif()
        endforeach()
    endif()

    if(IS_HEADER)
        set(_ACTIVE_STD_RX "${FORBIDDEN_STD_REGEX_HDR}")
    else()
        set(_ACTIVE_STD_RX "${FORBIDDEN_STD_REGEX_CPP}")
    endif()

    if(CHECK_RAW_NEW)
        string(REGEX REPLACE
            "operator[ \t]+(new|delete)([ \t]*\\[[ \t]*\\])?[ \t]*\\([^;\n{}]*\\)[ \t]*(noexcept([ \t]*\\([^)]*\\))?[ \t]*)?=[ \t]*(\r?\n)[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;"
            "keel_deleted_alloc_op() = 0;\\6;"
            LINE_CLEAN
            "${LINE_CLEAN}"
        )
        string(REGEX REPLACE "=[ \t]*(\r?\n)[ \t]*delete([ \t]*\\([^)]*\\))?[ \t]*;" "= 0;\\1;" LINE_CLEAN "${LINE_CLEAN}")
    endif()

    # Split LINE_CLEAN into exact 1-based lines without collapsing empty lines, semicolons, or `\`-continuations
    string(REPLACE "\\" "__KEEL_BS__" _SAFE_CLEAN "${LINE_CLEAN}")
    string(REPLACE ";" "__KEEL_SEMI__" _SAFE_CLEAN "${_SAFE_CLEAN}")
    string(REPLACE "\n" ";@" _CODE_LINES "@${_SAFE_CLEAN}")
    set(_LNO 0)
    foreach(_RL IN LISTS _CODE_LINES)
        math(EXPR _LNO "${_LNO} + 1")
        string(SUBSTRING "${_RL}" 1 -1 _LINE)
        string(REPLACE "__KEEL_SEMI__" ";" _LINE "${_LINE}")
        string(REPLACE "__KEEL_BS__" "\\" _LINE "${_LINE}")

        if(KG_BAN_STL)
            if(_LINE MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]+)>")
                set(_INC_NAME "${CMAKE_MATCH_1}")
                if(IS_HEADER)
                    keel_is_allowed_angle_header("${_INC_NAME}" _IS_ALLOWED_INC)
                    if(NOT _IS_ALLOWED_INC)
                        if(_INC_NAME STREQUAL "cstdint" OR _INC_NAME STREQUAL "cstddef")
                            list(APPEND _FILE_VIOLS
                                "${REL_FILE}:${_LNO}: forbidden '#include <${_INC_NAME}>'. Include \"keel/core.h\" and use keel::i8..i64 / keel::u8..u64 / keel::isize / keel::usize."
                            )
                        elseif(_INC_NAME STREQUAL "stdexcept")
                            list(APPEND _FILE_VIOLS
                                "${REL_FILE}:${_LNO}: '#include <stdexcept>' pulls in <string>. Use <exception> or \"keel/exception.h\" (keel::Exception) in headers."
                            )
                        else()
                            list(APPEND _FILE_VIOLS
                                "${REL_FILE}:${_LNO}: forbidden '#include <${_INC_NAME}>'. Allowed angle-bracket includes in headers: <exception>, <initializer_list>, <new>, or ALLOWED_ANGLE_PREFIXES."
                            )
                        endif()
                    endif()
                else()
                    if(_INC_NAME IN_LIST FORBIDDEN_CPP_STD_INCLUDES)
                        if(_INC_NAME STREQUAL "cstdint" OR _INC_NAME STREQUAL "cstddef" OR _INC_NAME STREQUAL "stdint.h" OR _INC_NAME STREQUAL "stddef.h")
                            list(APPEND _FILE_VIOLS
                                "${REL_FILE}:${_LNO}: forbidden '#include <${_INC_NAME}>'. Include \"keel/core.h\" and use keel::i8..i64 / keel::u8..u64 / keel::isize / keel::usize."
                            )
                        else()
                            list(APPEND _FILE_VIOLS
                                "${REL_FILE}:${_LNO}: forbidden STL/C stdlib header '#include <${_INC_NAME}>'. Use keel equivalents (\"keel/array.h\", \"keel/string.h\", \"keel/format.h\", \"keel/memory.h\", \"keel/math.h\", \"keel/random.h\", \"keel/exception.h\", etc.)."
                            )
                        endif()
                    endif()
                endif()
            endif()

            if(_LINE MATCHES "${_ACTIVE_STD_RX}")
                string(REGEX MATCH "${_ACTIVE_STD_RX}" _MSTD "${_LINE}")
                string(STRIP "${_MSTD}" _MSTD)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden STL symbol '${_MSTD}' (use keel::* instead)."
                )
            endif()

            if(_LINE MATCHES "${FORBIDDEN_USING_NS_STD_REGEX}")
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: 'using namespace std' is forbidden."
                )
            endif()

            if(_LINE MATCHES "${FORBIDDEN_C_STDLIB_CALL_REGEX}")
                set(_CCALL_LINE "${_LINE}")
                # Allow C++ declarations/definitions whose name matches a C stdlib symbol
                # (e.g. `Value strcmp(...)`, `inline Value strncmp(...)`, `void fprintf(...)`),
                # while still rejecting control-flow keyword invocations (`return strcmp(...)`).
                if(NOT _CCALL_LINE MATCHES "(^|[ \t;])(return|else|co_return|co_yield|throw|delete)[ \t]+(malloc|calloc|realloc|free|_aligned_malloc|_aligned_realloc|_aligned_free|aligned_alloc|posix_memalign|memalign|valloc|pvalloc|strdup|_strdup|strndup|printf|fprintf|sprintf|snprintf|vsnprintf|memcpy|memmove|memset|memcmp|strlen|strcmp|strncmp|strcpy|strncpy|assert|qsort|bsearch)[ \t]*\\(")
                    string(REGEX REPLACE "\\[\\[[^]]*\\]\\]" " " _CCALL_LINE "${_CCALL_LINE}")
                    string(REGEX REPLACE
                        "(^|[ \t;])([A-Za-z_][A-Za-z0-9_:<>]*[ \t*&]+)+(malloc|calloc|realloc|free|_aligned_malloc|_aligned_realloc|_aligned_free|aligned_alloc|posix_memalign|memalign|valloc|pvalloc|strdup|_strdup|strndup|printf|fprintf|sprintf|snprintf|vsnprintf|memcpy|memmove|memset|memcmp|strlen|strcmp|strncmp|strcpy|strncpy|assert|qsort|bsearch)[ \t]*\\("
                        "\\1decl_\\3("
                        _CCALL_LINE
                        "${_CCALL_LINE}"
                    )
                endif()
                if(_CCALL_LINE MATCHES "${FORBIDDEN_C_STDLIB_CALL_REGEX}")
                    string(REGEX MATCH "${FORBIDDEN_C_STDLIB_CALL_REGEX}" _MCSTD "${_CCALL_LINE}")
                    string(STRIP "${_MCSTD}" _MCSTD)
                    list(APPEND _FILE_VIOLS
                        "${REL_FILE}:${_LNO}: forbidden raw C stdlib call '${_MCSTD}'. Use keel::* equivalents (keel::Allocator, keel::mem_copy/mem_set, keel::print/format, KEEL_ASSERT; annotate OS C-ABI lines with '// keel-lint: ignore')."
                    )
                endif()
            endif()
        endif()

        if(_LINE MATCHES "${FORBIDDEN_MATH_MACRO_REGEX}")
            string(REGEX MATCH "(_USE_MATH_DEFINES|M_PI|M_PI_2|M_PI_4|M_1_PI|M_2_PI|M_SQRT2|M_SQRT1_2|M_E|M_LN2|M_LN10|HUGE_VAL|HUGE_VALF|INFINITY|NAN)" _MMATH "${_LINE}")
            list(APPEND _FILE_VIOLS
                "${REL_FILE}:${_LNO}: forbidden non-standard math macro '${_MMATH}'. Include <keel/math.h> and use keel::kPi / keel::kTau / keel::kHalfPi / keel::kE / keel::kSqrt2 / keel::kInf / keel::kNaN."
            )
        endif()

        if(_LINE MATCHES "${FORBIDDEN_TILDE_ZERO_REGEX}")
            string(REGEX MATCH "${FORBIDDEN_TILDE_ZERO_REGEX}" _MTZ "${_LINE}")
            list(APPEND _FILE_VIOLS
                "${REL_FILE}:${_LNO}: forbidden bit-trick '${_MTZ}'. Use keel::Limits<T>::kMax, keel::kInvalidIndex, keel::low_bits_mask<T>(n), or keel::checked_mul/checked_add."
            )
        endif()

        if(IS_HEADER AND _LINE MATCHES "(^|[^A-Za-z0-9_])using[ \t]+namespace[ \t]+")
            list(APPEND _FILE_VIOLS
                "${REL_FILE}:${_LNO}: 'using namespace' is forbidden in headers."
            )
        endif()

        if(CHECK_RAW_INTS)
            set(_INT_LINE "${_LINE}")
            string(REGEX REPLACE "(^|[^A-Za-z0-9_])int([ \t]+main[ \t]*\\([ \t]*int([ \t]+[A-Za-z0-9_]*)?[ \t]*[,\\)])" "\\1keel_main(keel_argc," _INT_LINE "${_INT_LINE}")
            string(REGEX REPLACE "(^|[^A-Za-z0-9_])int([ \t]+main[ \t]*\\()" "\\1keel_main(" _INT_LINE "${_INT_LINE}")
            string(REGEX REPLACE "operator[ \t]*(\\+\\+|--)[ \t]*\\([ \t]*int([ \t]+[A-Za-z0-9_]*)?[ \t]*\\)" "operator_postinc()" _INT_LINE "${_INT_LINE}")
            if(_INT_LINE MATCHES "${FORBIDDEN_RAW_INT_REGEX}")
                string(REGEX MATCH "${FORBIDDEN_RAW_INT_REGEX}" _MINT "${_INT_LINE}")
                string(STRIP "${_MINT}" _MINT)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden raw integer token '${_MINT}'. Use keel::i8..i64, keel::u8..u64, keel::isize, or keel::usize (annotate true C/OS ABI boundary lines with '// keel-lint: ignore')."
                )
            endif()
        endif()

        if(CHECK_RAW_FLOATS)
            set(_FLT_LINE "${_LINE}")
            string(REGEX REPLACE "(^|[^A-Za-z0-9_])long[ \t]+double([^A-Za-z0-9_]|$)" "\\1keel_long_double\\2" _FLT_LINE "${_FLT_LINE}")
            if(_FLT_LINE MATCHES "${FORBIDDEN_RAW_FLOAT_REGEX}")
                string(REGEX MATCH "${FORBIDDEN_RAW_FLOAT_REGEX}" _MFLT "${_FLT_LINE}")
                string(STRIP "${_MFLT}" _MFLT)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden raw float token '${_MFLT}'. Use keel::f32 or keel::f64 (annotate true C/OS ABI boundary lines with '// keel-lint: ignore')."
                )
            endif()
        endif()

        if(CHECK_ARITH_CAST)
            if(_LINE MATCHES "${FORBIDDEN_ARITH_STATIC_CAST_REGEX}")
                string(REGEX MATCH "${FORBIDDEN_ARITH_STATIC_CAST_REGEX}" _MCAST "${_LINE}")
                string(STRIP "${_MCAST}" _MCAST)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden arithmetic cast '${_MCAST}'. Use keel::as<T>, keel::narrow<T>, keel::saturate<T>, or keel::to_underlying (annotate C/OS ABI lines with '// keel-lint: ignore')."
                )
            endif()
        endif()

        if(CHECK_VOID_CAST)
            keel_strip_c_void_param_lists("${_LINE}" _VOID_LINE)
            if(_VOID_LINE MATCHES "${FORBIDDEN_VOID_CAST_REGEX}")
                string(REGEX MATCH "${FORBIDDEN_VOID_CAST_REGEX}" _MVCAST "${_VOID_LINE}")
                string(STRIP "${_MVCAST}" _MVCAST)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden void cast '${_MVCAST}'. Use [[maybe_unused]], keel::unused(...), or keel::discard(...) (annotate C/OS macro boundaries with '// keel-lint: ignore')."
                )
            endif()
        endif()

        if(CHECK_RAW_NEW)
            keel_strip_allowed_new_delete("${_LINE}" _NEW_LINE)
            if(_NEW_LINE MATCHES "${FORBIDDEN_RAW_NEW_DELETE_REGEX}")
                string(REGEX MATCH "${FORBIDDEN_RAW_NEW_DELETE_REGEX}" _MNEW "${_NEW_LINE}")
                string(STRIP "${_MNEW}" _MNEW)
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden raw '${_MNEW}' expression. Route all heap allocations through keel (make_unique, make_small_ptr, make_fixed_ptr, make_arc, Allocator::create/destroy, or Arena; placement 'new (ptr) T' is allowed)."
                )
            endif()
        endif()

        if(CHECK_PLAT_MACROS)
            if(_LINE MATCHES "${FORBIDDEN_PLATFORM_MACRO_REGEX}")
                string(REGEX MATCH "(_WIN32|_WIN64|WIN32|__WINDOWS__|_MSC_VER|__APPLE__|__MACH__|__linux__|__gnu_linux__|__unix__|__unix|__FreeBSD__|__OpenBSD__|__NetBSD__|__ANDROID__|__EMSCRIPTEN__)" _MPLAT "${_LINE}")
                list(APPEND _FILE_VIOLS
                    "${REL_FILE}:${_LNO}: forbidden platform macro '${_MPLAT}'. Encapsulate OS/filesystem logic in keel (e.g. keel::fs_same_file, keel::fs_realpath) and desktop host integration in guikit::WindowHostService."
                )
            endif()
        endif()
    endforeach()

    set(${OUT_VIOLATIONS} "${_FILE_VIOLS}" PARENT_SCOPE)
endfunction()

foreach(FILE_PATH IN LISTS KG_FILES)
    if(NOT EXISTS "${FILE_PATH}")
        continue()
    endif()

    get_filename_component(EXT "${FILE_PATH}" LAST_EXT)
    string(TOLOWER "${EXT}" EXT_LOWER)
    set(IS_HEADER FALSE)
    if(EXT_LOWER STREQUAL ".h" OR EXT_LOWER STREQUAL ".hpp" OR EXT_LOWER STREQUAL ".hh" OR EXT_LOWER STREQUAL ".hxx")
        set(IS_HEADER TRUE)
    endif()

    if(KG_SCOPE STREQUAL "HEADERS_ONLY" AND NOT IS_HEADER)
        continue()
    endif()

    set(CHECK_RAW_INTS FALSE)
    if(_BAN_RAW_INTS_MODE STREQUAL "ALL" OR (_BAN_RAW_INTS_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_RAW_INTS TRUE)
    endif()

    set(CHECK_RAW_FLOATS FALSE)
    if(_BAN_RAW_FLOATS_MODE STREQUAL "ALL" OR (_BAN_RAW_FLOATS_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_RAW_FLOATS TRUE)
    endif()

    set(CHECK_ARITH_CAST FALSE)
    if(_BAN_ARITH_CAST_MODE STREQUAL "ALL" OR (_BAN_ARITH_CAST_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_ARITH_CAST TRUE)
    endif()

    set(CHECK_VOID_CAST FALSE)
    if(_BAN_VOID_CAST_MODE STREQUAL "ALL" OR (_BAN_VOID_CAST_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_VOID_CAST TRUE)
    endif()

    set(CHECK_RAW_NEW FALSE)
    if(_BAN_RAW_NEW_MODE STREQUAL "ALL" OR (_BAN_RAW_NEW_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_RAW_NEW TRUE)
    endif()

    set(CHECK_PLAT_MACROS FALSE)
    if(_BAN_PLAT_MACROS_MODE STREQUAL "ALL" OR (_BAN_PLAT_MACROS_MODE STREQUAL "HEADERS_ONLY" AND IS_HEADER))
        set(CHECK_PLAT_MACROS TRUE)
    endif()

    # Check per-file incremental mtime/size cache
    set(FILE_ID "")
    set(FILE_SIG "")
    if(USE_FILE_CACHE)
        string(MD5 FILE_ID "${FILE_PATH}")
        file(TIMESTAMP "${FILE_PATH}" _F_MTIME "%s" UTC)
        file(SIZE "${FILE_PATH}" _F_SIZE)
        set(FILE_SIG "${_F_MTIME}_${_F_SIZE}")
        if(CACHE_VALID AND DEFINED KG_CACHED_${FILE_ID} AND KG_CACHED_${FILE_ID} STREQUAL "${FILE_SIG}")
            math(EXPR CACHED_COUNT "${CACHED_COUNT} + 1")
            string(APPEND NEW_CACHE_LINES "set(KG_CACHED_${FILE_ID} \"${FILE_SIG}\")\n")
            continue()
        endif()
    endif()

    math(EXPR CHECKED_COUNT "${CHECKED_COUNT} + 1")

    file(RELATIVE_PATH REL_FILE "${KG_SOURCE_ROOT}" "${FILE_PATH}")
    if(REL_FILE MATCHES "^\\.\\.")
        set(REL_FILE "${FILE_PATH}")
    endif()

    file(READ "${FILE_PATH}" RAW_CONTENT)
    keel_preprocess_source("${RAW_CONTENT}" NO_RAW_CONTENT PRE_CLEAN)

    # Fast-path whole-file clean & check (single-pass unrolled-loop regex)
    string(REGEX REPLACE
        "(/\\*[^*]*\\*+([^/*][^*]*\\*+)*/|//[^\n]*|\"[^\"\\\\]*(\\\\.[^\"\\\\]*)*\"|'[^'\\\\]*(\\\\.[^'\\\\]*)*')"
        " "
        CLEAN_CODE
        "${PRE_CLEAN}"
    )

    set(FILE_HAS_VIOLATION FALSE)

    if(KG_FORBID_HEADERS)
        string(REGEX REPLACE "(/\\*[^*]*\\*+([^/*][^*]*\\*+)*/|//[^\n]*)" " " NO_COMMENTS_FOR_INC "${NO_RAW_CONTENT}")
        string(REGEX MATCHALL "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"]+[>\"]" ALL_INC_LINES "${NO_COMMENTS_FOR_INC}")
        foreach(INC_LINE IN LISTS ALL_INC_LINES)
            string(REGEX REPLACE "^.*[ \t]*#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"].*$" "\\1" INC_NAME "${INC_LINE}")
            if(INC_NAME IN_LIST KG_FORBID_HEADERS AND NOT INC_NAME IN_LIST KG_ALLOW_HEADERS)
                set(FILE_HAS_VIOLATION TRUE)
                break()
            endif()
        endforeach()
    endif()

    if(NOT FILE_HAS_VIOLATION AND KG_BAN_STL)
        string(REGEX MATCHALL "(^|\n)[ \t]*#[ \t]*include[ \t]*<[^>]+>" ANGLE_INC_LINES "${CLEAN_CODE}")
        foreach(INC_LINE IN LISTS ANGLE_INC_LINES)
            string(REGEX REPLACE "^.*[ \t]*#[ \t]*include[ \t]*<([^>]+)>.*$" "\\1" INC_NAME "${INC_LINE}")
            if(IS_HEADER)
                keel_is_allowed_angle_header("${INC_NAME}" IS_ALLOWED_INC)
                if(NOT IS_ALLOWED_INC)
                    set(FILE_HAS_VIOLATION TRUE)
                    break()
                endif()
            else()
                if(INC_NAME IN_LIST FORBIDDEN_CPP_STD_INCLUDES)
                    set(FILE_HAS_VIOLATION TRUE)
                    break()
                endif()
            endif()
        endforeach()
    endif()

    if(NOT FILE_HAS_VIOLATION AND IS_HEADER)
        if(CLEAN_CODE MATCHES "(^|[^A-Za-z0-9_])using[ \t]+namespace[ \t]+")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND KG_BAN_STL)
        if(IS_HEADER)
            set(ACTIVE_STD_REGEX "${FORBIDDEN_STD_REGEX_HDR}")
        else()
            set(ACTIVE_STD_REGEX "${FORBIDDEN_STD_REGEX_CPP}")
        endif()
        if(CLEAN_CODE MATCHES "${ACTIVE_STD_REGEX}"
            OR CLEAN_CODE MATCHES "${FORBIDDEN_USING_NS_STD_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        elseif(CLEAN_CODE MATCHES "${FORBIDDEN_C_STDLIB_CALL_REGEX}")
            keel_collect_file_violations("${REL_FILE}" ${IS_HEADER} ${CHECK_RAW_INTS} ${CHECK_RAW_FLOATS} ${CHECK_ARITH_CAST} ${CHECK_VOID_CAST} ${CHECK_RAW_NEW} ${CHECK_PLAT_MACROS} "${NO_RAW_CONTENT}" "${PRE_CLEAN}" FILE_VIOLS)
            if(FILE_VIOLS)
                list(APPEND ALL_VIOLATIONS ${FILE_VIOLS})
                continue()
            endif()
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION)
        if(CLEAN_CODE MATCHES "${FORBIDDEN_MATH_MACRO_REGEX}" OR CLEAN_CODE MATCHES "${FORBIDDEN_TILDE_ZERO_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_RAW_INTS)
        set(INT_CHECK_CODE "${CLEAN_CODE}")
        string(REGEX REPLACE "(^|[^A-Za-z0-9_])int([ \t]+main[ \t]*\\([ \t]*int([ \t]+[A-Za-z0-9_]*)?[ \t]*[,\\)])" "\\1keel_main(keel_argc," INT_CHECK_CODE "${INT_CHECK_CODE}")
        string(REGEX REPLACE "(^|[^A-Za-z0-9_])int([ \t]+main[ \t]*\\()" "\\1keel_main(" INT_CHECK_CODE "${INT_CHECK_CODE}")
        string(REGEX REPLACE "operator[ \t]*(\\+\\+|--)[ \t]*\\([ \t]*int([ \t]+[A-Za-z0-9_]*)?[ \t]*\\)" "operator_postinc()" INT_CHECK_CODE "${INT_CHECK_CODE}")
        if(INT_CHECK_CODE MATCHES "${FORBIDDEN_RAW_INT_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_RAW_FLOATS)
        set(FLT_CHECK_CODE "${CLEAN_CODE}")
        string(REGEX REPLACE "(^|[^A-Za-z0-9_])long[ \t]+double([^A-Za-z0-9_]|$)" "\\1keel_long_double\\2" FLT_CHECK_CODE "${FLT_CHECK_CODE}")
        if(FLT_CHECK_CODE MATCHES "${FORBIDDEN_RAW_FLOAT_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_ARITH_CAST)
        if(CLEAN_CODE MATCHES "${FORBIDDEN_ARITH_STATIC_CAST_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_VOID_CAST)
        keel_strip_c_void_param_lists("${CLEAN_CODE}" VOID_CHECK_CODE)
        if(VOID_CHECK_CODE MATCHES "${FORBIDDEN_VOID_CAST_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_RAW_NEW)
        keel_strip_allowed_new_delete("${CLEAN_CODE}" NEW_CHECK_CODE)
        if(NEW_CHECK_CODE MATCHES "${FORBIDDEN_RAW_NEW_DELETE_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(NOT FILE_HAS_VIOLATION AND CHECK_PLAT_MACROS)
        if(CLEAN_CODE MATCHES "${FORBIDDEN_PLATFORM_MACRO_REGEX}")
            set(FILE_HAS_VIOLATION TRUE)
        endif()
    endif()

    if(FILE_HAS_VIOLATION)
        keel_collect_file_violations("${REL_FILE}" ${IS_HEADER} ${CHECK_RAW_INTS} ${CHECK_RAW_FLOATS} ${CHECK_ARITH_CAST} ${CHECK_VOID_CAST} ${CHECK_RAW_NEW} ${CHECK_PLAT_MACROS} "${NO_RAW_CONTENT}" "${PRE_CLEAN}" FILE_VIOLS)
        if(FILE_VIOLS)
            list(APPEND ALL_VIOLATIONS ${FILE_VIOLS})
        else()
            list(APPEND ALL_VIOLATIONS "${REL_FILE}:1: guideline violation detected.")
        endif()
    elseif(USE_FILE_CACHE)
        string(APPEND NEW_CACHE_LINES "set(KG_CACHED_${FILE_ID} \"${FILE_SIG}\")\n")
    endif()
endforeach()

# Persist cache for all clean files (so subsequent runs only re-scan modified or failing files)
if(USE_FILE_CACHE)
    get_filename_component(_CACHE_DIR "${CACHE_FILE}" DIRECTORY)
    file(MAKE_DIRECTORY "${_CACHE_DIR}")
    file(WRITE "${CACHE_FILE}" "${NEW_CACHE_LINES}")
endif()

list(LENGTH ALL_VIOLATIONS VIOLATION_COUNT)
if(VIOLATION_COUNT GREATER 0)
    set(REPORT "")
    foreach(V IN LISTS ALL_VIOLATIONS)
        string(APPEND REPORT "  ${V}\n")
    endforeach()
    message(FATAL_ERROR
        "[keel-guidelines] Target '${KG_TARGET}' failed with ${VIOLATION_COUNT} violation(s):\n${REPORT}"
    )
endif()

if(DEFINED KEEL_GUIDELINES_VERBOSE AND KEEL_GUIDELINES_VERBOSE)
    message(STATUS "[keel-guidelines] '${KG_TARGET}': ok (checked=${CHECKED_COUNT}, cached=${CACHED_COUNT}).")
endif()

# 4. Optional standalone header compilation & transitive system header check
if(RUN_STANDALONE_HEADERS AND KG_HEADERS_DIRS AND DEFINED KG_COMPILER_PATH AND EXISTS "${KG_COMPILER_PATH}")
    set(SCRATCH_DIR "${KG_BINARY_DIR}/keel_guidelines/${KG_TARGET}_standalone")
    file(MAKE_DIRECTORY "${SCRATCH_DIR}")

    set(KG_IS_MSVC_LIKE FALSE)
    if(KG_COMPILER_ID MATCHES "MSVC" OR KG_COMPILER_PATH MATCHES "clang-cl(\\.exe)?$")
        set(KG_IS_MSVC_LIKE TRUE)
    endif()

    set(SYS_INC_FLAGS "")
    if(KG_STD_INC_DIRS)
        foreach(SDIR IN LISTS KG_STD_INC_DIRS)
            if(KG_IS_MSVC_LIKE)
                list(APPEND SYS_INC_FLAGS "/I${SDIR}")
            else()
                list(APPEND SYS_INC_FLAGS "-isystem" "${SDIR}")
            endif()
        endforeach()
    endif()

    if(KG_IS_MSVC_LIKE AND "$ENV{INCLUDE}" STREQUAL "" AND SYS_INC_FLAGS STREQUAL "")
        get_filename_component(CL_DIR1 "${KG_COMPILER_PATH}" DIRECTORY)
        get_filename_component(CL_DIR2 "${CL_DIR1}" DIRECTORY)
        get_filename_component(CL_DIR3 "${CL_DIR2}" DIRECTORY)
        get_filename_component(MSVC_ROOT "${CL_DIR3}" DIRECTORY)
        if(EXISTS "${MSVC_ROOT}/include")
            list(APPEND SYS_INC_FLAGS "/I${MSVC_ROOT}/include")
        else()
            file(GLOB MSVC_VERSIONS "${MSVC_ROOT}/MSVC/14.*")
            if(MSVC_VERSIONS)
                list(SORT MSVC_VERSIONS ORDER DESCENDING)
                list(GET MSVC_VERSIONS 0 LATEST_MSVC)
                if(EXISTS "${LATEST_MSVC}/include")
                    list(APPEND SYS_INC_FLAGS "/I${LATEST_MSVC}/include")
                endif()
            endif()
        endif()
        file(GLOB WIN_SDK_VERSIONS "C:/Program Files (x86)/Windows Kits/10/Include/10.*")
        if(WIN_SDK_VERSIONS)
            list(SORT WIN_SDK_VERSIONS ORDER DESCENDING)
            list(GET WIN_SDK_VERSIONS 0 LATEST_SDK)
            if(EXISTS "${LATEST_SDK}/ucrt")
                list(APPEND SYS_INC_FLAGS "/I${LATEST_SDK}/ucrt")
            endif()
            if(EXISTS "${LATEST_SDK}/shared")
                list(APPEND SYS_INC_FLAGS "/I${LATEST_SDK}/shared")
            endif()
        endif()
    endif()

    set(COMPILE_DEF_FLAGS "")
    if(DEFINED KG_COMPILE_DEFS AND KG_COMPILE_DEFS)
        foreach(CDEF IN LISTS KG_COMPILE_DEFS)
            if(NOT CDEF STREQUAL "")
                if(KG_IS_MSVC_LIKE)
                    list(APPEND COMPILE_DEF_FLAGS "/D${CDEF}")
                else()
                    list(APPEND COMPILE_DEF_FLAGS "-D${CDEF}")
                endif()
            endif()
        endforeach()
    endif()

    # Baseline includes allowed transitively (keel/core.h uses <cstddef> and <cstdint> internally)
    set(BASELINE_SRC "${SCRATCH_DIR}/baseline.cpp")
    set(BASELINE_CODE
        "#include <cstddef>\n#include <cstdint>\n#include <exception>\n#include <initializer_list>\n#include <new>\n"
    )
    if(KG_ALLOW_STDEXCEPT_IN_HEADERS)
        string(APPEND BASELINE_CODE "#include <stdexcept>\n")
    endif()
    foreach(EXTRA_HDR IN LISTS KG_ALLOW_HEADERS)
        string(APPEND BASELINE_CODE "#include <${EXTRA_HDR}>\n")
    endforeach()
    string(APPEND BASELINE_CODE "int main() { return 0; }\n")
    file(WRITE "${BASELINE_SRC}" "${BASELINE_CODE}")

    if(KG_IS_MSVC_LIKE)
        execute_process(
            COMMAND "${KG_COMPILER_PATH}" /nologo /std:c++20 /Zs /showIncludes ${SYS_INC_FLAGS} ${COMPILE_DEF_FLAGS} "${BASELINE_SRC}"
            OUTPUT_VARIABLE BASELINE_OUT
            ERROR_VARIABLE BASELINE_ERR
            RESULT_VARIABLE BASELINE_RES
        )
    else()
        execute_process(
            COMMAND "${KG_COMPILER_PATH}" -std=c++20 -fsyntax-only -H ${SYS_INC_FLAGS} ${COMPILE_DEF_FLAGS} "${BASELINE_SRC}"
            OUTPUT_VARIABLE BASELINE_OUT
            ERROR_VARIABLE BASELINE_ERR
            RESULT_VARIABLE BASELINE_RES
        )
    endif()

    set(COMBINED_BASELINE "${BASELINE_OUT}\n${BASELINE_ERR}")
    if(NOT BASELINE_RES EQUAL 0)
        message(FATAL_ERROR "[keel-guidelines] Failed to compile baseline for '${KG_TARGET}':\n${COMBINED_BASELINE}")
    endif()

    set(ALLOWED_SYS_PATHS "")
    string(REPLACE "\r\n" "\n" COMBINED_BASELINE "${COMBINED_BASELINE}")
    string(REPLACE "\n" ";" BASELINE_LINES "${COMBINED_BASELINE}")
    foreach(BLINE IN LISTS BASELINE_LINES)
        if(KG_IS_MSVC_LIKE)
            if(BLINE MATCHES "Note: including file:[ \t]*(.+)$")
                string(STRIP "${CMAKE_MATCH_1}" INC_PATH)
                file(TO_CMAKE_PATH "${INC_PATH}" INC_PATH_NORM)
                string(TOLOWER "${INC_PATH_NORM}" INC_PATH_NORM)
                list(APPEND ALLOWED_SYS_PATHS "${INC_PATH_NORM}")
            endif()
        else()
            if(BLINE MATCHES "^\\.+ ([^ ]+)$")
                string(STRIP "${CMAKE_MATCH_1}" INC_PATH)
                file(TO_CMAKE_PATH "${INC_PATH}" INC_PATH_NORM)
                list(APPEND ALLOWED_SYS_PATHS "${INC_PATH_NORM}")
            endif()
        endif()
    endforeach()
    list(REMOVE_DUPLICATES ALLOWED_SYS_PATHS)

    set(INC_ROOT_FLAGS "")
    set(NORM_ALLOWED_ROOTS "")
    foreach(ROOT_DIR IN LISTS KG_ALLOWED_INCLUDE_ROOTS)
        if(EXISTS "${ROOT_DIR}")
            if(KG_IS_MSVC_LIKE)
                list(APPEND INC_ROOT_FLAGS "/I${ROOT_DIR}")
            else()
                list(APPEND INC_ROOT_FLAGS "-I${ROOT_DIR}")
            endif()
            file(TO_CMAKE_PATH "${ROOT_DIR}" NORM_ROOT)
            if(KG_IS_MSVC_LIKE)
                string(TOLOWER "${NORM_ROOT}" NORM_ROOT)
            endif()
            if(NOT NORM_ROOT MATCHES "/$")
                string(APPEND NORM_ROOT "/")
            endif()
            list(APPEND NORM_ALLOWED_ROOTS "${NORM_ROOT}")
        endif()
    endforeach()

    set(STANDALONE_COUNT 0)
    set(STANDALONE_ERRORS "")
    foreach(HDIR IN LISTS KG_HEADERS_DIRS)
        file(GLOB_RECURSE DIR_HDRS "${HDIR}/*.h" "${HDIR}/*.hpp")
        list(SORT DIR_HDRS)
        foreach(HDR IN LISTS DIR_HDRS)
            set(SKIP_HDR FALSE)
            foreach(EX_PAT IN LISTS KG_EXCLUDE_FILES)
                if(HDR MATCHES "${EX_PAT}")
                    set(SKIP_HDR TRUE)
                    break()
                endif()
            endforeach()
            if(SKIP_HDR)
                continue()
            endif()

            file(RELATIVE_PATH HDR_REL "${HDIR}" "${HDR}")
            string(REGEX REPLACE "[^A-Za-z0-9_]" "_" SAFE_NAME "${HDR_REL}")
            set(TEST_SRC "${SCRATCH_DIR}/check_${SAFE_NAME}.cpp")
            file(WRITE "${TEST_SRC}" "#include \"${HDR_REL}\"\nint main() { return 0; }\n")

            if(KG_IS_MSVC_LIKE)
                execute_process(
                    COMMAND "${KG_COMPILER_PATH}" /nologo /std:c++20 /Zs /showIncludes ${SYS_INC_FLAGS} ${INC_ROOT_FLAGS} ${COMPILE_DEF_FLAGS} "${TEST_SRC}"
                    OUTPUT_VARIABLE HDR_OUT
                    ERROR_VARIABLE HDR_ERR
                    RESULT_VARIABLE HDR_RES
                )
            else()
                execute_process(
                    COMMAND "${KG_COMPILER_PATH}" -std=c++20 -fsyntax-only -H ${SYS_INC_FLAGS} ${INC_ROOT_FLAGS} ${COMPILE_DEF_FLAGS} "${TEST_SRC}"
                    OUTPUT_VARIABLE HDR_OUT
                    ERROR_VARIABLE HDR_ERR
                    RESULT_VARIABLE HDR_RES
                )
            endif()

            set(COMBINED_HDR "${HDR_OUT}\n${HDR_ERR}")
            if(NOT HDR_RES EQUAL 0)
                list(APPEND STANDALONE_ERRORS "Standalone compilation failed for ${HDR_REL}:\n${COMBINED_HDR}")
                continue()
            endif()

            string(REPLACE "\r\n" "\n" COMBINED_HDR "${COMBINED_HDR}")
            string(REPLACE "\n" ";" HDR_LINES "${COMBINED_HDR}")
            foreach(HLINE IN LISTS HDR_LINES)
                set(EXTRACTED "")
                if(KG_IS_MSVC_LIKE)
                    if(HLINE MATCHES "Note: including file:[ \t]*(.+)$")
                        string(STRIP "${CMAKE_MATCH_1}" EXTRACTED)
                        file(TO_CMAKE_PATH "${EXTRACTED}" EXTRACTED)
                        string(TOLOWER "${EXTRACTED}" EXTRACTED)
                    endif()
                else()
                    if(HLINE MATCHES "^\\.+ ([^ ]+)$")
                        string(STRIP "${CMAKE_MATCH_1}" EXTRACTED)
                        file(TO_CMAKE_PATH "${EXTRACTED}" EXTRACTED)
                    endif()
                endif()

                if(NOT EXTRACTED STREQUAL "")
                    set(IN_ALLOWED_ROOT FALSE)
                    foreach(NROOT IN LISTS NORM_ALLOWED_ROOTS)
                        string(FIND "${EXTRACTED}" "${NROOT}" POS_ROOT)
                        if(POS_ROOT EQUAL 0)
                            set(IN_ALLOWED_ROOT TRUE)
                            break()
                        endif()
                    endforeach()

                    if(NOT IN_ALLOWED_ROOT AND NOT EXTRACTED IN_LIST ALLOWED_SYS_PATHS)
                        list(APPEND STANDALONE_ERRORS
                            "Transitive header purity violation in ${HDR_REL}: unexpected system header '${EXTRACTED}'"
                        )
                    endif()
                endif()
            endforeach()

            math(EXPR STANDALONE_COUNT "${STANDALONE_COUNT} + 1")
        endforeach()
    endforeach()

    list(LENGTH STANDALONE_ERRORS STANDALONE_ERR_COUNT)
    if(STANDALONE_ERR_COUNT GREATER 0)
        set(SREPORT "")
        foreach(SE IN LISTS STANDALONE_ERRORS)
            string(APPEND SREPORT "  ${SE}\n")
        endforeach()
        message(FATAL_ERROR
            "[keel-guidelines] Standalone header purity failed for '${KG_TARGET}' (${STANDALONE_ERR_COUNT} error(s)):\n${SREPORT}"
        )
    endif()

    message(STATUS "[keel-guidelines] Standalone header purity passed for '${KG_TARGET}' (${STANDALONE_COUNT} headers).")
endif()

if(DEFINED STAMP_FILE AND NOT "${STAMP_FILE}" STREQUAL "")
    get_filename_component(STAMP_DIR "${STAMP_FILE}" DIRECTORY)
    file(MAKE_DIRECTORY "${STAMP_DIR}")
    file(WRITE "${STAMP_FILE}" "ok\n")
endif()
