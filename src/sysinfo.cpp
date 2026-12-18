#include "keel/sysinfo.h"
#include "keel/arena.h"
#include "keel/env.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/number.h"
#include "keel/small_array.h"
#include "keel/sync.h"
#include "keel/thread_pool.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#elif defined(_WIN32)
#include "win32_compat.h"
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif
#ifndef MUI_LANGUAGE_NAME
#define MUI_LANGUAGE_NAME 0x8
#endif
#else
#include <cstdlib>
#include <sys/utsname.h>
#include <unistd.h>
#if defined(__linux__)
#include <sched.h>
#include <sys/auxv.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <mach/mach.h>
#include <sys/sysctl.h>
#elif defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__) || defined(__OpenBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#if defined(__FreeBSD__)
#include <sys/auxv.h>
#include <sys/param.h>
#include <sys/cpuset.h>
#endif
#endif
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#define KEEL_SYSINFO_X86 1
#endif

namespace keel {

namespace detail::sysinfo_impl {

[[nodiscard]] inline StringRef trim_ws(StringRef s) noexcept {
    usize b = 0;
    usize e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n' || s[b] == '\0')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n' || s[e - 1] == '\0')) {
        --e;
    }
    return s.substr(b, e - b);
}

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__)

[[nodiscard]] inline u64 bsd_sysctl_u64(const char* name) noexcept {
    u64 v64 = 0;
    usize sz64 = sizeof(v64);
    if (::sysctlbyname(name, &v64, &sz64, nullptr, 0) == 0 && sz64 == sizeof(v64) && v64 > 0) {
        return v64;
    }
    u32 v32 = 0;
    usize sz32 = sizeof(v32);
    if (::sysctlbyname(name, &v32, &sz32, nullptr, 0) == 0 && sz32 == sizeof(v32) && v32 > 0) {
        return static_cast<u64>(v32);
    }
    return 0ULL;
}

#endif

#if defined(KEEL_SYSINFO_X86)

inline void x86_cpuid(u32 leaf, u32 subleaf, u32 regs[4]) noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
    int r[4]{};
    __cpuidex(r, static_cast<int>(leaf), static_cast<int>(subleaf));
    regs[0] = static_cast<u32>(r[0]);
    regs[1] = static_cast<u32>(r[1]);
    regs[2] = static_cast<u32>(r[2]);
    regs[3] = static_cast<u32>(r[3]);
#elif defined(__i386__) && defined(__PIC__)
    __asm__ __volatile__("xchgl %%ebx, %1\n\tcpuid\n\txchgl %%ebx, %1"
                         : "=a"(regs[0]), "=&r"(regs[1]), "=c"(regs[2]), "=d"(regs[3])
                         : "a"(leaf), "c"(subleaf));
#else
    __asm__ __volatile__("cpuid"
                         : "=a"(regs[0]), "=b"(regs[1]), "=c"(regs[2]), "=d"(regs[3])
                         : "a"(leaf), "c"(subleaf));
#endif
}

[[nodiscard]] inline u64 x86_xgetbv0() noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
    return static_cast<u64>(_xgetbv(0));
#else
    u32 eax = 0;
    u32 edx = 0;
    __asm__ __volatile__(".byte 0x0f, 0x01, 0xd0" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<u64>(edx) << 32) | static_cast<u64>(eax);
#endif
}

[[nodiscard]] inline bool x86_is_hybrid_cpu() noexcept {
    u32 r0[4]{};
    x86_cpuid(0u, 0u, r0);
    if (r0[0] < 7u) return false;
    u32 r7[4]{};
    x86_cpuid(7u, 0u, r7);
    return ((r7[3] >> 15) & 1u) != 0u;
}

inline void x86_fill_caches_from_leaf(u32 cache_leaf, CpuTopology& topo, bool need_l1, bool need_l2,
                                      bool need_l3) noexcept {
    for (u32 sub = 0u; sub < 16u; ++sub) {
        u32 r[4]{};
        x86_cpuid(cache_leaf, sub, r);
        const u32 ctype = r[0] & 0x1Fu;
        if (ctype == 0u) break;
        const u32 level = (r[0] >> 5) & 0x7u;
        const usize line = static_cast<usize>((r[1] & 0xFFFu) + 1u);
        const usize parts = static_cast<usize>(((r[1] >> 12) & 0x3FFu) + 1u);
        const usize ways = static_cast<usize>(((r[1] >> 22) & 0x3FFu) + 1u);
        const usize sets = static_cast<usize>(r[2]) + 1u;
        const usize bytes = ways * parts * line * sets;
        if (level == 1u && (ctype == 1u || ctype == 3u)) {
            if (line >= 16u && line <= 256u) topo.cache_line_bytes = line;
            if (need_l1 && bytes > 0u) topo.l1d_bytes = bytes;
        } else if (level == 2u && (ctype == 1u || ctype == 3u)) {
            if (need_l2 && bytes > 0u) topo.l2_bytes = bytes;
        } else if (level == 3u && (ctype == 1u || ctype == 3u)) {
            if (need_l3 && bytes > topo.l3_bytes) topo.l3_bytes = bytes;
        }
    }
}

inline void x86_fill_caches_fallback(CpuTopology& topo, bool has_l1, bool has_l2, bool has_l3) noexcept {
    if (has_l1 && has_l2 && has_l3) return;
    u32 r0[4]{};
    x86_cpuid(0u, 0u, r0);
    if (r0[0] >= 4u) {
        u32 probe[4]{};
        x86_cpuid(4u, 0u, probe);
        if ((probe[0] & 0x1Fu) != 0u) {
            x86_fill_caches_from_leaf(4u, topo, !has_l1, !has_l2, !has_l3);
            return;
        }
    }
    u32 ext0[4]{};
    x86_cpuid(0x80000000u, 0u, ext0);
    if (ext0[0] >= 0x8000001Du) {
        x86_fill_caches_from_leaf(0x8000001Du, topo, !has_l1, !has_l2, !has_l3);
    }
}

#if defined(__APPLE__)
[[nodiscard]] inline bool apple_has_os_avx512() noexcept {
    if (bsd_sysctl_u64("hw.optional.avx512f") == 0ULL) return false;
    // macOS 12.1 and earlier (Darwin < 21.3.0) had a kernel context-switch bug on k0-k7 / ZMM16-31,
    // and macOS lazily leaves XCR0[7:5] == 0 until the first AVX-512 instruction on a thread.
    struct utsname un{};
    if (::uname(&un) != 0) return false;
    const StringRef rel(un.release);
    const usize d1 = rel.find('.');
    if (d1 == kInvalidIndex) return false;
    auto maj = parse_u64(rel.substr(0, d1));
    if (!maj.is_ok()) return false;
    if (*maj > 21ULL) return true;
    if (*maj < 21ULL) return false;
    const StringRef rest = rel.substr(d1 + 1u);
    const usize d2 = rest.find('.');
    auto min_v = parse_u64((d2 == kInvalidIndex) ? rest : rest.substr(0, d2));
    return min_v.is_ok() && (*min_v >= 3ULL);
}
#endif

#if defined(__linux__) && (defined(__x86_64__) || defined(_M_X64))
[[nodiscard]] inline bool linux_has_amx_perm() noexcept {
#if defined(SYS_arch_prctl)
    unsigned long bitmask = 0UL;
    // ARCH_GET_XCOMP_PERM (0x1022): bit 18 (XFEATURE_XTILEDATA) must be granted or AMX instructions raise SIGILL.
    if (::syscall(SYS_arch_prctl, 0x1022, &bitmask) == 0) {
        return ((bitmask >> 18) & 1UL) != 0UL;
    }
#endif
    return false;
}
#endif

inline void x86_detect_features(CpuFeatures& f) noexcept {
    u32 r0[4]{};
    x86_cpuid(0u, 0u, r0);
    const u32 max_basic = r0[0];
    if (max_basic >= 1u) {
        u32 r1[4]{};
        x86_cpuid(1u, 0u, r1);
        const u32 ecx = r1[2];
        const u32 edx = r1[3];

        f.x86.sse2 = ((edx >> 26) & 1u) != 0u;
        f.x86.sse3 = f.x86.sse2 && ((ecx & 1u) != 0u);
        f.x86.pclmulqdq = f.x86.sse2 && (((ecx >> 1) & 1u) != 0u);
        f.x86.ssse3 = f.x86.sse3 && (((ecx >> 9) & 1u) != 0u);
        f.x86.cx16 = ((ecx >> 13) & 1u) != 0u;
        f.x86.sse4_1 = f.x86.ssse3 && (((ecx >> 19) & 1u) != 0u);
        f.x86.sse4_2 = f.x86.sse4_1 && (((ecx >> 20) & 1u) != 0u);
        f.x86.movbe = ((ecx >> 22) & 1u) != 0u;
        f.x86.popcnt = ((ecx >> 23) & 1u) != 0u;
        f.x86.aes = f.x86.sse2 && (((ecx >> 25) & 1u) != 0u);
        f.x86.rdrand = ((ecx >> 30) & 1u) != 0u;

        const bool xsave = ((ecx >> 26) & 1u) != 0u;
        const bool osxsave = ((ecx >> 27) & 1u) != 0u;
        const u64 xcr0 = (xsave && osxsave) ? x86_xgetbv0() : 0ULL;
        const bool os_avx = (xcr0 & 0x6ULL) == 0x6ULL;
#if defined(__APPLE__)
        const bool os_avx512 = os_avx && apple_has_os_avx512();
#else
        const bool os_avx512 = os_avx && ((xcr0 & 0xE0ULL) == 0xE0ULL);
#endif
        bool os_amx = (xcr0 & 0x60000ULL) == 0x60000ULL;
#if defined(__linux__) && (defined(__x86_64__) || defined(_M_X64))
        if (os_amx && !linux_has_amx_perm()) os_amx = false;
#elif defined(__linux__)
        os_amx = false;
#endif

        if (os_avx && f.x86.sse4_2) {
            f.x86.avx = ((ecx >> 28) & 1u) != 0u;
            if (f.x86.avx) {
                f.x86.fma = ((ecx >> 12) & 1u) != 0u;
                f.x86.f16c = ((ecx >> 29) & 1u) != 0u;
            }
        }

        if (max_basic >= 7u) {
            u32 r7[4]{};
            x86_cpuid(7u, 0u, r7);
            const u32 max_sub7 = r7[0];
            const u32 ebx7 = r7[1];
            const u32 ecx7 = r7[2];
            const u32 edx7 = r7[3];

            f.x86.bmi1 = ((ebx7 >> 3) & 1u) != 0u;
            f.x86.bmi2 = ((ebx7 >> 8) & 1u) != 0u;
            f.x86.rdseed = ((ebx7 >> 18) & 1u) != 0u;
            f.x86.adx = ((ebx7 >> 19) & 1u) != 0u;
            f.x86.sha = f.x86.sse2 && (((ebx7 >> 29) & 1u) != 0u);
            f.x86.gfni = f.x86.sse2 && (((ecx7 >> 8) & 1u) != 0u);

            if (f.x86.avx) {
                f.x86.avx2 = ((ebx7 >> 5) & 1u) != 0u;
                f.x86.vaes = f.x86.aes && (((ecx7 >> 9) & 1u) != 0u);
                f.x86.vpclmulqdq = f.x86.pclmulqdq && (((ecx7 >> 10) & 1u) != 0u);
            }

            if (os_avx512 && f.x86.avx2) {
                f.x86.avx512f = ((ebx7 >> 16) & 1u) != 0u;
                if (f.x86.avx512f) {
                    f.x86.avx512dq = ((ebx7 >> 17) & 1u) != 0u;
                    f.x86.avx512ifma = ((ebx7 >> 21) & 1u) != 0u;
                    f.x86.avx512cd = ((ebx7 >> 28) & 1u) != 0u;
                    f.x86.avx512bw = ((ebx7 >> 30) & 1u) != 0u;
                    f.x86.avx512vl = ((ebx7 >> 31) & 1u) != 0u;
                    f.x86.avx512vbmi = ((ecx7 >> 1) & 1u) != 0u;
                    f.x86.avx512vbmi2 = ((ecx7 >> 6) & 1u) != 0u;
                    f.x86.avx512vnni = ((ecx7 >> 11) & 1u) != 0u;
                    f.x86.avx512bitalg = ((ecx7 >> 12) & 1u) != 0u;
                    f.x86.avx512vpopcntdq = ((ecx7 >> 14) & 1u) != 0u;
                    f.x86.avx512fp16 = ((edx7 >> 23) & 1u) != 0u;
                }
            }

            if (os_amx) {
                f.x86.amx_tile = ((edx7 >> 24) & 1u) != 0u;
                if (f.x86.amx_tile) {
                    f.x86.amx_bf16 = ((edx7 >> 22) & 1u) != 0u;
                    f.x86.amx_int8 = ((edx7 >> 25) & 1u) != 0u;
                }
            }

            if (max_sub7 >= 1u) {
                u32 r7_1[4]{};
                x86_cpuid(7u, 1u, r7_1);
                const u32 eax7_1 = r7_1[0];
                const u32 edx7_1 = r7_1[3];

                if (f.x86.avx) {
                    f.x86.sha512 = (eax7_1 & 1u) != 0u;
                    f.x86.avx_vnni = ((eax7_1 >> 4) & 1u) != 0u;
                }
                if (f.x86.avx512f) {
                    f.x86.avx512bf16 = ((eax7_1 >> 5) & 1u) != 0u;
                }
                if (f.x86.amx_tile) {
                    f.x86.amx_fp16 = ((eax7_1 >> 21) & 1u) != 0u;
                }
                if (os_avx512 && f.x86.avx2 && (((edx7_1 >> 19) & 1u) != 0u) && max_basic >= 0x24u) {
                    u32 r24[4]{};
                    x86_cpuid(0x24u, 0u, r24);
                    const u8 ver = static_cast<u8>(r24[1] & 0xFFu);
                    f.x86.avx10_version = (ver > 0u) ? ver : 1u;
                    f.x86.avx10_512 = ((r24[1] >> 18) & 1u) != 0u;
                }
            }
        }
    }

    u32 ext0[4]{};
    x86_cpuid(0x80000000u, 0u, ext0);
    if (ext0[0] >= 0x80000001u) {
        u32 ext1[4]{};
        x86_cpuid(0x80000001u, 0u, ext1);
        f.x86.lzcnt = ((ext1[2] >> 5) & 1u) != 0u;
    }

    f.max_simd_bytes = (f.x86.avx512f || f.x86.avx10_512) ? 64u : (f.x86.avx ? 32u : 16u);
}

[[nodiscard]] inline usize x86_read_brand(char out[64]) noexcept {
    u32 ext0[4]{};
    x86_cpuid(0x80000000u, 0u, ext0);
    if (ext0[0] < 0x80000004u) return 0u;
    char raw[49]{};
    for (u32 i = 0u; i < 3u; ++i) {
        u32 r[4]{};
        x86_cpuid(0x80000002u + i, 0u, r);
        mem_copy(raw + i * 16u, r, 16u);
    }
    raw[48] = '\0';
    const StringRef trimmed = trim_ws(StringRef(raw, 48u));
    if (trimmed.empty()) return 0u;
    usize len = trimmed.size();
    if (len > 63u) len = 63u;
    mem_copy(out, trimmed.data(), len);
    out[len] = '\0';
    return len;
}

#endif // KEEL_SYSINFO_X86

#if defined(__linux__)

[[nodiscard]] inline u32 count_cpulist_entries(StringRef s) noexcept {
    s = trim_ws(s);
    if (s.empty()) return 0u;
    u32 count = 0u;
    usize pos = 0;
    const usize len = s.size();
    while (pos < len) {
        usize comma = s.find(',', pos);
        if (comma == kInvalidIndex) comma = len;
        const StringRef tok = trim_ws(s.substr(pos, comma - pos));
        pos = (comma < len) ? (comma + 1u) : len;
        if (tok.empty()) continue;

        const usize dash = tok.find('-');
        if (dash == kInvalidIndex) {
            if (parse_u64(tok).is_ok()) ++count;
        } else {
            auto pa = parse_u64(trim_ws(tok.substr(0, dash)));
            auto pb = parse_u64(trim_ws(tok.substr(dash + 1u)));
            if (pa.is_ok() && pb.is_ok() && *pb >= *pa) {
                count += static_cast<u32>(*pb - *pa + 1ULL);
            }
        }
    }
    return count;
}

[[nodiscard]] inline usize parse_cache_size_str(StringRef s) noexcept {
    s = trim_ws(s);
    if (s.empty()) return 0u;
    usize mult = 1u;
    const char last = s[s.size() - 1u];
    if (last == 'K' || last == 'k') {
        mult = 1024u;
        s = s.substr(0, s.size() - 1u);
    } else if (last == 'M' || last == 'm') {
        mult = 1024u * 1024u;
        s = s.substr(0, s.size() - 1u);
    } else if (last == 'G' || last == 'g') {
        mult = 1024u * 1024u * 1024u;
        s = s.substr(0, s.size() - 1u);
    }
    auto val = parse_u64(trim_ws(s));
    if (!val.is_ok()) return 0u;
    return static_cast<usize>(*val) * mult;
}

[[nodiscard]] inline u32 linux_affinity_cores(u32 fallback) noexcept {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (::sched_getaffinity(0, sizeof(mask), &mask) == 0) {
        u32 cnt = 0u;
        for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
            if (CPU_ISSET(cpu, &mask)) ++cnt;
        }
        if (cnt > 0u) return cnt;
    }
    return fallback;
}

[[nodiscard]] inline u32 linux_cgroup_quota_cores(Allocator* scratch_alloc) noexcept {
    // cgroup v2: "/sys/fs/cgroup/cpu.max" -> "<quota> <period>" (or "max <period>")
    if (auto v2 = fs_read_text("/sys/fs/cgroup/cpu.max", scratch_alloc); v2.is_ok()) {
        const StringRef s = trim_ws(v2->as_ref());
        const usize sp = s.find(' ');
        if (sp != kInvalidIndex) {
            const StringRef q_str = trim_ws(s.substr(0, sp));
            const StringRef p_str = trim_ws(s.substr(sp + 1u));
            if (q_str != "max") {
                auto q = parse_u64(q_str);
                auto p = parse_u64(p_str);
                if (q.is_ok() && p.is_ok() && *q > 0ULL && *p > 0ULL) {
                    const u64 ceil_cores = (*q + *p - 1ULL) / *p;
                    return (ceil_cores > 0ULL) ? static_cast<u32>(ceil_cores) : 1u;
                }
            }
        }
    }
    // cgroup v1: cpu.cfs_quota_us / cpu.cfs_period_us
    auto q1_txt = fs_read_text("/sys/fs/cgroup/cpu/cpu.cfs_quota_us", scratch_alloc);
    auto p1_txt = fs_read_text("/sys/fs/cgroup/cpu/cpu.cfs_period_us", scratch_alloc);
    if (q1_txt.is_ok() && p1_txt.is_ok()) {
        auto q1 = parse_i64(trim_ws(q1_txt->as_ref()));
        auto p1 = parse_u64(trim_ws(p1_txt->as_ref()));
        if (q1.is_ok() && p1.is_ok() && *q1 > 0 && *p1 > 0ULL) {
            const u64 qu = static_cast<u64>(*q1);
            const u64 ceil_cores = (qu + *p1 - 1ULL) / *p1;
            return (ceil_cores > 0ULL) ? static_cast<u32>(ceil_cores) : 1u;
        }
    }
    return 0u;
}

inline void linux_populate_topology(CpuTopology& topo) noexcept {
    ArenaTemp scratch = get_scratch();
    Allocator* sa = scratch.allocator();

    u32 avail = linux_affinity_cores(topo.logical_cores);
    const u32 cg_cores = linux_cgroup_quota_cores(sa);
    if (cg_cores > 0u && cg_cores < avail) avail = cg_cores;
    if (avail > topo.logical_cores) avail = topo.logical_cores;
    topo.available_cores = (avail > 0u) ? avail : 1u;

    if (auto node_txt = fs_read_text("/sys/devices/system/node/online", sa); node_txt.is_ok()) {
        const u32 nodes = count_cpulist_entries(node_txt->as_ref());
        if (nodes > 0u) topo.numa_nodes = nodes;
    }

    bool has_l1 = false;
    bool has_l2 = false;
    bool has_l3 = false;
    for (u32 idx = 0u; idx < 6u; ++idx) {
        FixedString<96> base = format_fixed<96>("/sys/devices/system/cpu/cpu0/cache/index{}", idx);
        FixedString<128> lvl_p = format_fixed<128>("{}/level", base.as_ref());
        auto lvl_txt = fs_read_text(lvl_p.as_ref(), sa);
        if (!lvl_txt.is_ok()) break;
        auto lvl = parse_u64(trim_ws(lvl_txt->as_ref()));
        if (!lvl.is_ok()) continue;

        FixedString<128> type_p = format_fixed<128>("{}/type", base.as_ref());
        StringRef ctype = "Unified";
        String type_str(sa);
        if (auto t_res = fs_read_text(type_p.as_ref(), sa); t_res.is_ok()) {
            type_str = move(*t_res);
            ctype = trim_ws(type_str.as_ref());
        }
        if (ctype == "Instruction") continue;

        FixedString<128> sz_p = format_fixed<128>("{}/size", base.as_ref());
        usize cbytes = 0u;
        if (auto s_res = fs_read_text(sz_p.as_ref(), sa); s_res.is_ok()) {
            cbytes = parse_cache_size_str(s_res->as_ref());
        }

        if (*lvl == 1ULL) {
            FixedString<128> line_p = format_fixed<128>("{}/coherency_line_size", base.as_ref());
            if (auto l_res = fs_read_text(line_p.as_ref(), sa); l_res.is_ok()) {
                if (auto lv = parse_u64(trim_ws(l_res->as_ref())); lv.is_ok() && *lv >= 16ULL && *lv <= 256ULL) {
                    topo.cache_line_bytes = as<usize>(*lv);
                }
            }
            if (cbytes > 0u) {
                topo.l1d_bytes = cbytes;
                has_l1 = true;
            }
        } else if (*lvl == 2ULL && cbytes > 0u) {
            topo.l2_bytes = cbytes;
            has_l2 = true;
        } else if (*lvl == 3ULL && cbytes > topo.l3_bytes) {
            topo.l3_bytes = cbytes;
            has_l3 = true;
        }
    }

    struct CoreEntry {
        u64 pkg_core_key = 0ULL;
        u64 capacity = 0ULL;
    };
    SmallArray<CoreEntry, 256> cores(sa);
    SmallArray<u32, 16> pkgs(sa);

    auto record_pkg = [&](u32 pkg) noexcept {
        for (usize i = 0; i < pkgs.size(); ++i) {
            if (pkgs[i] == pkg) return;
        }
        pkgs.push_back(pkg);
    };

    const u32 scan_limit = (topo.logical_cores <= 2048u) ? topo.logical_cores : 2048u;
    for (u32 c = 0u; c < scan_limit; ++c) {
        FixedString<96> core_p = format_fixed<96>("/sys/devices/system/cpu/cpu{}/topology/core_id", c);
        auto core_txt = fs_read_text(core_p.as_ref(), sa);
        if (!core_txt.is_ok()) continue;
        auto core_id = parse_u64(trim_ws(core_txt->as_ref()));
        if (!core_id.is_ok()) continue;

        u32 pkg_id = 0u;
        FixedString<96> pkg_p = format_fixed<96>("/sys/devices/system/cpu/cpu{}/topology/physical_package_id", c);
        if (auto pkg_txt = fs_read_text(pkg_p.as_ref(), sa); pkg_txt.is_ok()) {
            if (auto pv = parse_u64(trim_ws(pkg_txt->as_ref())); pv.is_ok()) {
                pkg_id = as<u32>(*pv);
            }
        }
        record_pkg(pkg_id);

        u64 cap = 0ULL;
        FixedString<96> cap_p = format_fixed<96>("/sys/devices/system/cpu/cpu{}/cpu_capacity", c);
        if (auto cap_txt = fs_read_text(cap_p.as_ref(), sa); cap_txt.is_ok()) {
            if (auto cv = parse_u64(trim_ws(cap_txt->as_ref())); cv.is_ok()) cap = *cv;
        }
        if (cap == 0ULL) {
            FixedString<96> cppc_p = format_fixed<96>("/sys/devices/system/cpu/cpu{}/acpi_cppc/highest_perf", c);
            if (auto cppc_txt = fs_read_text(cppc_p.as_ref(), sa); cppc_txt.is_ok()) {
                if (auto cv = parse_u64(trim_ws(cppc_txt->as_ref())); cv.is_ok()) cap = *cv;
            }
        }

        const u64 key = (static_cast<u64>(pkg_id) << 32) | static_cast<u64>(static_cast<u32>(*core_id));
        bool found = false;
        for (usize i = 0; i < cores.size(); ++i) {
            if (cores[i].pkg_core_key == key) {
                if (cap > cores[i].capacity) cores[i].capacity = cap;
                found = true;
                break;
            }
        }
        if (!found) {
            cores.push_back(CoreEntry{key, cap});
        }
    }

    if (cores.empty()) {
        if (auto txt_res = fs_read_text("/proc/cpuinfo", sa); txt_res.is_ok()) {
            const StringRef txt = txt_res->as_ref();
            u32 cur_pkg = 0u;
            u32 cur_core = 0u;
            bool has_core = false;
            auto commit = [&]() noexcept {
                if (!has_core) return;
                record_pkg(cur_pkg);
                const u64 key = (static_cast<u64>(cur_pkg) << 32) | static_cast<u64>(cur_core);
                for (usize i = 0; i < cores.size(); ++i) {
                    if (cores[i].pkg_core_key == key) {
                        cur_pkg = 0u;
                        cur_core = 0u;
                        has_core = false;
                        return;
                    }
                }
                cores.push_back(CoreEntry{key, 0ULL});
                cur_pkg = 0u;
                cur_core = 0u;
                has_core = false;
            };

            usize pos = 0;
            while (pos < txt.size()) {
                usize nl = txt.find('\n', pos);
                if (nl == kInvalidIndex) nl = txt.size();
                const StringRef line = txt.substr(pos, nl - pos);
                pos = (nl < txt.size()) ? (nl + 1u) : txt.size();
                const usize colon = line.find(':');
                if (colon == kInvalidIndex) continue;
                const StringRef k = trim_ws(line.substr(0, colon));
                const StringRef v = trim_ws(line.substr(colon + 1u));
                if (k == "processor") {
                    commit();
                } else if (k == "physical id") {
                    if (auto p = parse_u64(v); p.is_ok()) cur_pkg = static_cast<u32>(*p);
                } else if (k == "core id") {
                    if (auto p = parse_u64(v); p.is_ok()) {
                        cur_core = static_cast<u32>(*p);
                        has_core = true;
                    }
                }
            }
            commit();
        }
    }

    if (!pkgs.empty()) {
        topo.packages = static_cast<u32>(pkgs.size());
    }
    if (!cores.empty()) {
        const u32 uc = static_cast<u32>(cores.size());
        topo.physical_cores = (uc <= topo.logical_cores) ? uc : topo.logical_cores;
    } else if (topo.logical_cores >= 2u) {
        if (auto sib = fs_read_text("/sys/devices/system/cpu/cpu0/topology/thread_siblings_list", sa); sib.is_ok()) {
            const u32 smt = count_cpulist_entries(sib->as_ref());
            if (smt >= 2u) {
                const u32 p = topo.logical_cores / smt;
                topo.physical_cores = (p > 0u) ? p : 1u;
            }
        }
    }

    u64 min_cap = Limits<u64>::kMax;
    u64 max_cap = 0ULL;
    for (usize i = 0; i < cores.size(); ++i) {
        if (cores[i].capacity > 0ULL) {
            if (cores[i].capacity < min_cap) min_cap = cores[i].capacity;
            if (cores[i].capacity > max_cap) max_cap = cores[i].capacity;
        }
    }
    if (max_cap > 0ULL && min_cap < max_cap) {
        u32 p_cnt = 0u;
        for (usize i = 0; i < cores.size(); ++i) {
            if (cores[i].capacity == max_cap) ++p_cnt;
        }
        if (p_cnt > 0u && p_cnt < topo.physical_cores) {
            topo.performance_cores = p_cnt;
            topo.efficiency_cores = topo.physical_cores - p_cnt;
        } else {
            topo.performance_cores = topo.physical_cores;
            topo.efficiency_cores = 0u;
        }
    } else {
        topo.performance_cores = topo.physical_cores;
        topo.efficiency_cores = 0u;
#if defined(KEEL_SYSINFO_X86)
        if (x86_is_hybrid_cpu() && topo.physical_cores < topo.logical_cores &&
            topo.logical_cores < 2u * topo.physical_cores) {
            topo.performance_cores = topo.logical_cores - topo.physical_cores;
            topo.efficiency_cores = topo.physical_cores - topo.performance_cores;
        }
#endif
    }

#if defined(KEEL_SYSINFO_X86)
    x86_fill_caches_fallback(topo, has_l1, has_l2, has_l3);
#else
    keel::unused(has_l1, has_l2, has_l3);
#endif
}

#endif // __linux__

inline void populate_cpu_topology_once(CpuTopology& topo) noexcept {
    u32 logical = hardware_concurrency();
    if (logical == 0u) logical = 1u;
    topo.logical_cores = logical;
    topo.physical_cores = logical;
    topo.performance_cores = logical;
    topo.efficiency_cores = 0u;
    topo.available_cores = logical;
    topo.packages = 1u;
    topo.numa_nodes = 1u;
    topo.cache_line_bytes = kCacheLineSize;
    topo.l1d_bytes = 32u * 1024u;
    topo.l2_bytes = 512u * 1024u;
    topo.l3_bytes = 0u;

#if defined(__EMSCRIPTEN__)
    return;
#elif defined(_WIN32)
    DWORD_PTR proc_mask = 0;
    DWORD_PTR sys_mask = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &proc_mask, &sys_mask) && proc_mask != 0) {
        u32 cnt = 0u;
        for (DWORD_PTR m = proc_mask; m != 0; m &= (m - 1)) ++cnt;
        if (cnt > 0u && cnt < topo.available_cores) {
            topo.available_cores = cnt;
        }
    }

    DWORD byte_len = 0;
    keel::discard(GetLogicalProcessorInformationEx(RelationAll, nullptr, &byte_len));
    bool has_l1 = false;
    bool has_l2 = false;
    bool has_l3 = false;
    if (byte_len > 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        ArenaTemp scratch = get_scratch();
        u8* buf = scratch.arena().try_alloc_array<u8>(static_cast<usize>(byte_len),
                                                      alignof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX));
        if (buf != nullptr &&
            GetLogicalProcessorInformationEx(
                RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf), &byte_len)) {
            u32 phys = 0u;
            u32 pkgs = 0u;
            u32 numa = 0u;
            BYTE min_eff = 255u;
            BYTE max_eff = 0u;
            u32 max_eff_cores = 0u;

            DWORD offset = 0;
            while (offset + sizeof(LOGICAL_PROCESSOR_RELATIONSHIP) + sizeof(DWORD) <= byte_len) {
                const auto* rec = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf + offset);
                if (rec->Size == 0u || offset + rec->Size > byte_len) break;
                if (rec->Relationship == RelationProcessorCore) {
                    ++phys;
                    const BYTE ec = rec->Processor.EfficiencyClass;
                    if (ec < min_eff) min_eff = ec;
                    if (ec > max_eff) {
                        max_eff = ec;
                        max_eff_cores = 1u;
                    } else if (ec == max_eff) {
                        ++max_eff_cores;
                    }
                } else if (rec->Relationship == RelationProcessorPackage) {
                    ++pkgs;
                } else if (rec->Relationship == RelationNumaNode) {
                    ++numa;
                } else if (rec->Relationship == RelationCache) {
                    const CACHE_RELATIONSHIP& cr = rec->Cache;
                    if (cr.Type == CacheData || cr.Type == CacheUnified) {
                        if (cr.LineSize >= 16u && cr.LineSize <= 256u && cr.Level == 1u) {
                            topo.cache_line_bytes = static_cast<usize>(cr.LineSize);
                        }
                        const usize sz = static_cast<usize>(cr.CacheSize);
                        if (cr.Level == 1u && sz > 0u) {
                            topo.l1d_bytes = sz;
                            has_l1 = true;
                        } else if (cr.Level == 2u && sz > 0u) {
                            if (!has_l2 || sz > topo.l2_bytes) topo.l2_bytes = sz;
                            has_l2 = true;
                        } else if (cr.Level == 3u && sz > topo.l3_bytes) {
                            topo.l3_bytes = sz;
                            has_l3 = true;
                        }
                    }
                }
                offset += rec->Size;
            }
            if (phys > 0u) topo.physical_cores = (phys <= logical) ? phys : logical;
            if (pkgs > 0u) topo.packages = pkgs;
            if (numa > 0u) topo.numa_nodes = numa;
            if (phys > 0u && max_eff > min_eff && max_eff_cores > 0u && max_eff_cores < topo.physical_cores) {
                topo.performance_cores = max_eff_cores;
                topo.efficiency_cores = topo.physical_cores - max_eff_cores;
            } else {
                topo.performance_cores = topo.physical_cores;
                topo.efficiency_cores = 0u;
            }
        }
    }
#if defined(KEEL_SYSINFO_X86)
    x86_fill_caches_fallback(topo, has_l1, has_l2, has_l3);
#else
    keel::unused(has_l1, has_l2, has_l3);
#endif
#elif defined(__linux__)
    linux_populate_topology(topo);
#elif defined(__APPLE__)
    if (const u64 p = bsd_sysctl_u64("hw.physicalcpu"); p > 0ULL) {
        const u32 pu = static_cast<u32>(p);
        topo.physical_cores = (pu <= logical) ? pu : logical;
    }
    if (const u64 pkgs = bsd_sysctl_u64("hw.packages"); pkgs > 0ULL) {
        topo.packages = static_cast<u32>(pkgs);
    }
    const u64 p0 = bsd_sysctl_u64("hw.perflevel0.physicalcpu");
    const u64 p1 = bsd_sysctl_u64("hw.perflevel1.physicalcpu");
    if (p0 > 0ULL && p1 > 0ULL) {
        topo.performance_cores = static_cast<u32>(p0);
        topo.efficiency_cores = static_cast<u32>(p1);
    } else {
        topo.performance_cores = topo.physical_cores;
        topo.efficiency_cores = 0u;
    }
    if (const u64 cl = bsd_sysctl_u64("hw.cachelinesize"); cl >= 16ULL && cl <= 256ULL) {
        topo.cache_line_bytes = static_cast<usize>(cl);
    }
    u64 l1 = bsd_sysctl_u64("hw.perflevel0.l1dcachesize");
    if (l1 == 0ULL) l1 = bsd_sysctl_u64("hw.l1dcachesize");
    if (l1 > 0ULL) topo.l1d_bytes = static_cast<usize>(l1);

    u64 l2 = bsd_sysctl_u64("hw.perflevel0.l2cachesize");
    if (l2 == 0ULL) l2 = bsd_sysctl_u64("hw.l2cachesize");
    if (l2 > 0ULL) topo.l2_bytes = static_cast<usize>(l2);

    const u64 l3 = bsd_sysctl_u64("hw.l3cachesize");
    if (l3 > 0ULL) topo.l3_bytes = static_cast<usize>(l3);
#elif defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__)
    u64 phys = bsd_sysctl_u64("kern.smp.cores");
    if (phys == 0ULL) phys = bsd_sysctl_u64("hw.ncpu");
    if (phys > 0ULL) {
        const u32 pu = static_cast<u32>(phys);
        topo.physical_cores = (pu <= logical) ? pu : logical;
        topo.performance_cores = topo.physical_cores;
    }
#if defined(__FreeBSD__)
    cpuset_t mask;
    CPU_ZERO(&mask);
    if (cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1, sizeof(mask), &mask) == 0) {
        u32 cnt = 0u;
        for (int i = 0; i < CPU_SETSIZE; ++i) {
            if (CPU_ISSET(i, &mask)) ++cnt;
        }
        if (cnt > 0u && cnt < topo.available_cores) topo.available_cores = cnt;
    }
#endif
#if defined(KEEL_SYSINFO_X86)
    x86_fill_caches_fallback(topo, false, false, false);
#endif
#elif defined(__OpenBSD__)
    int mib[2] = {CTL_HW,
#if defined(HW_NCPUONLINE)
                  HW_NCPUONLINE
#else
                  HW_NCPU
#endif
    };
    int ncpu = 0;
    usize sz = sizeof(ncpu);
    if (::sysctl(mib, 2, &ncpu, &sz, nullptr, 0) == 0 && ncpu > 0) {
        const u32 pu = static_cast<u32>(ncpu);
        topo.physical_cores = (pu <= logical) ? pu : logical;
        topo.performance_cores = topo.physical_cores;
    }
#if defined(KEEL_SYSINFO_X86)
    x86_fill_caches_fallback(topo, false, false, false);
#endif
#endif
}

inline void populate_cpu_features_once(CpuFeatures& f) noexcept {
    f = CpuFeatures{};
#if defined(KEEL_SYSINFO_X86)
    x86_detect_features(f);
#elif defined(__aarch64__) || defined(_M_ARM64)
    f.arm.neon = true;
    f.max_simd_bytes = 16u;
#if defined(__linux__) || defined(__FreeBSD__)
    u64 hwcap = 0ULL;
    u64 hwcap2 = 0ULL;
#if defined(__linux__)
    hwcap = static_cast<u64>(::getauxval(AT_HWCAP));
    hwcap2 = static_cast<u64>(::getauxval(AT_HWCAP2));
#else
    unsigned long h1 = 0UL;
    unsigned long h2 = 0UL;
    keel::discard(::elf_aux_info(AT_HWCAP, &h1, sizeof(h1)));
    keel::discard(::elf_aux_info(AT_HWCAP2, &h2, sizeof(h2)));
    hwcap = static_cast<u64>(h1);
    hwcap2 = static_cast<u64>(h2);
#endif
    f.arm.aes = ((hwcap >> 3) & 1ULL) != 0ULL;      // HWCAP_AES
    f.arm.pmull = ((hwcap >> 4) & 1ULL) != 0ULL;    // HWCAP_PMULL
    f.arm.sha1 = ((hwcap >> 5) & 1ULL) != 0ULL;     // HWCAP_SHA1
    f.arm.sha2 = ((hwcap >> 6) & 1ULL) != 0ULL;     // HWCAP_SHA2
    f.arm.crc32 = ((hwcap >> 7) & 1ULL) != 0ULL;    // HWCAP_CRC32
    f.arm.lse = ((hwcap >> 8) & 1ULL) != 0ULL;      // HWCAP_ATOMICS
    f.arm.fp16 = ((hwcap >> 10) & 1ULL) != 0ULL;    // HWCAP_ASIMDHP
    f.arm.jscvt = ((hwcap >> 13) & 1ULL) != 0ULL;   // HWCAP_JSCVT
    f.arm.fcma = ((hwcap >> 14) & 1ULL) != 0ULL;    // HWCAP_FCMA
    f.arm.rcpc = ((hwcap >> 15) & 1ULL) != 0ULL;    // HWCAP_LRCPC
    f.arm.sha3 = ((hwcap >> 17) & 1ULL) != 0ULL;    // HWCAP_SHA3
    f.arm.dotprod = ((hwcap >> 20) & 1ULL) != 0ULL; // HWCAP_ASIMDDP
    f.arm.sha512 = ((hwcap >> 21) & 1ULL) != 0ULL;  // HWCAP_SHA512
    f.arm.sve = ((hwcap >> 22) & 1ULL) != 0ULL;     // HWCAP_SVE
    f.arm.fhm = ((hwcap >> 23) & 1ULL) != 0ULL;     // HWCAP_ASIMDFHM
    f.arm.sve2 = f.arm.sve && (((hwcap2 >> 1) & 1ULL) != 0ULL);   // HWCAP2_SVE2
    f.arm.i8mm = ((hwcap2 >> 13) & 1ULL) != 0ULL;                 // HWCAP2_I8MM
    f.arm.bf16 = ((hwcap2 >> 14) & 1ULL) != 0ULL;                 // HWCAP2_BF16
    f.arm.rndr = ((hwcap2 >> 16) & 1ULL) != 0ULL;                 // HWCAP2_RNG
    f.arm.sme = ((hwcap2 >> 23) & 1ULL) != 0ULL;                  // HWCAP2_SME
    f.arm.sme2 = f.arm.sme && (((hwcap2 >> 37) & 1ULL) != 0ULL);  // HWCAP2_SME2
#if defined(__linux__)
    if (f.arm.sve) {
        const int vl = ::prctl(51 /* PR_SVE_GET_VL */, 0, 0, 0, 0);
        if (vl > 0) {
            const usize sve_bytes = static_cast<usize>(vl & 0xFFFF);
            if (sve_bytes >= 16u && sve_bytes <= 256u) {
                f.max_simd_bytes = sve_bytes;
            }
        }
    }
#endif
#elif defined(__APPLE__)
    auto has_key = [](const char* a, const char* b = nullptr) noexcept -> bool {
        return (bsd_sysctl_u64(a) != 0ULL) || (b != nullptr && bsd_sysctl_u64(b) != 0ULL);
    };
    f.arm.fp16 = has_key("hw.optional.arm.FEAT_FP16", "hw.optional.neon_fp16") ||
                 has_key("hw.optional.AdvSIMD_HPFPCvt");
    f.arm.fhm = has_key("hw.optional.arm.FEAT_FHM", "hw.optional.armv8_2_fhm");
    f.arm.bf16 = has_key("hw.optional.arm.FEAT_BF16");
    f.arm.dotprod = has_key("hw.optional.arm.FEAT_DotProd");
    f.arm.i8mm = has_key("hw.optional.arm.FEAT_I8MM");
    f.arm.fcma = has_key("hw.optional.arm.FEAT_FCMA", "hw.optional.armv8_3_compnum");
    f.arm.jscvt = has_key("hw.optional.arm.FEAT_JSCVT");
    f.arm.sve = has_key("hw.optional.arm.FEAT_SVE");
    f.arm.sve2 = f.arm.sve && has_key("hw.optional.arm.FEAT_SVE2");
    f.arm.sme = has_key("hw.optional.arm.FEAT_SME");
    f.arm.sme2 = f.arm.sme && has_key("hw.optional.arm.FEAT_SME2");
    f.arm.crc32 = has_key("hw.optional.arm.FEAT_CRC32", "hw.optional.armv8_crc32");
    f.arm.lse = has_key("hw.optional.arm.FEAT_LSE", "hw.optional.armv8_1_atomics");
    f.arm.rcpc = has_key("hw.optional.arm.FEAT_LRCPC");
    f.arm.aes = has_key("hw.optional.arm.FEAT_AES");
    f.arm.pmull = has_key("hw.optional.arm.FEAT_PMULL");
    f.arm.sha1 = has_key("hw.optional.arm.FEAT_SHA1");
    f.arm.sha2 = has_key("hw.optional.arm.FEAT_SHA256", "hw.optional.armv8_2_sha256");
    f.arm.sha512 = has_key("hw.optional.arm.FEAT_SHA512", "hw.optional.armv8_2_sha512");
    f.arm.sha3 = has_key("hw.optional.arm.FEAT_SHA3", "hw.optional.armv8_2_sha3");
    f.arm.rndr = has_key("hw.optional.arm.FEAT_RNG");
#elif defined(_WIN32)
    const bool crypto = IsProcessorFeaturePresent(30u /* PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.aes = crypto;
    f.arm.pmull = crypto;
    f.arm.sha1 = crypto;
    f.arm.sha2 = crypto;
    f.arm.crc32 = IsProcessorFeaturePresent(31u /* PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.lse = IsProcessorFeaturePresent(34u /* PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.dotprod = IsProcessorFeaturePresent(43u /* PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.jscvt = IsProcessorFeaturePresent(44u /* PF_ARM_V83_JSCVT_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.rcpc = IsProcessorFeaturePresent(45u /* PF_ARM_V83_LRCPC_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.sve = IsProcessorFeaturePresent(46u /* PF_ARM_SVE_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.sve2 = f.arm.sve && (IsProcessorFeaturePresent(47u /* PF_ARM_SVE2_INSTRUCTIONS_AVAILABLE */) != 0);
    f.arm.sha3 = IsProcessorFeaturePresent(64u /* PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.sha512 = IsProcessorFeaturePresent(65u /* PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.i8mm = IsProcessorFeaturePresent(66u /* PF_ARM_V82_I8MM_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.fp16 = IsProcessorFeaturePresent(67u /* PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.bf16 = IsProcessorFeaturePresent(68u /* PF_ARM_V86_BF16_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.sme = IsProcessorFeaturePresent(70u /* PF_ARM_SME_INSTRUCTIONS_AVAILABLE */) != 0;
    f.arm.sme2 = f.arm.sme && (IsProcessorFeaturePresent(71u /* PF_ARM_SME2_INSTRUCTIONS_AVAILABLE */) != 0);

    // Supplement stateless EL0 NEON/scalar flags from cached ID_AA64ISAR*_EL1 registry values
    // (zero extra .lib linkage; `IsProcessorFeaturePresent` remains authoritative for OS-context SVE/SME).
    using PfnRegGetValueW = LONG(WINAPI*)(void*, const wchar_t*, const wchar_t*, DWORD, DWORD*, void*, DWORD*);
    HMODULE reg_mod = GetModuleHandleW(L"kernelbase.dll");
    bool loaded_advapi = false;
    PfnRegGetValueW pfn_reg_get = reg_mod
        ? reinterpret_cast<PfnRegGetValueW>(reinterpret_cast<void*>(GetProcAddress(reg_mod, "RegGetValueW")))
        : nullptr;
    if (!pfn_reg_get) {
        reg_mod = LoadLibraryW(L"advapi32.dll");
        if (reg_mod) {
            loaded_advapi = true;
            pfn_reg_get = reinterpret_cast<PfnRegGetValueW>(
                reinterpret_cast<void*>(GetProcAddress(reg_mod, "RegGetValueW")));
        }
    }
    auto read_cp_reg = [&](const wchar_t* value_name, u64& out_val) noexcept -> bool {
        if (!pfn_reg_get) return false;
        u64 val = 0ULL;
        DWORD cb = sizeof(val);
        void* const hklm = reinterpret_cast<void*>(static_cast<usize>(0x80000002ULL)); // HKEY_LOCAL_MACHINE
        constexpr DWORD kRrfRtRegQword = 0x00000040u;
        if (pfn_reg_get(hklm, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", value_name,
                        kRrfRtRegQword, nullptr, &val, &cb) == 0 &&
            cb == sizeof(val)) {
            out_val = val;
            return true;
        }
        return false;
    };
    u64 isar0 = 0ULL;
    if (read_cp_reg(L"CP 4030", isar0)) { // ID_AA64ISAR0_EL1
        const u64 aes_f = (isar0 >> 4) & 0xFULL;
        const u64 sha2_f = (isar0 >> 12) & 0xFULL;
        f.arm.aes = aes_f >= 1ULL;
        f.arm.pmull = aes_f >= 2ULL;
        f.arm.sha1 = f.arm.sha1 || (((isar0 >> 8) & 0xFULL) >= 1ULL);
        f.arm.sha2 = f.arm.sha2 || (sha2_f >= 1ULL);
        f.arm.sha512 = f.arm.sha512 || (sha2_f >= 2ULL);
        f.arm.crc32 = f.arm.crc32 || (((isar0 >> 16) & 0xFULL) >= 1ULL);
        f.arm.lse = f.arm.lse || (((isar0 >> 20) & 0xFULL) >= 2ULL);
        f.arm.sha3 = f.arm.sha3 || (((isar0 >> 32) & 0xFULL) >= 1ULL);
        f.arm.dotprod = f.arm.dotprod || (((isar0 >> 44) & 0xFULL) >= 1ULL);
        f.arm.fhm = ((isar0 >> 48) & 0xFULL) >= 1ULL;
        f.arm.rndr = ((isar0 >> 60) & 0xFULL) >= 1ULL;
    }
    u64 isar1 = 0ULL;
    if (read_cp_reg(L"CP 4031", isar1)) { // ID_AA64ISAR1_EL1
        f.arm.jscvt = f.arm.jscvt || (((isar1 >> 12) & 0xFULL) >= 1ULL);
        f.arm.fcma = ((isar1 >> 16) & 0xFULL) >= 1ULL;
        f.arm.rcpc = f.arm.rcpc || (((isar1 >> 20) & 0xFULL) >= 1ULL);
        f.arm.bf16 = f.arm.bf16 || (((isar1 >> 44) & 0xFULL) >= 1ULL);
        f.arm.i8mm = f.arm.i8mm || (((isar1 >> 52) & 0xFULL) >= 1ULL);
    }
    if (loaded_advapi && reg_mod) {
        FreeLibrary(reg_mod);
    }
#endif
#elif defined(__arm__) || defined(_M_ARM)
#if defined(_WIN32)
    f.arm.neon = IsProcessorFeaturePresent(19u /* PF_ARM_NEON_INSTRUCTIONS_AVAILABLE */) != 0;
#elif defined(__linux__)
    f.arm.neon = (::getauxval(AT_HWCAP) & (1UL << 12)) != 0UL; // HWCAP_NEON
#elif defined(__FreeBSD__)
    unsigned long h1 = 0UL;
    keel::discard(::elf_aux_info(AT_HWCAP, &h1, sizeof(h1)));
    f.arm.neon = (h1 & (1UL << 12)) != 0UL; // HWCAP_NEON
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    f.arm.neon = true;
#endif
#elif defined(__riscv)
#if defined(__linux__)
    struct KeelRiscvHwprobe {
        i64 key;
        u64 value;
    };
    KeelRiscvHwprobe pair{4 /* RISCV_HWPROBE_KEY_IMA_EXT_0 */, 0ULL};
#if defined(__NR_riscv_hwprobe)
    constexpr long kHwprobeSyscall = __NR_riscv_hwprobe;
#else
    constexpr long kHwprobeSyscall = 258L;
#endif
    const bool hwprobe_ok = (::syscall(kHwprobeSyscall, &pair, usize{1}, usize{0}, nullptr, 0u) == 0);
    if (hwprobe_ok) {
        const u64 ext = pair.value;
        f.riscv.v = ((ext >> 2) & 1ULL) != 0ULL;     // RISCV_HWPROBE_IMA_V (RVV 1.0)
        f.riscv.zba = ((ext >> 3) & 1ULL) != 0ULL;   // RISCV_HWPROBE_EXT_ZBA
        f.riscv.zbb = ((ext >> 4) & 1ULL) != 0ULL;   // RISCV_HWPROBE_EXT_ZBB
        f.riscv.zbs = ((ext >> 5) & 1ULL) != 0ULL;   // RISCV_HWPROBE_EXT_ZBS
        f.riscv.zbc = ((ext >> 7) & 1ULL) != 0ULL;   // RISCV_HWPROBE_EXT_ZBC
        f.riscv.zvbb = ((ext >> 17) & 1ULL) != 0ULL; // RISCV_HWPROBE_EXT_ZVBB
        f.riscv.zfh = ((ext >> 27) & 1ULL) != 0ULL;  // RISCV_HWPROBE_EXT_ZFH
    }
    const unsigned long hwcap = ::getauxval(AT_HWCAP);
    const bool kernel_v_enabled = ((hwcap >> 21) & 1UL) != 0UL; // COMPAT_HWCAP_ISA_V
    if (!kernel_v_enabled) {
        f.riscv.v = false;
    } else if (!hwprobe_ok || f.riscv.v) {
#if defined(__GNUC__) || defined(__clang__)
        usize vec_bytes = 0u;
#if __riscv_xlen == 64
        i64 vtype_val = -1;
#else
        i32 vtype_val = -1;
#endif
        __asm__ __volatile__(
            ".option push\n\t"
            ".option arch, +v\n\t"
            "vsetvli %0, zero, e8, m1, ta, ma\n\t"
            "csrr %1, vtype\n\t"
            ".option pop"
            : "=r"(vec_bytes), "=r"(vtype_val));
        if (vtype_val >= 0 && vec_bytes >= 16u && vec_bytes <= 4096u) {
            f.riscv.v = true;
            f.max_simd_bytes = vec_bytes;
        } else {
            f.riscv.v = false;
        }
#endif
    }
    f.riscv.zvbb = f.riscv.zvbb && f.riscv.v;
#else
#if defined(__riscv_v) && (__riscv_v >= 1000000)
    f.riscv.v = true;
#endif
#if defined(__riscv_zba)
    f.riscv.zba = true;
#endif
#if defined(__riscv_zbb)
    f.riscv.zbb = true;
#endif
#if defined(__riscv_zbc)
    f.riscv.zbc = true;
#endif
#if defined(__riscv_zbs)
    f.riscv.zbs = true;
#endif
#if defined(__riscv_zfh)
    f.riscv.zfh = true;
#endif
#if defined(__riscv_zvbb)
    f.riscv.zvbb = true;
#endif
    f.riscv.zvbb = f.riscv.zvbb && f.riscv.v;
#endif
#elif defined(__wasm__) || defined(__EMSCRIPTEN__)
#if defined(__wasm_simd128__)
    f.wasm.simd128 = true;
#endif
#if defined(__wasm_relaxed_simd__)
    f.wasm.simd128 = true;
    f.wasm.relaxed_simd = true;
#endif
    f.max_simd_bytes = 16u;
#endif
}

inline usize populate_cpu_brand_once(char out[128]) noexcept {
#if defined(KEEL_SYSINFO_X86)
    {
        char x86_buf[64]{};
        const usize n = x86_read_brand(x86_buf);
        if (n > 0u) {
            mem_copy(out, x86_buf, n);
            out[n] = '\0';
            return n;
        }
    }
#endif

#if defined(__APPLE__)
    {
        char buf[128]{};
        usize sz = sizeof(buf) - 1u;
        if (::sysctlbyname("machdep.cpu.brand_string", buf, &sz, nullptr, 0) == 0 && sz > 0u) {
            const StringRef t = trim_ws(StringRef(buf, sz));
            if (!t.empty()) {
                const usize n = (t.size() < 127u) ? t.size() : 127u;
                mem_copy(out, t.data(), n);
                out[n] = '\0';
                return n;
            }
        }
    }
#elif defined(__linux__)
    {
        ArenaTemp scratch = get_scratch();
        if (auto txt_res = fs_read_text("/proc/cpuinfo", scratch.allocator()); txt_res.is_ok()) {
            const StringRef txt = txt_res->as_ref();
            usize pos = 0;
            while (pos < txt.size()) {
                usize nl = txt.find('\n', pos);
                if (nl == kInvalidIndex) nl = txt.size();
                const StringRef line = txt.substr(pos, nl - pos);
                pos = (nl < txt.size()) ? (nl + 1u) : txt.size();
                const usize colon = line.find(':');
                if (colon == kInvalidIndex) continue;
                const StringRef k = trim_ws(line.substr(0, colon));
                if (k == "model name" || k == "Model" || k == "Hardware" || k == "Processor" || k == "uarch") {
                    const StringRef v = trim_ws(line.substr(colon + 1u));
                    if (!v.empty()) {
                        const usize n = (v.size() < 127u) ? v.size() : 127u;
                        mem_copy(out, v.data(), n);
                        out[n] = '\0';
                        return n;
                    }
                }
            }
        }
    }
#elif defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__)
    {
        char buf[128]{};
        usize sz = sizeof(buf) - 1u;
        if (::sysctlbyname("hw.model", buf, &sz, nullptr, 0) == 0 && sz > 0u) {
            const StringRef t = trim_ws(StringRef(buf, sz));
            if (!t.empty()) {
                const usize n = (t.size() < 127u) ? t.size() : 127u;
                mem_copy(out, t.data(), n);
                out[n] = '\0';
                return n;
            }
        }
    }
#endif

    const StringRef fallback = sys_cpu_arch();
    const usize n = (fallback.size() < 127u) ? fallback.size() : 127u;
    mem_copy(out, fallback.data(), n);
    out[n] = '\0';
    return n;
}

constexpr bool is_ascii_alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

constexpr bool is_ascii_alnum(char c) noexcept {
    return is_ascii_alpha(c) || (c >= '0' && c <= '9');
}

constexpr char to_ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? as<char>(c + ('a' - 'A')) : c;
}

constexpr char to_ascii_upper(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? as<char>(c - ('a' - 'A')) : c;
}

Optional<FixedString<32>> normalize_single_locale_token(StringRef seg) noexcept {
    while (!seg.empty() && (seg[0] == ' ' || seg[0] == '\t' || seg[0] == '\r' || seg[0] == '\n')) {
        seg = seg.substr(1u);
    }
    const usize dot = seg.find('.');
    if (dot != kInvalidIndex) {
        seg = seg.substr(0u, dot);
    }
    const usize at = seg.find('@');
    if (at != kInvalidIndex) {
        seg = seg.substr(0u, at);
    }
    while (!seg.empty() &&
           (seg.back() == ' ' || seg.back() == '\t' || seg.back() == '\r' || seg.back() == '\n')) {
        seg = seg.substr(0u, seg.size() - 1u);
    }

    if (seg.size() < 2u ||
        seg.equals_ignore_ascii_case("C") ||
        seg.equals_ignore_ascii_case("POSIX") ||
        seg.equals_ignore_ascii_case("INVARIANT")) {
        return kNullOpt;
    }

    char out[32]{};
    usize out_len = 0u;
    usize subtag_idx = 0u;
    bool after_singleton = false;

    usize pos = 0u;
    while (pos <= seg.size()) {
        usize sep = pos;
        while (sep < seg.size() && seg[sep] != '-' && seg[sep] != '_') {
            ++sep;
        }
        const StringRef sub = seg.substr(pos, sep - pos);
        if (sub.empty() || sub.size() > 8u) {
            return kNullOpt;
        }

        if (subtag_idx == 0u) {
            if (sub.size() < 2u) {
                return kNullOpt;
            }
            for (usize i = 0u; i < sub.size(); ++i) {
                if (!is_ascii_alpha(sub[i])) {
                    return kNullOpt;
                }
            }
        } else {
            for (usize i = 0u; i < sub.size(); ++i) {
                if (!is_ascii_alnum(sub[i])) {
                    return kNullOpt;
                }
            }
        }

        const usize need = (out_len == 0u ? 0u : 1u) + sub.size();
        if (out_len + need >= sizeof(out)) {
            if (out_len == 0u) {
                return kNullOpt;
            }
            break;
        }

        if (out_len > 0u) {
            out[out_len++] = '-';
        }

        bool all_alpha = true;
        for (usize i = 0u; i < sub.size(); ++i) {
            if (!is_ascii_alpha(sub[i])) {
                all_alpha = false;
                break;
            }
        }

        if (subtag_idx == 0u) {
            for (usize i = 0u; i < sub.size(); ++i) {
                out[out_len++] = to_ascii_lower(sub[i]);
            }
        } else if (sub.size() == 1u) {
            after_singleton = true;
            out[out_len++] = to_ascii_lower(sub[0]);
        } else if (!after_singleton && sub.size() == 4u && all_alpha) {
            // ISO 15924 script subtag -> Titlecase (e.g. "Latn", "Hans")
            out[out_len++] = to_ascii_upper(sub[0]);
            for (usize i = 1u; i < 4u; ++i) {
                out[out_len++] = to_ascii_lower(sub[i]);
            }
        } else if (!after_singleton && sub.size() == 2u && all_alpha) {
            // ISO 3166-1 region subtag -> UPPERCASE (e.g. "US", "RU", "DE")
            out[out_len++] = to_ascii_upper(sub[0]);
            out[out_len++] = to_ascii_upper(sub[1]);
        } else {
            for (usize i = 0u; i < sub.size(); ++i) {
                out[out_len++] = to_ascii_lower(sub[i]);
            }
        }

        ++subtag_idx;
        if (sep >= seg.size()) {
            break;
        }
        pos = sep + 1u;
    }

    if (out_len < 2u) {
        return kNullOpt;
    }
    out[out_len] = '\0';
    return FixedString<32>(StringRef(out, out_len));
}

} // namespace detail::sysinfo_impl

Optional<FixedString<32>> normalize_locale_bcp47(StringRef raw) noexcept {
    usize pos = 0u;
    while (pos <= raw.size()) {
        usize colon = raw.find(':', pos);
        if (colon == kInvalidIndex) {
            colon = raw.size();
        }
        const StringRef candidate = raw.substr(pos, colon - pos);
        if (const auto norm = detail::sysinfo_impl::normalize_single_locale_token(candidate); norm.has_value()) {
            return norm;
        }
        if (colon >= raw.size()) {
            break;
        }
        pos = colon + 1u;
    }
    return kNullOpt;
}

u32 sys_cpu_count() noexcept { return hardware_concurrency(); }

const CpuTopology& sys_cpu_topology() noexcept {
    static OnceFlag s_once;
    static CpuTopology s_topo{};
    call_once(s_once, []() noexcept { detail::sysinfo_impl::populate_cpu_topology_once(s_topo); });
    return s_topo;
}

u32 sys_physical_cpu_count() noexcept {
    const CpuTopology& t = sys_cpu_topology();
    const u32 n = (t.physical_cores <= t.available_cores) ? t.physical_cores : t.available_cores;
    return (n > 0u) ? n : 1u;
}

u32 sys_available_cpu_count() noexcept {
    const u32 n = sys_cpu_topology().available_cores;
    return (n > 0u) ? n : 1u;
}

const CpuFeatures& sys_cpu_features() noexcept {
    static OnceFlag s_once;
    static CpuFeatures s_feat{};
    call_once(s_once, []() noexcept { detail::sysinfo_impl::populate_cpu_features_once(s_feat); });
    return s_feat;
}

String sys_cpu_brand(Allocator* alloc) {
    static OnceFlag s_once;
    static char s_brand[128]{};
    static usize s_len = 0u;
    call_once(s_once, []() noexcept { s_len = detail::sysinfo_impl::populate_cpu_brand_once(s_brand); });
    return String::from(StringRef(s_brand, s_len), alloc);
}

#if defined(__EMSCRIPTEN__)

namespace detail::sysinfo_impl {

EM_JS(f64, keel_js_heap_bytes, (), {
    if (typeof HEAPU8 !== "undefined" && HEAPU8.buffer) return HEAPU8.buffer.byteLength;
    return 0;
});

EM_JS(usize, keel_js_get_locale, (char* out, usize cap), {
    if (typeof navigator === "undefined") return 0;
    var lang = navigator.language || (navigator.languages && navigator.languages[0]) || "";
    if (!lang || typeof lang !== "string") return 0;
    var bytes = new TextEncoder().encode(lang);
    var n = Math.min(bytes.length, cap);
    if (n <= 0) return 0;
    HEAPU8.set(bytes.subarray(0, n), out);
    return n;
});

} // namespace detail::sysinfo_impl

usize sys_page_size() noexcept { return 65536u; }

u64 sys_total_ram_bytes() noexcept { return static_cast<u64>(detail::sysinfo_impl::keel_js_heap_bytes()); }

u64 sys_available_ram_bytes() noexcept { return 0ULL; }

String sys_os_version(Allocator* alloc) { return String::from("Web", alloc); }

String sys_locale(Allocator* alloc) {
    char buf[64]{};
    const usize n = detail::sysinfo_impl::keel_js_get_locale(buf, sizeof(buf));
    return String::from(StringRef(buf, n), alloc);
}

Optional<FixedString<32>> sys_locale_bcp47() noexcept {
    char buf[64]{};
    const usize n = detail::sysinfo_impl::keel_js_get_locale(buf, sizeof(buf));
    if (n == 0u) {
        return kNullOpt;
    }
    return normalize_locale_bcp47(StringRef(buf, n));
}

Optional<FixedString<32>> sys_ui_locale_bcp47() noexcept {
    return sys_locale_bcp47();
}

#elif defined(_WIN32)

usize sys_page_size() noexcept {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    return (si.dwPageSize > 0) ? as<usize>(si.dwPageSize) : 4096u;
}

u64 sys_total_ram_bytes() noexcept {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        return static_cast<u64>(ms.ullTotalPhys);
    }
    return 0ULL;
}

u64 sys_available_ram_bytes() noexcept {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        return static_cast<u64>(ms.ullAvailPhys);
    }
    return 0ULL;
}

String sys_os_version(Allocator* alloc) {
    struct RtlOsVersionInfoW {
        ULONG dwOSVersionInfoSize;
        ULONG dwMajorVersion;
        ULONG dwMinorVersion;
        ULONG dwBuildNumber;
        ULONG dwPlatformId;
        wchar_t szCSDVersion[128];
    };
    using PfnRtlGetVersion = LONG(WINAPI*)(RtlOsVersionInfoW*);

    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        auto rtl_get = reinterpret_cast<PfnRtlGetVersion>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
        if (rtl_get) {
            RtlOsVersionInfoW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (rtl_get(&info) == 0) {
                String out(alloc);
                char buf[32]{};
                out.append(format_u64_to(info.dwMajorVersion, buf));
                out.push_back('.');
                out.append(format_u64_to(info.dwMinorVersion, buf));
                out.push_back('.');
                out.append(format_u64_to(info.dwBuildNumber, buf));
                return out;
            }
        }
    }
    return String::from("Windows", alloc);
}

String sys_locale(Allocator* alloc) {
    wchar_t wloc[LOCALE_NAME_MAX_LENGTH]{};
    const int n = GetUserDefaultLocaleName(wloc, LOCALE_NAME_MAX_LENGTH);
    if (n <= 1) {
        return String(alloc);
    }
    const int utf8_len = WideCharToMultiByte(CP_UTF8, 0, wloc, n - 1, nullptr, 0, nullptr, nullptr);
    if (utf8_len <= 0) {
        return String(alloc);
    }
    String out(alloc);
    out.resize(as<usize>(utf8_len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wloc, n - 1, out.data(), utf8_len, nullptr, nullptr);
    return out;
}

Optional<FixedString<32>> sys_locale_bcp47() noexcept {
    wchar_t wloc[LOCALE_NAME_MAX_LENGTH]{};
    const int n = GetUserDefaultLocaleName(wloc, LOCALE_NAME_MAX_LENGTH);
    if (n <= 1) {
        return kNullOpt;
    }
    char utf8[64]{};
    const int utf8_len = WideCharToMultiByte(CP_UTF8, 0, wloc, n - 1, utf8, 63, nullptr, nullptr);
    if (utf8_len <= 0) {
        return kNullOpt;
    }
    return normalize_locale_bcp47(StringRef(utf8, as<usize>(utf8_len)));
}

Optional<FixedString<32>> sys_ui_locale_bcp47() noexcept {
    ULONG num_langs = 0;
    wchar_t wbuf[128]{};
    ULONG cch_buf = 128;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_langs, wbuf, &cch_buf) && num_langs > 0 && wbuf[0] != L'\0') {
        int wlen = 0;
        while (wlen < 127 && wbuf[wlen] != L'\0') {
            ++wlen;
        }
        char utf8[64]{};
        const int utf8_len = WideCharToMultiByte(CP_UTF8, 0, wbuf, wlen, utf8, 63, nullptr, nullptr);
        if (utf8_len > 0) {
            if (const auto norm = normalize_locale_bcp47(StringRef(utf8, as<usize>(utf8_len))); norm.has_value()) {
                return norm;
            }
        }
    }
    return sys_locale_bcp47();
}

#else // POSIX (Linux, macOS, BSD)

namespace detail::sysinfo_impl {

#if defined(__linux__)
inline u64 parse_meminfo_kb(StringRef content, StringRef key) noexcept {
    usize pos = 0;
    while (pos < content.size()) {
        usize end = content.find('\n', pos);
        if (end == kInvalidIndex) end = content.size();
        const StringRef line = content.substr(pos, end - pos);
        pos = (end < content.size()) ? (end + 1u) : content.size();
        if (line.size() > key.size() && line.substr(0, key.size()) == key) {
            usize p = key.size();
            while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == ':')) {
                ++p;
            }
            usize d_end = p;
            while (d_end < line.size() && line[d_end] >= '0' && line[d_end] <= '9') {
                ++d_end;
            }
            if (d_end > p) {
                if (auto val = parse_u64(line.substr(p, d_end - p)); val.is_ok()) {
                    return *val * 1024ULL;
                }
            }
        }
    }
    return 0ULL;
}
#endif

#if defined(__APPLE__)
Optional<FixedString<32>> query_macos_cf_locale(bool preferred_ui) noexcept {
    void* cf = ::dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_LAZY | RTLD_LOCAL);
    if (!cf) {
        return kNullOpt;
    }

    using CFTypeRef = const void*;
    using CFStringRef = const void*;
    using CFArrayRef = const void*;
    using CFLocaleRef = const void*;
    using CFIndex = isize;
    using CFStringEncoding = u32;
    constexpr CFStringEncoding kCFStringEncodingUTF8 = 0x08000100u;

    using PfnCopyCurrent = CFLocaleRef (*)();
    using PfnGetIdentifier = CFStringRef (*)(CFLocaleRef);
    using PfnCopyPrefLangs = CFArrayRef (*)();
    using PfnArrayGetCount = CFIndex (*)(CFArrayRef);
    using PfnArrayGetValue = const void* (*)(CFArrayRef, CFIndex);
    using PfnStringGetCString = unsigned char (*)(CFStringRef, char*, CFIndex, CFStringEncoding);
    using PfnRelease = void (*)(CFTypeRef);

    auto fn_get_cstr = reinterpret_cast<PfnStringGetCString>(::dlsym(cf, "CFStringGetCString"));
    auto fn_release = reinterpret_cast<PfnRelease>(::dlsym(cf, "CFRelease"));

    Optional<FixedString<32>> result = kNullOpt;
    char buf[64]{};

    if (preferred_ui) {
        auto fn_pref = reinterpret_cast<PfnCopyPrefLangs>(::dlsym(cf, "CFLocaleCopyPreferredLanguages"));
        auto fn_count = reinterpret_cast<PfnArrayGetCount>(::dlsym(cf, "CFArrayGetCount"));
        auto fn_val = reinterpret_cast<PfnArrayGetValue>(::dlsym(cf, "CFArrayGetValueAtIndex"));
        if (fn_pref && fn_count && fn_val && fn_get_cstr && fn_release) {
            if (CFArrayRef arr = fn_pref()) {
                if (fn_count(arr) > 0) {
                    if (CFStringRef s = static_cast<CFStringRef>(fn_val(arr, 0))) {
                        if (fn_get_cstr(s, buf, static_cast<CFIndex>(sizeof(buf)), kCFStringEncodingUTF8)) {
                            result = normalize_locale_bcp47(StringRef(buf));
                        }
                    }
                }
                fn_release(arr);
            }
        }
    } else {
        auto fn_cur = reinterpret_cast<PfnCopyCurrent>(::dlsym(cf, "CFLocaleCopyCurrent"));
        auto fn_id = reinterpret_cast<PfnGetIdentifier>(::dlsym(cf, "CFLocaleGetIdentifier"));
        if (fn_cur && fn_id && fn_get_cstr && fn_release) {
            if (CFLocaleRef loc = fn_cur()) {
                if (CFStringRef s = fn_id(loc)) {
                    if (fn_get_cstr(s, buf, static_cast<CFIndex>(sizeof(buf)), kCFStringEncodingUTF8)) {
                        result = normalize_locale_bcp47(StringRef(buf));
                    }
                }
                fn_release(loc);
            }
        }
    }

    ::dlclose(cf);
    return result;
}
#endif

} // namespace detail::sysinfo_impl

usize sys_page_size() noexcept {
    const long ps = ::sysconf(_SC_PAGESIZE);
    return (ps > 0) ? static_cast<usize>(ps) : 4096u;
}

u64 sys_total_ram_bytes() noexcept {
#if defined(__APPLE__)
    u64 mem = 0;
    usize len = sizeof(mem);
    if (::sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0) {
        return mem;
    }
    return 0ULL;
#elif defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    const long pages = ::sysconf(_SC_PHYS_PAGES);
    const long ps = ::sysconf(_SC_PAGESIZE);
    if (pages > 0 && ps > 0) {
        return static_cast<u64>(pages) * static_cast<u64>(ps);
    }
    return 0ULL;
#else
    return 0ULL;
#endif
}

u64 sys_available_ram_bytes() noexcept {
#if defined(__linux__)
    ArenaTemp scratch = get_scratch();
    if (auto txt = fs_read_text("/proc/meminfo", scratch.allocator()); txt.is_ok()) {
        const u64 avail = detail::sysinfo_impl::parse_meminfo_kb(*txt, "MemAvailable");
        if (avail > 0ULL) return avail;
        const u64 free_b = detail::sysinfo_impl::parse_meminfo_kb(*txt, "MemFree");
        if (free_b > 0ULL) return free_b;
    }
#elif defined(__APPLE__)
    vm_statistics64_data_t vm_stat{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm_stat), &count) ==
        KERN_SUCCESS) {
        const u64 ps = static_cast<u64>(sys_page_size());
        return (static_cast<u64>(vm_stat.free_count) + static_cast<u64>(vm_stat.inactive_count)) * ps;
    }
#endif
#if defined(_SC_AVPHYS_PAGES) && defined(_SC_PAGESIZE)
    const long pages = ::sysconf(_SC_AVPHYS_PAGES);
    const long ps = ::sysconf(_SC_PAGESIZE);
    if (pages > 0 && ps > 0) {
        return static_cast<u64>(pages) * static_cast<u64>(ps);
    }
#endif
    return 0ULL;
}

String sys_os_version(Allocator* alloc) {
#if defined(__APPLE__)
    char buf[64]{};
    usize len = sizeof(buf) - 1u;
    if (::sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) == 0 && len > 0) {
        if (buf[len - 1u] == '\0') --len;
        return String::from(StringRef(buf, len), alloc);
    }
#endif
    struct utsname u{};
    if (::uname(&u) == 0) {
        return String::from(StringRef(u.release), alloc);
    }
    return String(alloc);
}

String sys_locale(Allocator* alloc) {
    // POSIX locale precedence: first non-empty variable among LC_ALL, LC_MESSAGES, LANG wins (including "C"/"POSIX").
    static constexpr const char* kEnvKeys[3] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (usize i = 0; i < 3; ++i) {
        if (auto val = env_get(kEnvKeys[i], alloc); val.has_value() && !val->empty()) {
            StringRef raw = val->as_ref();
            // Strip encoding / modifier suffix (e.g. "en_US.UTF-8@euro" -> "en_US")
            const usize dot = raw.find('.');
            if (dot != kInvalidIndex) raw = raw.substr(0, dot);
            const usize at = raw.find('@');
            if (at != kInvalidIndex) raw = raw.substr(0, at);
            if (!raw.empty()) {
                return String::from(raw, alloc);
            }
        }
    }
#if defined(__APPLE__)
    if (const auto cf = detail::sysinfo_impl::query_macos_cf_locale(/*preferred_ui=*/false); cf.has_value()) {
        return String::from(cf->as_ref(), alloc);
    }
#endif
    return String::from("C", alloc);
}

Optional<FixedString<32>> sys_locale_bcp47() noexcept {
    static constexpr const char* kEnvKeys[3] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (usize i = 0u; i < 3u; ++i) {
        if (const char* val = ::getenv(kEnvKeys[i]); val != nullptr && val[0] != '\0') {
            return normalize_locale_bcp47(StringRef(val));
        }
    }
#if defined(__APPLE__)
    return detail::sysinfo_impl::query_macos_cf_locale(/*preferred_ui=*/false);
#else
    return kNullOpt;
#endif
}

Optional<FixedString<32>> sys_ui_locale_bcp47() noexcept {
    // Honor POSIX/gettext rule: an explicit LC_ALL=C/POSIX disables LANGUAGE overrides.
    if (const char* lc_all = ::getenv("LC_ALL"); lc_all != nullptr && lc_all[0] != '\0') {
        const auto norm_all = normalize_locale_bcp47(StringRef(lc_all));
        if (!norm_all.has_value()) {
            return kNullOpt;
        }
        if (const char* lang_list = ::getenv("LANGUAGE"); lang_list != nullptr && lang_list[0] != '\0') {
            if (const auto norm_list = normalize_locale_bcp47(StringRef(lang_list)); norm_list.has_value()) {
                return norm_list;
            }
        }
        return norm_all;
    }

    if (const char* lang_list = ::getenv("LANGUAGE"); lang_list != nullptr && lang_list[0] != '\0') {
        if (const auto norm_list = normalize_locale_bcp47(StringRef(lang_list)); norm_list.has_value()) {
            return norm_list;
        }
    }

    static constexpr const char* kFallbackKeys[2] = {"LC_MESSAGES", "LANG"};
    for (usize i = 0u; i < 2u; ++i) {
        if (const char* val = ::getenv(kFallbackKeys[i]); val != nullptr && val[0] != '\0') {
            return normalize_locale_bcp47(StringRef(val));
        }
    }

#if defined(__APPLE__)
    if (const auto ui = detail::sysinfo_impl::query_macos_cf_locale(/*preferred_ui=*/true); ui.has_value()) {
        return ui;
    }
#endif
    return sys_locale_bcp47();
}

#endif

} // namespace keel

#undef KEEL_SYSINFO_X86
