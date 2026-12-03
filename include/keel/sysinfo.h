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

// Runtime-detected CPU SIMD / instruction-set extension flags (including OS XSAVE/YMM/ZMM validation).
struct CpuFeatures {
    // x86 / x86_64
    bool sse2 = false;
    bool sse3 = false;
    bool ssse3 = false;
    bool sse4_1 = false;
    bool sse4_2 = false;
    bool popcnt = false;
    bool bmi1 = false;
    bool bmi2 = false;
    bool lzcnt = false;
    bool avx = false;
    bool avx2 = false;
    bool fma = false;
    bool f16c = false;
    bool avx512f = false;
    bool avx512bw = false;
    bool avx512dq = false;
    bool avx512vl = false;
    bool avx512vnni = false;

    // ARM / AArch64
    bool neon = false;
    bool fp16 = false;
    bool dotprod = false;
    bool sve = false;
    bool sve2 = false;

    // RISC-V / WebAssembly
    bool rvv = false;
    bool wasm_simd128 = false;

    // Effective widest SIMD vector register width in bytes (16, 32, 64, or runtime SVE/RVV byte length).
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
