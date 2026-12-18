#pragma once

#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/memory.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace keel {

// Hardware CPU core, socket/NUMA, process-quota, and data-cache hierarchy snapshot.
// Queried once from the OS/CPU and cached lock-free for the lifetime of the process.
struct CpuTopology {
    u32 logical_cores = 1;
    u32 physical_cores = 1;
    u32 performance_cores = 1;
    u32 efficiency_cores = 0;
    u32 available_cores = 1;
    u32 packages = 1;
    u32 numa_nodes = 1;

    usize cache_line_bytes = kCacheLineSize;
    usize l1d_bytes = 32 * 1024;
    usize l2_bytes = 512 * 1024;
    usize l3_bytes = 0;
};

struct X86CpuFeatures {
    // SIMD & matrix extensions
    bool sse2 = false;
    bool sse3 = false;
    bool ssse3 = false;
    bool sse4_1 = false;
    bool sse4_2 = false;
    bool avx = false;
    bool f16c = false;
    bool fma = false;
    bool avx2 = false;
    bool avx_vnni = false;
    bool avx512f = false;
    bool avx512cd = false;
    bool avx512bw = false;
    bool avx512dq = false;
    bool avx512vl = false;
    bool avx512ifma = false;
    bool avx512vbmi = false;
    bool avx512vbmi2 = false;
    bool avx512vnni = false;
    bool avx512bitalg = false;
    bool avx512vpopcntdq = false;
    bool avx512bf16 = false;
    bool avx512fp16 = false;
    bool amx_tile = false;
    bool amx_int8 = false;
    bool amx_bf16 = false;
    bool amx_fp16 = false;
    u8 avx10_version = 0; // 0 = unsupported, 1 = AVX10.1, 2 = AVX10.2, ...
    bool avx10_512 = false; // 512-bit vector width supported under Intel AVX10 (CPUID.0x24.0:EBX[18])

    // Scalar bit manipulation, atomics & endianness
    bool popcnt = false;
    bool lzcnt = false;
    bool bmi1 = false;
    bool bmi2 = false;
    bool adx = false;
    bool movbe = false;
    bool cx16 = false;

    // Crypto, Galois Field & hardware RNG
    bool pclmulqdq = false;
    bool aes = false;
    bool vaes = false;
    bool vpclmulqdq = false;
    bool gfni = false;
    bool sha = false;
    bool sha512 = false;
    bool rdrand = false;
    bool rdseed = false;
};

struct ArmCpuFeatures {
    // SIMD & matrix extensions
    bool neon = false;
    bool fp16 = false;
    bool fhm = false;
    bool bf16 = false;
    bool dotprod = false;
    bool i8mm = false;
    bool fcma = false;
    bool jscvt = false;
    bool sve = false;
    bool sve2 = false;
    bool sme = false;
    bool sme2 = false;

    // Scalar CRC, atomics & release-consistency loads
    bool crc32 = false;
    bool lse = false;
    bool rcpc = false;

    // Crypto, SHA-3 bitwise (eor3/rax1/xar/bcax) & hardware RNG
    bool aes = false;
    bool pmull = false;
    bool sha1 = false;
    bool sha2 = false;
    bool sha512 = false;
    bool sha3 = false;
    bool rndr = false;
};

struct RiscvCpuFeatures {
    bool v = false;    // Ratified RVV 1.0 (VLEN >= 128, tail/mask agnostic)
    bool zba = false;  // Address-generation shift-add
    bool zbb = false;  // Basic bit manipulation (clz/ctz/cpop/rol/ror/rev8/min/max)
    bool zbc = false;  // Carry-less multiplication (clmul)
    bool zbs = false;  // Single-bit operations
    bool zfh = false;  // Half-precision floating-point (FP16)
    bool zvbb = false; // Vector basic bit manipulation
};

struct WasmCpuFeatures {
    bool simd128 = false;
    bool relaxed_simd = false;
};

// Runtime-detected CPU SIMD and ISA extension flags (including OS XSAVE/YMM/ZMM/AMX validation).
struct CpuFeatures {
    X86CpuFeatures x86{};
    ArmCpuFeatures arm{};
    RiscvCpuFeatures riscv{};
    WasmCpuFeatures wasm{};

    // Effective widest general-purpose SIMD vector register width in bytes
    // (16, 32, 64 on x86/NEON/WASM, or runtime SVE/RVV vector byte length).
    usize max_simd_bytes = 16;
};

// Static compile-time target OS name ("Windows", "macOS", "Linux", "WebAssembly", "FreeBSD", "Unix", "Unknown").
[[nodiscard]] constexpr StringRef sys_os_name() noexcept {
#if defined(__EMSCRIPTEN__)
    return "WebAssembly";
#elif defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#elif defined(__FreeBSD__)
    return "FreeBSD";
#elif defined(__unix__)
    return "Unix";
#else
    return "Unknown";
#endif
}

// Static compile-time CPU architecture ("x86_64", "arm64", "x86", "arm", "wasm32", "wasm64", "riscv64", "unknown").
[[nodiscard]] constexpr StringRef sys_cpu_arch() noexcept {
#if defined(__wasm64__)
    return "wasm64";
#elif defined(__wasm32__) || defined(__EMSCRIPTEN__)
    return "wasm32";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#elif defined(__riscv) && (__riscv_xlen == 64)
    return "riscv64";
#else
    return "unknown";
#endif
}

// Logical CPU hardware thread count (>= 1).
[[nodiscard]] u32 sys_cpu_count() noexcept;

// Physical CPU core count bounded by OS process affinity and cgroup/container quotas (>= 1).
[[nodiscard]] u32 sys_physical_cpu_count() noexcept;

// Logical CPU count effectively available to the current process under affinity and cgroup quotas (>= 1).
[[nodiscard]] u32 sys_available_cpu_count() noexcept;

// Cached CPU core, socket/NUMA, process-quota, and L1d/L2/L3 cache topology.
[[nodiscard]] const CpuTopology& sys_cpu_topology() noexcept;

// Cached runtime SIMD / ISA capability flags.
[[nodiscard]] const CpuFeatures& sys_cpu_features() noexcept;

// Human-readable CPU model / brand string (e.g. "AMD Ryzen 9 5900X...", "Apple M3 Max"; falls back to sys_cpu_arch()).
[[nodiscard]] String sys_cpu_brand(Allocator* alloc = nullptr);

// OS virtual memory page size in bytes (e.g. 4096 or 16384 on Apple Silicon; 65536 on WebAssembly).
[[nodiscard]] usize sys_page_size() noexcept;

// Total physical RAM installed in bytes (or WebAssembly linear memory capacity; 0 if unavailable).
[[nodiscard]] u64 sys_total_ram_bytes() noexcept;

// Currently available physical RAM in bytes (0 if unavailable).
[[nodiscard]] u64 sys_available_ram_bytes() noexcept;

// Human-readable OS / kernel version string (e.g. "6.8.0-generic", "10.0.22631", "14.5", "Web").
[[nodiscard]] String sys_os_version(Allocator* alloc = nullptr);

// Active user locale identifier (e.g. "en_US", "ru_RU", "en-US"; "C" or empty string if indeterminate).
[[nodiscard]] String sys_locale(Allocator* alloc = nullptr);

// Canonicalizes a POSIX or BCP-47 locale identifier into RFC 5646 / BCP-47 form
// (e.g. "RU_ru.UTF-8@euro" -> "ru-RU", "zh_hans_cn" -> "zh-Hans-CN", "de_DE:en_US" -> "de-DE").
// Returns kNullOpt if empty, malformed, or "C" / "POSIX" / "Invariant".
[[nodiscard]] Optional<FixedString<32>> normalize_locale_bcp47(StringRef raw) noexcept;

// Active user regional/system locale tag in canonical BCP-47 form (e.g. "en-US", "ru-RU"),
// or kNullOpt if indeterminate ("C" / "POSIX"). Zero heap allocations.
[[nodiscard]] Optional<FixedString<32>> sys_locale_bcp47() noexcept;

// Preferred user UI display language tag in canonical BCP-47 form (e.g. "en-US", "de-DE"),
// falling back to sys_locale_bcp47() when no distinct UI language is configured. Zero heap allocations.
[[nodiscard]] Optional<FixedString<32>> sys_ui_locale_bcp47() noexcept;

} // namespace keel
