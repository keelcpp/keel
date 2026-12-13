cmake_minimum_required(VERSION 3.21)
project(keel VERSION 1.5.3 LANGUAGES CXX)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/KeelGuidelines.cmake")

option(KEEL_UNITY_BUILD "Compile keel as a single unity translation unit (src/keel_unity.cpp)" OFF)
option(KEEL_NO_EXCEPTIONS_RTTI "Compile keel without C++ exceptions and RTTI" OFF)
option(KEEL_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in keel" ${PROJECT_IS_TOP_LEVEL})
option(KEEL_BUILD_TESTS "Build keel unit tests and header purity checks" ${PROJECT_IS_TOP_LEVEL})
option(KEEL_BUILD_BENCHMARKS "Build keel benchmarks against std" ${PROJECT_IS_TOP_LEVEL})

if(KEEL_UNITY_BUILD)
    set(KEEL_SOURCES src/keel_unity.cpp)
else()
    set(KEEL_SOURCES
        src/core.cpp
        src/atomic.cpp
        src/calendar.cpp
        src/math.cpp
        src/complex.cpp
        src/memory.cpp
        src/utf8.cpp
        src/number.cpp
        src/format.cpp
        src/io.cpp
        src/fs.cpp
        src/fs_watch.cpp
        src/mmap.cpp
        src/env.cpp
        src/process.cpp
        src/dynlib.cpp
        src/os_random.cpp
        src/os_signal.cpp
        src/sync.cpp
        src/thread.cpp
        src/thread_pool.cpp
        src/sysinfo.cpp
        src/tensor_layout.cpp
        src/time.cpp
    )
endif()

add_library(keel STATIC ${KEEL_SOURCES})
add_library(keel::keel ALIAS keel)

if(NOT WIN32 AND NOT EMSCRIPTEN)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(keel PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

target_compile_features(keel PUBLIC cxx_std_20)
set_target_properties(keel PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(keel PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

if(MSVC)
    if(KEEL_NO_EXCEPTIONS_RTTI)
        string(REGEX REPLACE "/EH[a-z]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        string(REGEX REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        target_compile_options(keel PUBLIC /EHs-c- /GR-)
        target_compile_definitions(keel PUBLIC _HAS_EXCEPTIONS=0)
    endif()
else()
    if(KEEL_NO_EXCEPTIONS_RTTI)
        target_compile_options(keel PUBLIC -fno-exceptions -fno-rtti)
    endif()
endif()

# Enforce strict keel guidelines on all public headers (except core.h/interop_std.h) and pure C++ sources
keel_enforce_guidelines(keel
    SCOPE ALL
    BAN_STL ON
    BAN_RAW_INTS ALL
    BAN_RAW_FLOATS ALL
    BAN_ARITHMETIC_STATIC_CAST ALL
    BAN_VOID_CAST ALL
    ALLOW_STDEXCEPT OFF
    HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
    EXCLUDE_FILES
        "/include/keel/core\\.h$"
        "/include/keel/interop_std\\.h$"
        "/src/(atomic|core|dynlib|env|fs|fs_watch|io|math|memory|mmap|os_random|os_signal|process|sync|sysinfo|thread|thread_pool|time)\\.cpp$"
    STANDALONE_HEADERS OFF
    WARNINGS ON
    WARNINGS_AS_ERRORS ${KEEL_WARNINGS_AS_ERRORS}
)

# Guard the OS/CRT platform wrapper layer in src/ against accidental C++ STL header leaks
add_library(keel_os_stl_guard INTERFACE)
keel_enforce_guidelines(keel_os_stl_guard
    SCOPE ALL
    BAN_STL OFF
    BAN_RAW_INTS OFF
    BAN_RAW_FLOATS OFF
    BAN_ARITHMETIC_STATIC_CAST OFF
    BAN_VOID_CAST OFF
    SCAN_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src"
    FORBID_HEADERS
        algorithm any array atomic barrier bit bitset charconv chrono compare complex concepts
        condition_variable coroutine deque execution expected filesystem flat_map flat_set format
        forward_list fstream functional future generator iomanip ios iosfwd iostream istream
        iterator latch limits list locale map mdspan memory memory_resource mutex numbers numeric
        optional ostream print queue random ranges ratio regex scoped_allocator semaphore set
        shared_mutex source_location span spanstream sstream stack stdexcept stop_token streambuf
        string string_view strstream syncstream system_error thread tuple type_traits typeindex
        typeinfo unordered_map unordered_set utility valarray variant vector
    WARNINGS OFF
)
add_dependencies(keel keel_os_stl_guard_keel_guidelines)

# Install & package support (`find_package(keel)`)
include(CMakePackageConfigHelpers)
install(TARGETS keel EXPORT keelTargets
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY include/keel DESTINATION include)
install(EXPORT keelTargets
    FILE keelTargets.cmake
    NAMESPACE keel::
    DESTINATION lib/cmake/keel
)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/keelConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/keelConfig.cmake"
    INSTALL_DESTINATION lib/cmake/keel
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/keelConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/keelConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/keelConfigVersion.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/KeelGuidelines.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/KeelCheckGuidelines.cmake"
    DESTINATION lib/cmake/keel
)

if(KEEL_BUILD_TESTS)
    enable_testing()

    add_executable(test_keel tests/test_keel.cpp)
    target_link_libraries(test_keel PRIVATE keel::keel)
    keel_enforce_guidelines(test_keel
        SCOPE ALL
        BAN_STL ON
        BAN_RAW_INTS ALL
        BAN_RAW_FLOATS ALL
        BAN_ARITHMETIC_STATIC_CAST ALL
        BAN_VOID_CAST ALL
        ALLOW_STDEXCEPT OFF
        WARNINGS ON
        WARNINGS_AS_ERRORS ${KEEL_WARNINGS_AS_ERRORS}
    )

    add_test(NAME test_keel COMMAND test_keel)

    string(REPLACE ";" "|" KEEL_STD_INC_JOINED "${CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES}")
    add_test(
        NAME test_header_purity
        COMMAND ${CMAKE_COMMAND}
            "-DKEEL_INCLUDE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DCOMPILER_PATH=${CMAKE_CXX_COMPILER}"
            "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DSTD_INC_DIRS=${KEEL_STD_INC_JOINED}"
            "-DCMAKE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckHeaderPurity.cmake"
    )

    add_test(
        NAME test_guidelines
        COMMAND ${CMAKE_COMMAND}
            "-DCHECK_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/cmake/KeelCheckGuidelines.cmake"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/guidelines_selftest"
            "-DKEEL_INCLUDE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DCOMPILER_PATH=${CMAKE_CXX_COMPILER}"
            "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DSTD_INC_DIRS=${CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_guidelines.cmake"
    )
endif()

if(KEEL_BUILD_BENCHMARKS)
    add_executable(bench_keel benchmarks/bench_keel.cpp)
    target_link_libraries(bench_keel PRIVATE keel::keel)
    keel_enforce_guidelines(bench_keel
        SCOPE ALL
        BAN_STL ON
        BAN_RAW_INTS ALL
        BAN_RAW_FLOATS ALL
        BAN_ARITHMETIC_STATIC_CAST ALL
        BAN_VOID_CAST ALL
        ALLOW_STDEXCEPT OFF
        WARNINGS ON
        WARNINGS_AS_ERRORS ${KEEL_WARNINGS_AS_ERRORS}
    )
endif()
