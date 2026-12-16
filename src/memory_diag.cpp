#include "keel/memory_diag.h"
#include "keel/arena.h"
#include "keel/atomic.h"
#include "keel/bits.h"
#include "keel/format.h"
#include "keel/hash.h"
#include "keel/io.h"
#include "keel/number.h"
#include "keel/sync.h"
#include "keel/sysinfo.h"
#include "keel/thread.h"

#include <cstdlib>

#if defined(_WIN32)
#include "win32_compat.h"
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#elif !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#include <unwind.h>
#endif

#ifndef KEEL_MEM_DIAG_DEFAULT_MODE
#define KEEL_MEM_DIAG_DEFAULT_MODE 0
#endif

namespace keel {

namespace detail::memdiag {

inline constexpr u8 kInitPoisonByte = 0xCDu;
inline constexpr u8 kFreePoisonByte = 0xDDu;
inline constexpr usize kTailCanaryBytes = 32u;
inline constexpr u64 kLivePrefixMagic = 0x4B45454C4C495645ULL; // "KEELLIVE"
inline constexpr u64 kFreePrefixMagic = 0x4B45454C46524545ULL; // "KEELFREE"

thread_local bool t_in_diag = false;
thread_local u32 t_no_alloc_depth = 0u;
thread_local u32 t_no_alloc_violations = 0u;
thread_local u32 t_ignore_leaks_depth = 0u;
thread_local u32 t_shard_index_plus1 = 0u;
thread_local i32 t_sample_countdown = 1;
thread_local MemoryTagId t_active_tag_id = kUntaggedMemoryTag;
thread_local SourceLoc t_active_tag_loc{};
thread_local const char* t_cached_tag_ptr = nullptr;
thread_local usize t_cached_tag_len = 0u;
thread_local MemoryTagId t_cached_tag_id = kUntaggedMemoryTag;

struct ReentrancyGuard {
    bool prev;
    ReentrancyGuard() noexcept : prev(t_in_diag) { t_in_diag = true; }
    ~ReentrancyGuard() noexcept { t_in_diag = prev; }
};

inline void debug_trap() noexcept {
#if defined(_MSC_VER)
    __debugbreak();
#elif defined(__clang__) || defined(__GNUC__)
    __builtin_trap();
#else
    std::abort();
#endif
}

[[nodiscard]] inline bool checked_add(usize a, usize b, usize& out) noexcept {
    if (b > Limits<usize>::kMax - a) [[unlikely]] {
        return false;
    }
    out = a + b;
    return true;
}

[[nodiscard]] inline bool checked_align_up_pow2(usize val, usize align, usize& out) noexcept {
    const usize mask = align - 1u;
    if (val > Limits<usize>::kMax - mask) [[unlikely]] {
        return false;
    }
    out = (val + mask) & ~mask;
    return true;
}

[[nodiscard]] inline u64 canary_word64(const void* user_ptr, usize word_index) noexcept {
    u64 x = static_cast<u64>(reinterpret_cast<usize>(user_ptr));
    x ^= (static_cast<u64>(word_index) + 1ULL) * 0x9E3779B97F4A7C15ULL;
    x ^= (x >> 30u);
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= (x >> 27u);
    return x ^ 0xA5A5A5A5A5A5A5A5ULL;
}

[[nodiscard]] inline u8 canary_byte(const void* user_ptr, usize index) noexcept {
    const u64 w = canary_word64(user_ptr, index >> 3u);
    u8 bytes[8];
    mem_copy(bytes, &w, sizeof(bytes));
    return bytes[index & 7u];
}

[[nodiscard]] inline u64 prefix_magic(u64 tag, const void* user_ptr, u64 alloc_id) noexcept {
    u64 h = static_cast<u64>(reinterpret_cast<usize>(user_ptr)) * 0x9E3779B97F4A7C15ULL;
    h ^= alloc_id * 0xBF58476D1CE4E5B9ULL;
    return tag ^ h;
}

inline void emit_str(const FunctionRef<void(StringRef)>& emit, StringRef s) noexcept {
    if (emit && !s.empty()) {
        emit(s);
    }
}

inline void emit_u64(const FunctionRef<void(StringRef)>& emit, u64 v) noexcept {
    if (!emit) return;
    char buf[32]{};
    const usize n = format_u64(v, buf, sizeof(buf));
    emit(StringRef(buf, n));
}

inline void emit_i64(const FunctionRef<void(StringRef)>& emit, i64 v) noexcept {
    if (!emit) return;
    char buf[32]{};
    const usize n = format_i64(v, buf, sizeof(buf));
    emit(StringRef(buf, n));
}

inline void emit_hex_ptr(const FunctionRef<void(StringRef)>& emit, usize val, bool pad_full = false) noexcept {
    if (!emit) return;
    static constexpr char kHex[] = "0123456789abcdef";
    char buf[20]{};
    buf[0] = '0';
    buf[1] = 'x';
    const usize nibbles = sizeof(usize) * 2u;
    if (pad_full || val == 0u) {
        if (val == 0u && !pad_full) {
            emit("0x0");
            return;
        }
        for (usize i = 0; i < nibbles; ++i) {
            const usize shift = (nibbles - 1u - i) * 4u;
            buf[2u + i] = kHex[(val >> shift) & 0xFu];
        }
        emit(StringRef(buf, 2u + nibbles));
        return;
    }
    usize started = 0u;
    usize pos = 2u;
    for (usize i = 0; i < nibbles; ++i) {
        const usize shift = (nibbles - 1u - i) * 4u;
        const usize d = (val >> shift) & 0xFu;
        if (d != 0u || started != 0u) {
            started = 1u;
            buf[pos++] = kHex[d];
        }
    }
    emit(StringRef(buf, pos));
}

[[nodiscard]] inline StringRef basename_of_path(StringRef path) noexcept {
    usize last = 0u;
    for (usize i = 0u; i < path.size(); ++i) {
        if (path[i] == '/' || path[i] == '\\') {
            last = i + 1u;
        }
    }
    return path.substr(last);
}

// ============================================================================
// 1. Callstack Capture & Lazy Symbolication
// ============================================================================

#if defined(_WIN32)

struct Win32SymbolInfo {
    ULONG SizeOfStruct;
    ULONG TypeIndex;
    ULONG64 Reserved[2];
    ULONG Index;
    ULONG Size;
    ULONG64 ModBase;
    ULONG Flags;
    ULONG64 Value;
    ULONG64 Address;
    ULONG Register;
    ULONG Scope;
    ULONG Tag;
    ULONG NameLen;
    ULONG MaxNameLen;
    CHAR Name[1];
};

struct Win32ImagehlpLine64 {
    DWORD SizeOfStruct;
    PVOID Key;
    DWORD LineNumber;
    PCHAR FileName;
    DWORD64 Address;
};

struct Win32DbgHelp {
    using PfnSymSetOptions = DWORD(WINAPI*)(DWORD);
    using PfnSymInitialize = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
    using PfnSymFromAddr = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, Win32SymbolInfo*);
    using PfnSymGetLineFromAddr64 = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD, Win32ImagehlpLine64*);

    Mutex mu{};
    bool initialized = false;
    bool available = false;
    HANDLE process = nullptr;
    PfnSymFromAddr sym_from_addr = nullptr;
    PfnSymGetLineFromAddr64 sym_get_line = nullptr;

    void ensure_loaded() noexcept {
        if (initialized) return;
        initialized = true;
        HMODULE mod = LoadLibraryW(L"dbghelp.dll");
        if (!mod) return;
        auto set_opts = reinterpret_cast<PfnSymSetOptions>(
            reinterpret_cast<void*>(GetProcAddress(mod, "SymSetOptions")));
        auto sym_init = reinterpret_cast<PfnSymInitialize>(
            reinterpret_cast<void*>(GetProcAddress(mod, "SymInitialize")));
        sym_from_addr = reinterpret_cast<PfnSymFromAddr>(
            reinterpret_cast<void*>(GetProcAddress(mod, "SymFromAddr")));
        sym_get_line = reinterpret_cast<PfnSymGetLineFromAddr64>(
            reinterpret_cast<void*>(GetProcAddress(mod, "SymGetLineFromAddr64")));
        if (!set_opts || !sym_init || !sym_from_addr) return;
        // SYMOPT_UNDNAME (0x02) | SYMOPT_DEFERRED_LOADS (0x04) | SYMOPT_LOAD_LINES (0x10)
        set_opts(0x00000016u);
        process = GetCurrentProcess();
        if (sym_init(process, nullptr, TRUE)) {
            available = true;
        }
    }
};

[[nodiscard]] inline Win32DbgHelp& win32_dbghelp() noexcept {
    alignas(Win32DbgHelp) static u8 s_storage[sizeof(Win32DbgHelp)];
    static Win32DbgHelp* s_inst = ::new (static_cast<void*>(s_storage)) Win32DbgHelp();
    return *s_inst;
}

#elif !defined(__EMSCRIPTEN__)

struct PosixUnwindState {
    void** out = nullptr;
    u32 cap = 0u;
    u32 count = 0u;
    u32 skip = 0u;
};

inline _Unwind_Reason_Code posix_unwind_cb(struct _Unwind_Context* ctx, void* arg) noexcept {
    auto* st = static_cast<PosixUnwindState*>(arg);
    const uintptr_t ip = _Unwind_GetIP(ctx);
    if (ip == 0u) {
        return _URC_END_OF_STACK;
    }
    if (st->skip > 0u) {
        --st->skip;
        return _URC_NO_REASON;
    }
    if (st->count >= st->cap) {
        return _URC_END_OF_STACK;
    }
    // Subtract 1 from return address so line lookup points to the call instruction rather than the next line.
    st->out[st->count++] = reinterpret_cast<void*>(ip - 1u);
    return _URC_NO_REASON;
}

#endif

// ============================================================================
// 2. Global Telemetry, Violation Dispatch, and Fault Handler Registry
// ============================================================================

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct alignas(kCacheLineSize) TelemetryShard {
    Atomic<i64> net_bytes{0};
    Atomic<i64> net_blocks{0};
    Atomic<u64> total_allocs{0};
    Atomic<u64> total_frees{0};
    Atomic<i64> arena_net_bytes{0};
};
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

inline constexpr usize kTelemetryShardCount = 64u;

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct alignas(kCacheLineSize) TagSlot {
    FixedString<64> name{};
    Atomic<i64> live_bytes{0};
    Atomic<u64> peak_bytes{0};
    Atomic<u64> budget_bytes{0};
    Atomic<i64> live_blocks{0};
    Atomic<u64> total_allocs{0};
    Atomic<u64> total_frees{0};
    Atomic<u64> budget_exceeded_count{0};
};
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

struct RawTagEntry {
    usize size = 0;
    MemoryTagId tag_id = kUntaggedMemoryTag;
    SourceLoc tag_loc{};
    bool counted_telemetry = false;
};

class RawTagShard {
public:
    static constexpr usize kEmpty = 0u;

    Mutex mu{};
    usize* keys = nullptr;
    RawTagEntry* vals = nullptr;
    usize cap = 0u;
    usize count = 0u;

    [[nodiscard]] bool insert_locked(const void* ptr, RawTagEntry entry) noexcept {
        if (cap == 0u || (count + 1u) * 10u >= cap * 7u) {
            const usize next_cap = (cap == 0u) ? 64u : (cap * 2u);
            if (!rehash_locked(next_cap)) return false;
        }
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmpty) return false;
        const usize mask = cap - 1u;
        usize idx = mix_key(key) & mask;
        for (usize probe = 0u; probe < cap; ++probe) {
            const usize k = keys[idx];
            if (k == key) {
                vals[idx] = entry;
                return true;
            }
            if (k == kEmpty) {
                keys[idx] = key;
                vals[idx] = entry;
                ++count;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

    [[nodiscard]] bool take_locked(const void* ptr, RawTagEntry& out) noexcept {
        if (!keys || !ptr) return false;
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmpty) return false;
        const usize mask = cap - 1u;
        usize idx = mix_key(key) & mask;
        for (usize probe = 0u; probe < cap; ++probe) {
            const usize k = keys[idx];
            if (k == kEmpty) return false;
            if (k == key) {
                out = vals[idx];
                usize hole = idx;
                usize scan = (hole + 1u) & mask;
                while (keys[scan] != kEmpty) {
                    const usize nat = mix_key(keys[scan]) & mask;
                    if (((scan - hole) & mask) <= ((scan - nat) & mask)) {
                        keys[hole] = keys[scan];
                        vals[hole] = vals[scan];
                        hole = scan;
                    }
                    scan = (scan + 1u) & mask;
                }
                keys[hole] = kEmpty;
                --count;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

private:
    [[nodiscard]] static usize mix_key(usize k) noexcept {
        u64 x = static_cast<u64>(k);
        x ^= (x >> 30u);
        x *= 0xBF58476D1CE4E5B9ULL;
        x ^= (x >> 27u);
        return static_cast<usize>(x);
    }

    [[nodiscard]] bool rehash_locked(usize next_cap) noexcept {
        auto* nk = static_cast<usize*>(
            system_allocator()->try_alloc_bytes(next_cap * sizeof(usize), alignof(usize)));
        if (!nk) return false;
        auto* nv = static_cast<RawTagEntry*>(
            system_allocator()->try_alloc_bytes(next_cap * sizeof(RawTagEntry), alignof(RawTagEntry)));
        if (!nv) {
            system_allocator()->free_bytes(nk, next_cap * sizeof(usize), alignof(usize));
            return false;
        }
        mem_zero(nk, next_cap * sizeof(usize));
        const usize mask = next_cap - 1u;
        usize n = 0u;
        for (usize i = 0u; i < cap; ++i) {
            const usize k = keys[i];
            if (k != kEmpty) {
                usize idx = mix_key(k) & mask;
                while (nk[idx] != kEmpty) idx = (idx + 1u) & mask;
                nk[idx] = k;
                nv[idx] = vals[i];
                ++n;
            }
        }
        if (keys) system_allocator()->free_bytes(keys, cap * sizeof(usize), alignof(usize));
        if (vals) system_allocator()->free_bytes(vals, cap * sizeof(RawTagEntry), alignof(RawTagEntry));
        keys = nk;
        vals = nv;
        cap = next_cap;
        count = n;
        return true;
    }
};

inline constexpr usize kRawTagShardCount = 16u;

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct GlobalDiagState {
    TelemetryShard shards[kTelemetryShardCount]{};
    TagSlot tags[kMaxMemoryTags]{};
    RawTagShard raw_tag_shards[kRawTagShardCount]{};
    Mutex tag_reg_mu{};
    Atomic<u32> tag_count{1u}; // slot 0 is always "Untagged"
    Atomic<u64> raw_tagged_blocks{0};
    Atomic<u64> observed_peak_bytes{0};
    Atomic<u64> arena_peak_live_bytes{0};
    Atomic<u64> arena_committed_bytes{0};
    Atomic<u64> arena_peak_committed_bytes{0};
    Atomic<u64> violation_count{0};
    Atomic<u64> break_alloc_id{0};
    Atomic<u32> leak_check_active_count{0};
    Atomic<u8> mode{static_cast<u8>(MemoryDiagMode::Off)};
    Atomic<bool> abort_on_no_alloc{true};
    Atomic<bool> report_leaks_at_exit{true};
    Atomic<MemoryViolationHandler> violation_handler{nullptr};
    Atomic<void*> violation_user_data{nullptr};

    GlobalDiagState() noexcept {
        tags[0].name.assign("Untagged");
    }
};
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

[[nodiscard]] inline GlobalDiagState& global_state() noexcept {
    alignas(GlobalDiagState) static u8 s_storage[sizeof(GlobalDiagState)];
    static GlobalDiagState* s_state = ::new (static_cast<void*>(s_storage)) GlobalDiagState();
    return *s_state;
}

inline void update_atomic_max(Atomic<u64>& target, u64 candidate) noexcept {
    u64 prev = target.load(MemoryOrder::Relaxed);
    while (candidate > prev) {
        if (target.compare_exchange_weak(prev, candidate, MemoryOrder::Relaxed, MemoryOrder::Relaxed)) {
            break;
        }
    }
}

[[nodiscard]] inline TelemetryShard& current_shard(GlobalDiagState& st) noexcept {
    static Atomic<u32> s_next_shard{0u};
    u32 idx = t_shard_index_plus1;
    if (idx == 0u) [[unlikely]] {
        idx = (s_next_shard.fetch_add(1u, MemoryOrder::Relaxed) & (kTelemetryShardCount - 1u)) + 1u;
        t_shard_index_plus1 = idx;
    }
    return st.shards[idx - 1u];
}

[[nodiscard]] inline u64 sum_sharded_live_bytes(const GlobalDiagState& st) noexcept {
    i64 sum = 0;
    for (usize i = 0u; i < kTelemetryShardCount; ++i) {
        sum += st.shards[i].net_bytes.load(MemoryOrder::Relaxed);
    }
    return (sum > 0) ? static_cast<u64>(sum) : 0ULL;
}

[[nodiscard]] inline u64 sum_sharded_arena_live_bytes(const GlobalDiagState& st) noexcept {
    i64 sum = 0;
    for (usize i = 0u; i < kTelemetryShardCount; ++i) {
        sum += st.shards[i].arena_net_bytes.load(MemoryOrder::Relaxed);
    }
    return (sum > 0) ? static_cast<u64>(sum) : 0ULL;
}

inline void record_telemetry_alloc(usize bytes) noexcept {
    GlobalDiagState& st = global_state();
    TelemetryShard& sh = current_shard(st);
    sh.net_bytes.fetch_add(static_cast<i64>(bytes), MemoryOrder::Relaxed);
    sh.net_blocks.fetch_add(1, MemoryOrder::Relaxed);
    const u64 n = sh.total_allocs.fetch_add(1ULL, MemoryOrder::Relaxed) + 1ULL;
    if (bytes >= 16384u || (n & 63ULL) == 0ULL) {
        update_atomic_max(st.observed_peak_bytes, sum_sharded_live_bytes(st));
    }
}

inline void record_telemetry_free(usize bytes) noexcept {
    GlobalDiagState& st = global_state();
    TelemetryShard& sh = current_shard(st);
    sh.net_bytes.fetch_sub(static_cast<i64>(bytes), MemoryOrder::Relaxed);
    sh.net_blocks.fetch_sub(1, MemoryOrder::Relaxed);
    sh.total_frees.fetch_add(1ULL, MemoryOrder::Relaxed);
}

inline constinit Atomic<bool> g_fatal_abort_in_progress{false};

[[noreturn]] inline void terminate_fatal_immediately() noexcept {
#if defined(_WIN32)
    // Bypass MSVC ExitProcess() -> LdrShutdownProcess() TLS teardown, which would re-run ~Arena()
    // and deadlock in DbgHelp SymFromAddr while LdrpLoaderLock is held.
    TerminateProcess(GetCurrentProcess(), 134u);
    for (;;) {
    }
#else
    std::_Exit(134);
#endif
}

inline void dispatch_violation(
    const MemoryViolation& v,
    bool default_fatal,
    bool print_when_unhandled = true
) noexcept {
    ReentrancyGuard guard;
    GlobalDiagState& st = global_state();
    st.violation_count.fetch_add(1ULL, MemoryOrder::Relaxed);

    MemoryViolationHandler handler = st.violation_handler.load(MemoryOrder::Acquire);
    if (handler) {
        void* ud = st.violation_user_data.load(MemoryOrder::Acquire);
        if (handler(v, ud)) {
            return;
        }
    }

    if (default_fatal) {
        if (g_fatal_abort_in_progress.exchange(true, MemoryOrder::AcqRel)) {
            terminate_fatal_immediately();
        }
    }

    if (print_when_unhandled || default_fatal) {
        format_memory_violation(v, [](StringRef chunk) noexcept { stderr_write(chunk); });
        stderr_flush();
    }

    if (default_fatal) {
        terminate_fatal_immediately();
    }
}

[[nodiscard]] inline RawTagShard& raw_tag_shard_for(GlobalDiagState& st, const void* ptr) noexcept {
    const usize h = (reinterpret_cast<usize>(ptr) >> 4u) ^ (reinterpret_cast<usize>(ptr) >> 13u);
    return st.raw_tag_shards[h & (kRawTagShardCount - 1u)];
}

inline void charge_tag_alloc(MemoryTagId tag_id, const SourceLoc& tag_loc, const void* ptr, usize bytes) noexcept {
    if (tag_id == kUntaggedMemoryTag || tag_id >= kMaxMemoryTags || bytes == 0u) return;
    GlobalDiagState& st = global_state();
    TagSlot& ts = st.tags[tag_id];
    const i64 new_signed = ts.live_bytes.fetch_add(static_cast<i64>(bytes), MemoryOrder::Relaxed) +
                           static_cast<i64>(bytes);
    const u64 new_live = (new_signed > 0) ? static_cast<u64>(new_signed) : 0ULL;
    update_atomic_max(ts.peak_bytes, new_live);
    ts.live_blocks.fetch_add(1, MemoryOrder::Relaxed);
    ts.total_allocs.fetch_add(1ULL, MemoryOrder::Relaxed);

    const u64 budget = ts.budget_bytes.load(MemoryOrder::Relaxed);
    if (budget > 0ULL && new_live > budget) [[unlikely]] {
        ts.budget_exceeded_count.fetch_add(1ULL, MemoryOrder::Relaxed);
        MemoryViolation v{};
        v.kind = MemoryViolationKind::TagBudgetExceeded;
        v.address = ptr;
        v.expected_size = static_cast<usize>(budget);
        v.actual_size = static_cast<usize>(new_live);
        v.thread_id = thread_id();
        v.tag_id = tag_id;
        v.tag_loc = tag_loc;
        v.current_trace = capture_stack_trace(2u);
        dispatch_violation(v, false, false);
    }
}

inline void charge_tag_free(MemoryTagId tag_id, usize bytes) noexcept {
    if (tag_id == kUntaggedMemoryTag || tag_id >= kMaxMemoryTags || bytes == 0u) return;
    TagSlot& ts = global_state().tags[tag_id];
    ts.live_bytes.fetch_sub(static_cast<i64>(bytes), MemoryOrder::Relaxed);
    ts.live_blocks.fetch_sub(1, MemoryOrder::Relaxed);
    ts.total_frees.fetch_add(1ULL, MemoryOrder::Relaxed);
}

inline void emit_tag_context(
    const FunctionRef<void(StringRef)>& emit,
    MemoryTagId tag_id,
    const SourceLoc& loc
) noexcept {
    if (!emit || (tag_id == kUntaggedMemoryTag && loc.empty())) return;
    emit_str(emit, "  Tag     : ");
    emit_str(emit, memory_tag_name(tag_id));
    if (!loc.empty()) {
        emit_str(emit, " (");
        emit_str(emit, basename_of_path(StringRef(loc.file_cstr())));
        emit_str(emit, ":");
        emit_u64(emit, static_cast<u64>(loc.line()));
        const StringRef fn(loc.function_cstr());
        if (!fn.empty()) {
            emit_str(emit, " in ");
            emit_str(emit, fn);
        }
        emit_str(emit, ")");
    }
    emit_str(emit, "\n");
}

[[nodiscard]] inline bool find_corrupted_poison_byte(const u8* buf, usize len, usize& out_bad_idx) noexcept {
    if (!buf || len == 0u) return false;
    constexpr u64 kPoisonWord = 0xDDDDDDDDDDDDDDDDULL;
    usize i = 0u;
    while (i < len && ((reinterpret_cast<usize>(buf + i) & 7u) != 0u)) {
        if (buf[i] != kFreePoisonByte) {
            out_bad_idx = i;
            return true;
        }
        ++i;
    }
    while (i + 8u <= len) {
        u64 w = 0ULL;
        mem_copy(&w, buf + i, sizeof(w));
        if (w != kPoisonWord) [[unlikely]] {
            for (usize b = 0u; b < 8u; ++b) {
                if (buf[i + b] != kFreePoisonByte) {
                    out_bad_idx = i + b;
                    return true;
                }
            }
        }
        i += 8u;
    }
    for (; i < len; ++i) {
        if (buf[i] != kFreePoisonByte) {
            out_bad_idx = i;
            return true;
        }
    }
    return false;
}

// ============================================================================
// 3. Out-of-Band Pointer Hash Table & Quarantine Data Structures (FullVerify)
// ============================================================================

struct alignas(8) CanaryPrefix {
    u64 magic = 0;
    u64 alloc_id = 0;
    usize user_size = 0;
    usize user_align = 0;
};
static_assert(sizeof(CanaryPrefix) == 16u + 2u * sizeof(usize));

struct BlockRecord {
    void* user_ptr = nullptr;
    void* raw_ptr = nullptr;
    usize raw_total = 0;
    usize head_space = 0;
    usize user_size = 0;
    usize logical_req_size = 0;
    usize user_align = 0;
    u64 alloc_id = 0;
    u64 alloc_tid = 0;
    u64 free_tid = 0;
    MemoryTagId tag_id = kUntaggedMemoryTag;
    SourceLoc tag_loc{};
    StackTrace alloc_trace{};
    StackTrace free_trace{};
    bool is_quarantined = false;
    bool in_caching_pool = false;
    bool ignore_leak = false;
};

inline void copy_stack_trace_active(StackTrace& dst, const StackTrace& src) noexcept {
    const u32 n = (src.count <= StackTrace::kMaxFrames) ? src.count : StackTrace::kMaxFrames;
    dst.count = n;
    if (n > 0u) {
        mem_copy(dst.frames, src.frames, static_cast<usize>(n) * sizeof(void*));
    }
}

inline void copy_block_record_active(BlockRecord& dst, const BlockRecord& src) noexcept {
    dst.user_ptr = src.user_ptr;
    dst.raw_ptr = src.raw_ptr;
    dst.raw_total = src.raw_total;
    dst.head_space = src.head_space;
    dst.user_size = src.user_size;
    dst.logical_req_size = src.logical_req_size;
    dst.user_align = src.user_align;
    dst.alloc_id = src.alloc_id;
    dst.alloc_tid = src.alloc_tid;
    dst.free_tid = src.free_tid;
    dst.tag_id = src.tag_id;
    dst.tag_loc = src.tag_loc;
    copy_stack_trace_active(dst.alloc_trace, src.alloc_trace);
    copy_stack_trace_active(dst.free_trace, src.free_trace);
    dst.is_quarantined = src.is_quarantined;
    dst.in_caching_pool = src.in_caching_pool;
    dst.ignore_leak = src.ignore_leak;
}

struct EvictedHistoryEntry {
    const void* user_ptr = nullptr;
    usize user_size = 0;
    usize user_align = 0;
    u64 alloc_id = 0;
    MemoryTagId tag_id = kUntaggedMemoryTag;
    SourceLoc tag_loc{};
    StackTrace alloc_trace{};
    StackTrace free_trace{};
};

class BlockRecordTable {
public:
    static constexpr usize kEmptyKey = 0u;

    BlockRecordTable() noexcept = default;
    ~BlockRecordTable() noexcept { destroy(); }

    BlockRecordTable(const BlockRecordTable&) = delete;
    BlockRecordTable& operator=(const BlockRecordTable&) = delete;

    void destroy() noexcept {
        if (m_keys) {
            system_allocator()->free_bytes(m_keys, m_cap * sizeof(usize), alignof(usize));
            m_keys = nullptr;
        }
        if (m_val_idx) {
            system_allocator()->free_bytes(m_val_idx, m_cap * sizeof(u32), alignof(u32));
            m_val_idx = nullptr;
        }
        if (m_pool) {
            system_allocator()->free_bytes(m_pool, m_cap * sizeof(BlockRecord), alignof(BlockRecord));
            m_pool = nullptr;
        }
        if (m_free_slots) {
            system_allocator()->free_bytes(m_free_slots, m_cap * sizeof(u32), alignof(u32));
            m_free_slots = nullptr;
        }
        m_cap = 0u;
        m_size = 0u;
        m_pool_top = 0u;
        m_free_count = 0u;
    }

    [[nodiscard]] BlockRecord* find(const void* ptr) noexcept {
        if (!m_keys || !ptr) return nullptr;
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmptyKey) return nullptr;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == kEmptyKey) return nullptr;
            if (k == key) return &m_pool[m_val_idx[idx]];
            idx = (idx + 1u) & mask;
        }
        return nullptr;
    }

    [[nodiscard]] bool insert(const BlockRecord& rec) noexcept {
        if (m_cap == 0u || (m_size + 1u) * 10u >= m_cap * 7u) {
            const usize next_cap = (m_cap == 0u) ? 256u : (m_cap * 2u);
            if (!rehash(next_cap)) return false;
        }
        const usize key = reinterpret_cast<usize>(rec.user_ptr);
        if (key == kEmptyKey) return false;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == key) {
                copy_block_record_active(m_pool[m_val_idx[idx]], rec);
                return true;
            }
            if (k == kEmptyKey) {
                if (m_free_count == 0u && m_pool_top >= m_cap) [[unlikely]] {
                    return false;
                }
                const u32 slot = (m_free_count > 0u)
                                     ? m_free_slots[--m_free_count]
                                     : static_cast<u32>(m_pool_top++);
                m_keys[idx] = key;
                m_val_idx[idx] = slot;
                copy_block_record_active(m_pool[slot], rec);
                ++m_size;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

    bool erase(const void* ptr) noexcept {
        if (!m_keys || !ptr) return false;
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmptyKey) return false;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == kEmptyKey) return false;
            if (k == key) {
                const u32 freed_slot = m_val_idx[idx];
                if (m_free_count < m_cap) {
                    m_free_slots[m_free_count++] = freed_slot;
                }
                // Knuth Algorithm R shifts only 12 B (key + u32 pool index), keeping hash probes L2-resident.
                usize hole = idx;
                usize scan = (hole + 1u) & mask;
                while (m_keys[scan] != kEmptyKey) {
                    const usize nat = hash_ptr(m_keys[scan]) & mask;
                    if (((scan - hole) & mask) <= ((scan - nat) & mask)) {
                        m_keys[hole] = m_keys[scan];
                        m_val_idx[hole] = m_val_idx[scan];
                        hole = scan;
                    }
                    scan = (scan + 1u) & mask;
                }
                m_keys[hole] = kEmptyKey;
                --m_size;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool slot_Occupied(usize i) const noexcept {
        return m_keys && i < m_cap && m_keys[i] != kEmptyKey;
    }
    [[nodiscard]] BlockRecord& slot_value(usize i) noexcept { return m_pool[m_val_idx[i]]; }
    [[nodiscard]] const BlockRecord& slot_value(usize i) const noexcept { return m_pool[m_val_idx[i]]; }

private:
    [[nodiscard]] static usize hash_ptr(usize k) noexcept {
        u64 x = static_cast<u64>(k);
        x ^= (x >> 30u);
        x *= 0xBF58476D1CE4E5B9ULL;
        x ^= (x >> 27u);
        x *= 0x94D049BB133111EBULL;
        x ^= (x >> 31u);
        return static_cast<usize>(x);
    }

    [[nodiscard]] bool rehash(usize new_cap) noexcept {
        auto* new_keys = static_cast<usize*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(usize), alignof(usize)));
        if (!new_keys) return false;
        auto* new_val_idx = static_cast<u32*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(u32), alignof(u32)));
        if (!new_val_idx) {
            system_allocator()->free_bytes(new_keys, new_cap * sizeof(usize), alignof(usize));
            return false;
        }
        auto* new_pool = static_cast<BlockRecord*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(BlockRecord), alignof(BlockRecord)));
        if (!new_pool) {
            system_allocator()->free_bytes(new_val_idx, new_cap * sizeof(u32), alignof(u32));
            system_allocator()->free_bytes(new_keys, new_cap * sizeof(usize), alignof(usize));
            return false;
        }
        auto* new_free_slots = static_cast<u32*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(u32), alignof(u32)));
        if (!new_free_slots) {
            system_allocator()->free_bytes(new_pool, new_cap * sizeof(BlockRecord), alignof(BlockRecord));
            system_allocator()->free_bytes(new_val_idx, new_cap * sizeof(u32), alignof(u32));
            system_allocator()->free_bytes(new_keys, new_cap * sizeof(usize), alignof(usize));
            return false;
        }
        mem_zero(new_keys, new_cap * sizeof(usize));

        const usize mask = new_cap - 1u;
        usize new_count = 0u;
        for (usize i = 0u; i < m_cap; ++i) {
            const usize k = m_keys[i];
            if (k != kEmptyKey) {
                usize idx = hash_ptr(k) & mask;
                while (new_keys[idx] != kEmptyKey) {
                    idx = (idx + 1u) & mask;
                }
                const u32 slot = static_cast<u32>(new_count);
                new_keys[idx] = k;
                new_val_idx[idx] = slot;
                copy_block_record_active(new_pool[slot], m_pool[m_val_idx[i]]);
                ++new_count;
            }
        }
        if (m_keys) system_allocator()->free_bytes(m_keys, m_cap * sizeof(usize), alignof(usize));
        if (m_val_idx) system_allocator()->free_bytes(m_val_idx, m_cap * sizeof(u32), alignof(u32));
        if (m_pool) system_allocator()->free_bytes(m_pool, m_cap * sizeof(BlockRecord), alignof(BlockRecord));
        if (m_free_slots) system_allocator()->free_bytes(m_free_slots, m_cap * sizeof(u32), alignof(u32));
        m_keys = new_keys;
        m_val_idx = new_val_idx;
        m_pool = new_pool;
        m_free_slots = new_free_slots;
        m_cap = new_cap;
        m_size = new_count;
        m_pool_top = new_count;
        m_free_count = 0u;
        return true;
    }

    usize* m_keys = nullptr;
    u32* m_val_idx = nullptr;
    BlockRecord* m_pool = nullptr;
    u32* m_free_slots = nullptr;
    usize m_cap = 0u;
    usize m_size = 0u;
    usize m_pool_top = 0u;
    usize m_free_count = 0u;
};

class PtrSlotIndex {
public:
    static constexpr usize kEmptyKey = 0u;

    PtrSlotIndex() noexcept = default;
    ~PtrSlotIndex() noexcept { destroy(); }

    PtrSlotIndex(const PtrSlotIndex&) = delete;
    PtrSlotIndex& operator=(const PtrSlotIndex&) = delete;

    void destroy() noexcept {
        if (m_keys) {
            system_allocator()->free_bytes(m_keys, m_cap * sizeof(usize), alignof(usize));
            m_keys = nullptr;
        }
        if (m_vals) {
            system_allocator()->free_bytes(m_vals, m_cap * sizeof(usize), alignof(usize));
            m_vals = nullptr;
        }
        m_cap = 0u;
        m_size = 0u;
    }

    [[nodiscard]] bool find(const void* ptr, usize& out_slot) const noexcept {
        if (!m_keys || !ptr) return false;
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmptyKey) return false;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == kEmptyKey) return false;
            if (k == key) {
                out_slot = m_vals[idx];
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

    [[nodiscard]] bool insert(const void* ptr, usize slot_idx) noexcept {
        if (!ptr) return false;
        if (m_cap == 0u || (m_size + 1u) * 10u >= m_cap * 7u) {
            const usize next_cap = (m_cap == 0u) ? 256u : (m_cap * 2u);
            if (!rehash(next_cap)) return false;
        }
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmptyKey) return false;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == key) {
                m_vals[idx] = slot_idx;
                return true;
            }
            if (k == kEmptyKey) {
                m_keys[idx] = key;
                m_vals[idx] = slot_idx;
                ++m_size;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

    bool erase(const void* ptr) noexcept {
        if (!m_keys || !ptr) return false;
        const usize key = reinterpret_cast<usize>(ptr);
        if (key == kEmptyKey) return false;
        const usize mask = m_cap - 1u;
        usize idx = hash_ptr(key) & mask;
        for (usize probe = 0u; probe < m_cap; ++probe) {
            const usize k = m_keys[idx];
            if (k == kEmptyKey) return false;
            if (k == key) {
                usize hole = idx;
                usize scan = (hole + 1u) & mask;
                while (m_keys[scan] != kEmptyKey) {
                    const usize nat = hash_ptr(m_keys[scan]) & mask;
                    if (((scan - hole) & mask) <= ((scan - nat) & mask)) {
                        m_keys[hole] = m_keys[scan];
                        m_vals[hole] = m_vals[scan];
                        hole = scan;
                    }
                    scan = (scan + 1u) & mask;
                }
                m_keys[hole] = kEmptyKey;
                m_vals[hole] = 0u;
                --m_size;
                return true;
            }
            idx = (idx + 1u) & mask;
        }
        return false;
    }

private:
    [[nodiscard]] static usize hash_ptr(usize k) noexcept {
        u64 x = static_cast<u64>(k);
        x ^= (x >> 30u);
        x *= 0xBF58476D1CE4E5B9ULL;
        x ^= (x >> 27u);
        x *= 0x94D049BB133111EBULL;
        x ^= (x >> 31u);
        return static_cast<usize>(x);
    }

    [[nodiscard]] bool rehash(usize new_cap) noexcept {
        auto* new_keys = static_cast<usize*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(usize), alignof(usize)));
        if (!new_keys) return false;
        auto* new_vals = static_cast<usize*>(
            system_allocator()->try_alloc_bytes(new_cap * sizeof(usize), alignof(usize)));
        if (!new_vals) {
            system_allocator()->free_bytes(new_keys, new_cap * sizeof(usize), alignof(usize));
            return false;
        }
        mem_zero(new_keys, new_cap * sizeof(usize));

        const usize mask = new_cap - 1u;
        usize new_count = 0u;
        for (usize i = 0u; i < m_cap; ++i) {
            const usize k = m_keys[i];
            if (k != kEmptyKey) {
                usize idx = hash_ptr(k) & mask;
                while (new_keys[idx] != kEmptyKey) {
                    idx = (idx + 1u) & mask;
                }
                new_keys[idx] = k;
                new_vals[idx] = m_vals[i];
                ++new_count;
            }
        }
        if (m_keys) system_allocator()->free_bytes(m_keys, m_cap * sizeof(usize), alignof(usize));
        if (m_vals) system_allocator()->free_bytes(m_vals, m_cap * sizeof(usize), alignof(usize));
        m_keys = new_keys;
        m_vals = new_vals;
        m_cap = new_cap;
        m_size = new_count;
        return true;
    }

    usize* m_keys = nullptr;
    usize* m_vals = nullptr;
    usize m_cap = 0u;
    usize m_size = 0u;
};

void format_stack_trace_impl(
    ArrayRef<void* const> frames,
    FunctionRef<void(StringRef)> emit,
    bool async_crash_safe
) noexcept;

void format_memory_violation_impl(
    const MemoryViolation& v,
    FunctionRef<void(StringRef)> emit,
    bool async_crash_safe
) noexcept;

} // namespace detail::memdiag

// ============================================================================
// Public StackTrace & Formatting Implementation
// ============================================================================

u32 capture_stack_trace(MutArrayRef<void*> out_frames, u32 skip_frames) noexcept {
    if (out_frames.empty()) return 0u;
    const u32 max_n = (out_frames.size() > 62u) ? 62u : as<u32>(out_frames.size());
#if defined(_WIN32)
    const USHORT captured = RtlCaptureStackBackTrace(
        static_cast<ULONG>(skip_frames + 1u),
        static_cast<ULONG>(max_n),
        out_frames.data(),
        nullptr);
    return static_cast<u32>(captured);
#elif !defined(__EMSCRIPTEN__)
    detail::memdiag::PosixUnwindState st{};
    st.out = out_frames.data();
    st.cap = max_n;
    st.count = 0u;
    st.skip = skip_frames + 1u;
    _Unwind_Backtrace(&detail::memdiag::posix_unwind_cb, &st);
    return st.count;
#else
    keel::unused(skip_frames, max_n);
    return 0u;
#endif
}

StackTrace capture_stack_trace(u32 skip_frames) noexcept {
    StackTrace st{};
    st.count = capture_stack_trace(MutArrayRef<void*>(st.frames, StackTrace::kMaxFrames), skip_frames + 1u);
    return st;
}

void detail::memdiag::format_stack_trace_impl(
    ArrayRef<void* const> frames,
    FunctionRef<void(StringRef)> emit,
    bool async_crash_safe
) noexcept {
    if (!emit || frames.empty()) return;
    detail::memdiag::ReentrancyGuard guard;

#if defined(_WIN32)
    detail::memdiag::Win32DbgHelp& dbg = detail::memdiag::win32_dbghelp();
    UniqueLock<Mutex> lk(dbg.mu, kDeferLock);
    if (async_crash_safe) {
        // Inside VEH crash handling, never block on a contended symbol lock or invoke LoadLibraryW.
        keel::discard(lk.try_lock());
    } else {
        lk.lock();
        dbg.ensure_loaded();
    }
    const bool can_use_dbg = lk.owns_lock() && dbg.available && dbg.sym_from_addr;

    alignas(detail::memdiag::Win32SymbolInfo) u8 sym_buf[sizeof(detail::memdiag::Win32SymbolInfo) + 512u]{};
    auto* sym = reinterpret_cast<detail::memdiag::Win32SymbolInfo*>(sym_buf);
    sym->SizeOfStruct = sizeof(detail::memdiag::Win32SymbolInfo);
    sym->MaxNameLen = 511u;

    for (usize i = 0u; i < frames.size(); ++i) {
        const void* ip = frames[i];
        const DWORD64 addr64 = static_cast<DWORD64>(reinterpret_cast<usize>(ip));

        detail::memdiag::emit_str(emit, "    #");
        detail::memdiag::emit_u64(emit, static_cast<u64>(i));
        detail::memdiag::emit_str(emit, " ");

        bool printed_sym = false;
        if (can_use_dbg) {
            DWORD64 sym_disp = 0;
            if (dbg.sym_from_addr(dbg.process, addr64, &sym_disp, sym)) {
                const usize nlen = (sym->NameLen <= 511u) ? static_cast<usize>(sym->NameLen) : 511u;
                detail::memdiag::emit_str(emit, StringRef(sym->Name, nlen));
                printed_sym = true;

                bool printed_line = false;
                if (dbg.sym_get_line) {
                    detail::memdiag::Win32ImagehlpLine64 line_info{};
                    line_info.SizeOfStruct = sizeof(line_info);
                    DWORD line_disp = 0;
                    if (dbg.sym_get_line(dbg.process, addr64, &line_disp, &line_info) && line_info.FileName) {
                        detail::memdiag::emit_str(emit, " (");
                        detail::memdiag::emit_str(
                            emit, detail::memdiag::basename_of_path(StringRef(line_info.FileName)));
                        detail::memdiag::emit_str(emit, ":");
                        detail::memdiag::emit_u64(emit, static_cast<u64>(line_info.LineNumber));
                        detail::memdiag::emit_str(emit, ")");
                        printed_line = true;
                    }
                }
                if (!printed_line && sym_disp != 0) {
                    detail::memdiag::emit_str(emit, "+");
                    detail::memdiag::emit_hex_ptr(emit, static_cast<usize>(sym_disp), false);
                }
            }
        }

        if (!printed_sym) {
            HMODULE mod = nullptr;
            if (GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(ip),
                    &mod) &&
                mod != nullptr) {
                wchar_t wpath[260]{};
                const DWORD wlen = GetModuleFileNameW(mod, wpath, 259u);
                if (wlen > 0u) {
                    char utf8_path[512]{};
                    const int ulen = WideCharToMultiByte(
                        CP_UTF8, 0, wpath, static_cast<int>(wlen), utf8_path, 511, nullptr, nullptr);
                    if (ulen > 0) {
                        detail::memdiag::emit_str(
                            emit,
                            detail::memdiag::basename_of_path(StringRef(utf8_path, static_cast<usize>(ulen))));
                        const usize rva =
                            reinterpret_cast<usize>(ip) - reinterpret_cast<usize>(mod);
                        detail::memdiag::emit_str(emit, "+");
                        detail::memdiag::emit_hex_ptr(emit, rva, false);
                        printed_sym = true;
                    }
                }
            }
        }

        detail::memdiag::emit_str(emit, " [");
        detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(ip), true);
        detail::memdiag::emit_str(emit, "]\n");
    }
#elif !defined(__EMSCRIPTEN__)
    using PfnCxaDemangle = char* (*)(const char*, char*, size_t*, int*);
    PfnCxaDemangle demangle_fn = nullptr;
    if (!async_crash_safe) {
        static PfnCxaDemangle s_demangle =
            reinterpret_cast<PfnCxaDemangle>(dlsym(RTLD_DEFAULT, "__cxa_demangle"));
        demangle_fn = s_demangle;
    }

    for (usize i = 0u; i < frames.size(); ++i) {
        const void* ip = frames[i];
        detail::memdiag::emit_str(emit, "    #");
        detail::memdiag::emit_u64(emit, static_cast<u64>(i));
        detail::memdiag::emit_str(emit, " ");

        Dl_info info{};
        if (dladdr(ip, &info) != 0) {
            if (info.dli_fname) {
                detail::memdiag::emit_str(
                    emit, detail::memdiag::basename_of_path(StringRef(info.dli_fname)));
                detail::memdiag::emit_str(emit, "!");
            }
            if (info.dli_sname) {
                // In async SIGSEGV/SIGBUS handlers, `demangle_fn` is null so `malloc`/`free` are never called.
                int status = -1;
                char* demangled = demangle_fn ? demangle_fn(info.dli_sname, nullptr, nullptr, &status) : nullptr;
                if (status == 0 && demangled) {
                    detail::memdiag::emit_str(emit, StringRef(demangled));
                    std::free(demangled);
                } else {
                    if (demangled) std::free(demangled);
                    detail::memdiag::emit_str(emit, StringRef(info.dli_sname));
                }
                const usize disp =
                    reinterpret_cast<usize>(ip) - reinterpret_cast<usize>(info.dli_saddr);
                detail::memdiag::emit_str(emit, "+");
                detail::memdiag::emit_hex_ptr(emit, disp, false);
            } else if (info.dli_fbase) {
                const usize rva =
                    reinterpret_cast<usize>(ip) - reinterpret_cast<usize>(info.dli_fbase);
                detail::memdiag::emit_hex_ptr(emit, rva, false);
            }
        }

        detail::memdiag::emit_str(emit, " [");
        detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(ip), true);
        detail::memdiag::emit_str(emit, "]\n");
    }
#else
    keel::unused(async_crash_safe);
    for (usize i = 0u; i < frames.size(); ++i) {
        detail::memdiag::emit_str(emit, "    #");
        detail::memdiag::emit_u64(emit, static_cast<u64>(i));
        detail::memdiag::emit_str(emit, " [");
        detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(frames[i]), true);
        detail::memdiag::emit_str(emit, "]\n");
    }
#endif
}

void format_stack_trace(ArrayRef<void* const> frames, FunctionRef<void(StringRef)> emit) noexcept {
    detail::memdiag::format_stack_trace_impl(frames, emit, false);
}

void detail::memdiag::format_memory_violation_impl(
    const MemoryViolation& v,
    FunctionRef<void(StringRef)> emit,
    bool async_crash_safe
) noexcept {
    if (!emit) return;
    detail::memdiag::ReentrancyGuard guard;

    detail::memdiag::emit_str(emit, "\n================ KEEL MEMORY VIOLATION: ");
    detail::memdiag::emit_str(emit, memory_violation_kind_name(v.kind));
    detail::memdiag::emit_str(emit, " ================\n");

    detail::memdiag::emit_str(emit, "  Address : ");
    detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(v.address), true);
    if (v.alloc_id != 0ULL) {
        detail::memdiag::emit_str(emit, " (alloc_id=");
        detail::memdiag::emit_u64(emit, v.alloc_id);
        detail::memdiag::emit_str(emit, ")");
    }
    detail::memdiag::emit_str(emit, "\n");

    if (v.kind == MemoryViolationKind::TagBudgetExceeded) {
        detail::memdiag::emit_str(emit, "  Budget  : live ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.actual_size));
        detail::memdiag::emit_str(emit, " B exceeded limit ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.expected_size));
        detail::memdiag::emit_str(emit, " B\n");
    } else if (v.kind == MemoryViolationKind::SizeMismatch) {
        detail::memdiag::emit_str(emit, "  Size    : allocated ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.expected_size));
        detail::memdiag::emit_str(emit, " B, freed/reallocated with ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.actual_size));
        detail::memdiag::emit_str(emit, " B\n");
    } else if (v.kind == MemoryViolationKind::AlignMismatch) {
        detail::memdiag::emit_str(emit, "  Align   : allocated align=");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.expected_align));
        detail::memdiag::emit_str(emit, ", freed/reallocated with align=");
        detail::memdiag::emit_u64(emit, static_cast<u64>(v.actual_align));
        detail::memdiag::emit_str(emit, "\n");
    } else if (v.expected_size != 0u || v.actual_size != 0u) {
        const usize sz = (v.expected_size != 0u) ? v.expected_size : v.actual_size;
        const usize al = (v.expected_align != 0u) ? v.expected_align : v.actual_align;
        detail::memdiag::emit_str(emit, "  Block   : ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(sz));
        detail::memdiag::emit_str(emit, " B (align ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(al));
        detail::memdiag::emit_str(emit, ")");
        if (v.fault_offset != 0 ||
            v.kind == MemoryViolationKind::GuardPageFault ||
            v.kind == MemoryViolationKind::WriteAfterFree ||
            v.kind == MemoryViolationKind::BufferOverflow) {
            detail::memdiag::emit_str(emit, ", fault offset ");
            detail::memdiag::emit_i64(emit, static_cast<i64>(v.fault_offset));
            detail::memdiag::emit_str(emit, " B");
        }
        detail::memdiag::emit_str(emit, "\n");
    }

    detail::memdiag::emit_tag_context(emit, v.tag_id, v.tag_loc);

    if (!v.current_trace.empty()) {
        detail::memdiag::emit_str(emit, "  Detected at:\n");
        detail::memdiag::format_stack_trace_impl(v.current_trace.as_ref(), emit, async_crash_safe);
    }
    if (!v.alloc_trace.empty()) {
        detail::memdiag::emit_str(emit, "  Allocated at:\n");
        detail::memdiag::format_stack_trace_impl(v.alloc_trace.as_ref(), emit, async_crash_safe);
    }
    if (!v.free_trace.empty()) {
        detail::memdiag::emit_str(emit, "  Previously freed at:\n");
        detail::memdiag::format_stack_trace_impl(v.free_trace.as_ref(), emit, async_crash_safe);
    }
    detail::memdiag::emit_str(emit, "========================================================================\n");
}

void format_memory_violation(const MemoryViolation& v, FunctionRef<void(StringRef)> emit) noexcept {
    detail::memdiag::format_memory_violation_impl(v, emit, false);
}

// ============================================================================
// 4. DebugAllocator Implementation (`FullVerify`)
// ============================================================================

struct DebugAllocator::Impl {
    static constexpr usize kEvictedHistoryCap = 2048u;
    // Cap quarantine by block count as well as byte budget so heavy small-block churn stays cache-resident.
    static constexpr usize kMaxQuarantineBlocks = 16384u;

    Allocator* upstream = nullptr;
    Mutex mu{};
    detail::memdiag::BlockRecordTable table{};

    // FIFO Quarantine circular queue of quarantined `user_ptr`s
    void** quarantine_ring = nullptr;
    usize quarantine_cap = 0u;
    usize quarantine_head = 0u;
    usize quarantine_count = 0u;
    usize quarantine_bytes = 0u;
    Atomic<usize> quarantine_max_bytes{usize{4} * 1024u * 1024u};

    // Recent evicted frees circular history for post-eviction DoubleFree detection
    detail::memdiag::EvictedHistoryEntry history[kEvictedHistoryCap]{};
    usize history_cursor = 0u;

    Atomic<u64> live_bytes{0};
    Atomic<u64> peak_bytes{0};
    Atomic<u64> live_blocks{0};
    Atomic<u64> total_allocs{0};
    Atomic<u64> total_frees{0};
    Atomic<u64> next_id{0};
    Atomic<bool> capture_stacks{true};
    bool count_in_global_telemetry = false;

    Impl(Allocator* up, usize q_max, bool stacks, bool global_tel) noexcept
        : upstream(up ? up : system_allocator()),
          quarantine_max_bytes(q_max),
          capture_stacks(stacks),
          count_in_global_telemetry(global_tel) {}

    ~Impl() noexcept {
        purge_quarantine_locked(false);
        for (usize i = 0u; i < table.capacity(); ++i) {
            if (table.slot_Occupied(i)) {
                const detail::memdiag::BlockRecord& rec = table.slot_value(i);
                upstream->free_bytes(rec.raw_ptr, rec.raw_total, max(rec.user_align, kDefaultAlign));
            }
        }
        table.destroy();
        if (quarantine_ring) {
            system_allocator()->free_bytes(quarantine_ring, quarantine_cap * sizeof(void*), alignof(void*));
            quarantine_ring = nullptr;
        }
    }

    static void write_canaries(const detail::memdiag::BlockRecord& rec) noexcept {
        auto* u_bytes = static_cast<u8*>(rec.user_ptr);
        auto* r_bytes = static_cast<u8*>(rec.raw_ptr);
        const usize prefix_off = rec.head_space - sizeof(detail::memdiag::CanaryPrefix);
        for (usize i = 0u; i < prefix_off; ++i) {
            r_bytes[i] = detail::memdiag::canary_byte(rec.user_ptr, i ^ 0x55AAu);
        }
        detail::memdiag::CanaryPrefix pref{};
        pref.magic = detail::memdiag::prefix_magic(
            rec.is_quarantined ? detail::memdiag::kFreePrefixMagic : detail::memdiag::kLivePrefixMagic,
            rec.user_ptr,
            rec.alloc_id);
        pref.alloc_id = rec.alloc_id;
        pref.user_size = rec.user_size;
        pref.user_align = rec.user_align;
        mem_copy(u_bytes - sizeof(detail::memdiag::CanaryPrefix), &pref, sizeof(pref));

        u8* tail = u_bytes + rec.user_size;
        static_assert((detail::memdiag::kTailCanaryBytes % 8u) == 0u);
        constexpr usize kTailWords = detail::memdiag::kTailCanaryBytes / 8u;
        for (usize q = 0u; q < kTailWords; ++q) {
            const u64 w = detail::memdiag::canary_word64(rec.user_ptr, q);
            mem_copy(tail + q * 8u, &w, sizeof(w));
        }
    }

    [[nodiscard]] static bool verify_block_integrity(
        const detail::memdiag::BlockRecord& rec,
        MemoryViolationKind& out_kind,
        isize& out_offset
    ) noexcept {
        const auto* u_bytes = static_cast<const u8*>(rec.user_ptr);
        const auto* r_bytes = static_cast<const u8*>(rec.raw_ptr);
        const usize prefix_off = rec.head_space - sizeof(detail::memdiag::CanaryPrefix);

        for (usize i = 0u; i < prefix_off; ++i) {
            if (r_bytes[i] != detail::memdiag::canary_byte(rec.user_ptr, i ^ 0x55AAu)) {
                out_kind = MemoryViolationKind::BufferUnderflow;
                out_offset = -static_cast<isize>(rec.head_space - i);
                return false;
            }
        }

        detail::memdiag::CanaryPrefix pref{};
        mem_copy(&pref, u_bytes - sizeof(detail::memdiag::CanaryPrefix), sizeof(pref));
        const u64 expected_magic = detail::memdiag::prefix_magic(
            rec.is_quarantined ? detail::memdiag::kFreePrefixMagic : detail::memdiag::kLivePrefixMagic,
            rec.user_ptr,
            rec.alloc_id);
        if (pref.magic != expected_magic || pref.alloc_id != rec.alloc_id ||
            pref.user_size != rec.user_size || pref.user_align != rec.user_align) {
            out_kind = MemoryViolationKind::BufferUnderflow;
            out_offset = -static_cast<isize>(sizeof(detail::memdiag::CanaryPrefix));
            return false;
        }

        if (!rec.is_quarantined && !rec.in_caching_pool &&
            rec.logical_req_size > 0u && rec.logical_req_size < rec.user_size) {
            for (usize off = rec.logical_req_size; off < rec.user_size; ++off) {
                if (u_bytes[off] != detail::memdiag::canary_byte(rec.user_ptr, detail::memdiag::kTailCanaryBytes + off)) {
                    out_kind = MemoryViolationKind::BufferOverflow;
                    out_offset = static_cast<isize>(off);
                    return false;
                }
            }
        }

        const u8* tail = u_bytes + rec.user_size;
        constexpr usize kTailWords = detail::memdiag::kTailCanaryBytes / 8u;
        for (usize q = 0u; q < kTailWords; ++q) {
            u64 actual = 0ULL;
            mem_copy(&actual, tail + q * 8u, sizeof(actual));
            const u64 expected = detail::memdiag::canary_word64(rec.user_ptr, q);
            if (actual != expected) [[unlikely]] {
                for (usize b = 0u; b < 8u; ++b) {
                    const usize i = q * 8u + b;
                    if (tail[i] != detail::memdiag::canary_byte(rec.user_ptr, i)) {
                        out_kind = MemoryViolationKind::BufferOverflow;
                        out_offset = static_cast<isize>(rec.user_size + i);
                        return false;
                    }
                }
            }
        }

        if (rec.is_quarantined || rec.in_caching_pool) {
            usize bad_off = 0u;
            if (detail::memdiag::find_corrupted_poison_byte(u_bytes, rec.user_size, bad_off)) {
                out_kind = MemoryViolationKind::WriteAfterFree;
                out_offset = static_cast<isize>(bad_off);
                return false;
            }
        }
        return true;
    }

    bool push_quarantine_ptr(void* user_ptr) noexcept {
        if (quarantine_count == quarantine_cap) {
            const usize next_cap = (quarantine_cap == 0u) ? 256u : (quarantine_cap * 2u);
            auto* next_ring = static_cast<void**>(
                system_allocator()->try_alloc_bytes(next_cap * sizeof(void*), alignof(void*)));
            if (!next_ring) return false;
            for (usize i = 0u; i < quarantine_count; ++i) {
                next_ring[i] = quarantine_ring[(quarantine_head + i) % quarantine_cap];
            }
            if (quarantine_ring) {
                system_allocator()->free_bytes(quarantine_ring, quarantine_cap * sizeof(void*), alignof(void*));
            }
            quarantine_ring = next_ring;
            quarantine_cap = next_cap;
            quarantine_head = 0u;
        }
        const usize tail_idx = (quarantine_head + quarantine_count) % quarantine_cap;
        quarantine_ring[tail_idx] = user_ptr;
        ++quarantine_count;
        return true;
    }

    void evict_one_quarantined_locked(bool check_integrity, StackTrace* caller_trace) noexcept {
        if (quarantine_count == 0u) return;
        void* q_ptr = quarantine_ring[quarantine_head];
        quarantine_head = (quarantine_head + 1u) % quarantine_cap;
        --quarantine_count;

        detail::memdiag::BlockRecord* rec_ptr = table.find(q_ptr);
        if (!rec_ptr) return;
        const detail::memdiag::BlockRecord& rec = *rec_ptr;
        if (quarantine_bytes >= rec.user_size) {
            quarantine_bytes -= rec.user_size;
        } else {
            quarantine_bytes = 0u;
        }

        if (check_integrity) {
            MemoryViolationKind vkind = MemoryViolationKind::WriteAfterFree;
            isize voff = 0;
            if (!verify_block_integrity(rec, vkind, voff)) {
                MemoryViolation v{};
                v.kind = vkind;
                v.address = rec.user_ptr;
                v.expected_size = rec.user_size;
                v.expected_align = rec.user_align;
                v.fault_offset = voff;
                v.alloc_id = rec.alloc_id;
                v.thread_id = rec.free_tid;
                v.tag_id = rec.tag_id;
                v.tag_loc = rec.tag_loc;
                if (caller_trace) v.current_trace = *caller_trace;
                v.alloc_trace = rec.alloc_trace;
                v.free_trace = rec.free_trace;
                detail::memdiag::dispatch_violation(v, true);
            }
        }

        detail::memdiag::EvictedHistoryEntry& hist = history[history_cursor];
        hist.user_ptr = rec.user_ptr;
        hist.user_size = rec.user_size;
        hist.user_align = rec.user_align;
        hist.alloc_id = rec.alloc_id;
        hist.tag_id = rec.tag_id;
        hist.tag_loc = rec.tag_loc;
        detail::memdiag::copy_stack_trace_active(hist.alloc_trace, rec.alloc_trace);
        detail::memdiag::copy_stack_trace_active(hist.free_trace, rec.free_trace);
        history_cursor = (history_cursor + 1u) % kEvictedHistoryCap;

        void* raw_p = rec.raw_ptr;
        const usize raw_tot = rec.raw_total;
        const usize eff_al = max(rec.user_align, kDefaultAlign);
        table.erase(q_ptr);
        upstream->free_bytes(raw_p, raw_tot, eff_al);
    }

    void purge_quarantine_locked(bool check_integrity) noexcept {
        StackTrace trace{};
        if (check_integrity && capture_stacks.load(MemoryOrder::Relaxed)) {
            trace = capture_stack_trace(2u);
        }
        while (quarantine_count > 0u) {
            evict_one_quarantined_locked(check_integrity, check_integrity ? &trace : nullptr);
        }
    }

    [[nodiscard]] const detail::memdiag::EvictedHistoryEntry* find_in_history(const void* ptr) const noexcept {
        for (usize i = 0u; i < kEvictedHistoryCap; ++i) {
            const usize idx = (history_cursor + kEvictedHistoryCap - 1u - i) % kEvictedHistoryCap;
            if (history[idx].user_ptr == ptr) {
                return &history[idx];
            }
        }
        return nullptr;
    }

    [[nodiscard]] void* alloc_impl(
        usize size,
        usize align,
        MemoryTagId cur_tag,
        const SourceLoc& cur_loc,
        bool ignore_leak_flag,
        bool charge_tag_now,
        u32 stack_skip
    ) noexcept {
        if (size == 0u) return nullptr;

        if (!detail::memdiag::t_in_diag && detail::memdiag::t_no_alloc_depth > 0u) [[unlikely]] {
            ++detail::memdiag::t_no_alloc_violations;
            MemoryViolation v{};
            v.kind = MemoryViolationKind::NoAllocViolation;
            v.actual_size = size;
            v.actual_align = align;
            v.thread_id = thread_id();
            v.tag_id = cur_tag;
            v.tag_loc = cur_loc;
            v.current_trace = capture_stack_trace(stack_skip);
            detail::memdiag::dispatch_violation(
                v, detail::memdiag::global_state().abort_on_no_alloc.load(MemoryOrder::Relaxed));
        }

        detail::memdiag::ReentrancyGuard guard;

        const usize eff_align = max(align, kDefaultAlign);
        usize head_space = 0u;
        if (!detail::memdiag::checked_align_up_pow2(
                sizeof(detail::memdiag::CanaryPrefix), eff_align, head_space)) [[unlikely]] {
            return nullptr;
        }
        usize mid_bytes = 0u;
        usize raw_total = 0u;
        if (!detail::memdiag::checked_add(head_space, size, mid_bytes) ||
            !detail::memdiag::checked_add(mid_bytes, detail::memdiag::kTailCanaryBytes, raw_total)) [[unlikely]] {
            return nullptr;
        }

        void* raw_ptr = upstream->try_alloc_bytes(raw_total, eff_align);
        if (!raw_ptr) return nullptr;

        void* user_ptr = static_cast<u8*>(raw_ptr) + head_space;
        const u64 id = next_id.fetch_add(1ULL, MemoryOrder::Relaxed) + 1ULL;

        const u64 trap_id = detail::memdiag::global_state().break_alloc_id.load(MemoryOrder::Relaxed);
        if (trap_id != 0ULL && id == trap_id) [[unlikely]] {
            detail::memdiag::debug_trap();
        }

        mem_set(user_ptr, detail::memdiag::kInitPoisonByte, size);

        detail::memdiag::BlockRecord rec;
        rec.user_ptr = user_ptr;
        rec.raw_ptr = raw_ptr;
        rec.raw_total = raw_total;
        rec.head_space = head_space;
        rec.user_size = size;
        rec.logical_req_size = size;
        rec.user_align = align;
        rec.alloc_id = id;
        rec.alloc_tid = thread_id();
        rec.free_tid = 0ULL;
        rec.tag_id = cur_tag;
        rec.tag_loc = cur_loc;
        rec.is_quarantined = false;
        rec.in_caching_pool = false;
        rec.ignore_leak = ignore_leak_flag;
        if (capture_stacks.load(MemoryOrder::Relaxed)) {
            rec.alloc_trace = capture_stack_trace(stack_skip);
        } else {
            rec.alloc_trace.count = 0u;
        }
        rec.free_trace.count = 0u;
        write_canaries(rec);

        {
            LockGuard<Mutex> lk(mu);
            if (!table.insert(rec)) [[unlikely]] {
                upstream->free_bytes(raw_ptr, raw_total, eff_align);
                return nullptr;
            }
        }

        const u64 cur_live = live_bytes.fetch_add(static_cast<u64>(size), MemoryOrder::Relaxed) +
                             static_cast<u64>(size);
        detail::memdiag::update_atomic_max(peak_bytes, cur_live);
        live_blocks.fetch_add(1ULL, MemoryOrder::Relaxed);
        total_allocs.fetch_add(1ULL, MemoryOrder::Relaxed);
        if (count_in_global_telemetry) {
            detail::memdiag::record_telemetry_alloc(size);
            if (charge_tag_now) {
                detail::memdiag::charge_tag_alloc(cur_tag, cur_loc, user_ptr, size);
            }
        }
        return user_ptr;
    }

    static void* alloc_cb(void* ctx, usize size, usize align) noexcept {
        auto* self = static_cast<Impl*>(ctx);
        return self->alloc_impl(
            size,
            align,
            detail::memdiag::t_active_tag_id,
            detail::memdiag::t_active_tag_loc,
            detail::memdiag::t_ignore_leaks_depth > 0u,
            true,
            2u);
    }

    void free_impl(void* ptr, usize size, usize align, bool discharge_tag_now, u32 stack_skip) noexcept {
        if (!ptr) return;
        detail::memdiag::ReentrancyGuard guard;

        StackTrace cur_trace;
        cur_trace.count = 0u;
        if (capture_stacks.load(MemoryOrder::Relaxed)) {
            cur_trace = capture_stack_trace(stack_skip);
        }

        LockGuard<Mutex> lk(mu);
        detail::memdiag::BlockRecord* rec = table.find(ptr);
        if (!rec) {
            if (const detail::memdiag::EvictedHistoryEntry* hist = find_in_history(ptr)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::DoubleFree;
                v.address = ptr;
                v.expected_size = hist->user_size;
                v.actual_size = size;
                v.expected_align = hist->user_align;
                v.actual_align = align;
                v.alloc_id = hist->alloc_id;
                v.thread_id = thread_id();
                v.tag_id = hist->tag_id;
                v.tag_loc = hist->tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = hist->alloc_trace;
                v.free_trace = hist->free_trace;
                detail::memdiag::dispatch_violation(v, true);
                return;
            }
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = ptr;
            v.actual_size = size;
            v.actual_align = align;
            v.thread_id = thread_id();
            v.current_trace = cur_trace;
            detail::memdiag::dispatch_violation(v, true);
            return;
        }

        if (rec->is_quarantined) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::DoubleFree;
            v.address = ptr;
            v.expected_size = rec->user_size;
            v.actual_size = size;
            v.expected_align = rec->user_align;
            v.actual_align = align;
            v.alloc_id = rec->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = rec->tag_id;
            v.tag_loc = rec->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = rec->alloc_trace;
            v.free_trace = rec->free_trace;
            detail::memdiag::dispatch_violation(v, true);
            return;
        }

        if (rec->user_size != size) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::SizeMismatch;
            v.address = ptr;
            v.expected_size = rec->user_size;
            v.actual_size = size;
            v.expected_align = rec->user_align;
            v.actual_align = align;
            v.alloc_id = rec->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = rec->tag_id;
            v.tag_loc = rec->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = rec->alloc_trace;
            detail::memdiag::dispatch_violation(v, true);
        }

        if (rec->user_align != align) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::AlignMismatch;
            v.address = ptr;
            v.expected_size = rec->user_size;
            v.actual_size = size;
            v.expected_align = rec->user_align;
            v.actual_align = align;
            v.alloc_id = rec->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = rec->tag_id;
            v.tag_loc = rec->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = rec->alloc_trace;
            detail::memdiag::dispatch_violation(v, true);
        }

        MemoryViolationKind corr_kind = MemoryViolationKind::BufferOverflow;
        isize corr_off = 0;
        if (!verify_block_integrity(*rec, corr_kind, corr_off)) {
            MemoryViolation v{};
            v.kind = corr_kind;
            v.address = ptr;
            v.expected_size = rec->user_size;
            v.actual_size = size;
            v.expected_align = rec->user_align;
            v.actual_align = align;
            v.fault_offset = corr_off;
            v.alloc_id = rec->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = rec->tag_id;
            v.tag_loc = rec->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = rec->alloc_trace;
            detail::memdiag::dispatch_violation(v, true);
        }

        const usize freed_user_size = rec->user_size;
        live_bytes.fetch_sub(static_cast<u64>(freed_user_size), MemoryOrder::Relaxed);
        live_blocks.fetch_sub(1ULL, MemoryOrder::Relaxed);
        total_frees.fetch_add(1ULL, MemoryOrder::Relaxed);
        if (count_in_global_telemetry) {
            detail::memdiag::record_telemetry_free(freed_user_size);
            if (discharge_tag_now) {
                detail::memdiag::charge_tag_free(rec->tag_id, freed_user_size);
            }
        }

        mem_set(rec->user_ptr, detail::memdiag::kFreePoisonByte, freed_user_size);
        rec->is_quarantined = true;
        rec->free_tid = thread_id();
        detail::memdiag::copy_stack_trace_active(rec->free_trace, cur_trace);
        write_canaries(*rec);

        const usize q_max = quarantine_max_bytes.load(MemoryOrder::Relaxed);
        if (q_max == 0u || freed_user_size > q_max || !push_quarantine_ptr(ptr)) {
            detail::memdiag::EvictedHistoryEntry& hist = history[history_cursor];
            hist.user_ptr = rec->user_ptr;
            hist.user_size = rec->user_size;
            hist.user_align = rec->user_align;
            hist.alloc_id = rec->alloc_id;
            hist.tag_id = rec->tag_id;
            hist.tag_loc = rec->tag_loc;
            detail::memdiag::copy_stack_trace_active(hist.alloc_trace, rec->alloc_trace);
            detail::memdiag::copy_stack_trace_active(hist.free_trace, rec->free_trace);
            history_cursor = (history_cursor + 1u) % kEvictedHistoryCap;

            void* raw_p = rec->raw_ptr;
            const usize raw_tot = rec->raw_total;
            const usize eff_al = max(rec->user_align, kDefaultAlign);
            table.erase(ptr);
            upstream->free_bytes(raw_p, raw_tot, eff_al);
            return;
        }

        quarantine_bytes += freed_user_size;
        while ((quarantine_bytes > q_max || quarantine_count > kMaxQuarantineBlocks) && quarantine_count > 0u) {
            evict_one_quarantined_locked(true, &cur_trace);
        }
    }

    static void free_cb(void* ctx, void* ptr, usize size, usize align) noexcept {
        static_cast<Impl*>(ctx)->free_impl(ptr, size, align, true, 2u);
    }

    static void* realloc_cb(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept {
        if (!ptr) return alloc_cb(ctx, new_size, align);
        if (new_size == 0u) {
            free_cb(ctx, ptr, old_size, align);
            return nullptr;
        }
        auto* self = static_cast<Impl*>(ctx);
        usize old_user_size = old_size;
        usize actual_copy_size = min(old_size, new_size);
        MemoryTagId old_tag = kUntaggedMemoryTag;
        SourceLoc old_loc{};
        bool old_ignore_leak = false;

        {
            detail::memdiag::ReentrancyGuard guard;
            StackTrace cur_trace{};
            if (self->capture_stacks.load(MemoryOrder::Relaxed)) {
                cur_trace = capture_stack_trace(1u);
            }
            LockGuard<Mutex> lk(self->mu);
            detail::memdiag::BlockRecord* rec = self->table.find(ptr);
            if (!rec) {
                MemoryViolation v{};
                v.kind = (self->find_in_history(ptr) != nullptr)
                             ? MemoryViolationKind::DoubleFree
                             : MemoryViolationKind::InvalidFree;
                v.address = ptr;
                v.actual_size = old_size;
                v.actual_align = align;
                v.thread_id = thread_id();
                v.current_trace = cur_trace;
                detail::memdiag::dispatch_violation(v, true);
                return nullptr;
            }
            if (rec->is_quarantined) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::DoubleFree;
                v.address = ptr;
                v.expected_size = rec->user_size;
                v.actual_size = old_size;
                v.alloc_id = rec->alloc_id;
                v.thread_id = thread_id();
                v.tag_id = rec->tag_id;
                v.tag_loc = rec->tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = rec->alloc_trace;
                v.free_trace = rec->free_trace;
                detail::memdiag::dispatch_violation(v, true);
                return nullptr;
            }
            old_user_size = rec->user_size;
            actual_copy_size = min(old_user_size, new_size);
            old_tag = rec->tag_id;
            old_loc = rec->tag_loc;
            old_ignore_leak = rec->ignore_leak;
        }

        const MemoryTagId active_tag = detail::memdiag::t_active_tag_id;
        const MemoryTagId eff_tag = (active_tag != kUntaggedMemoryTag) ? active_tag : old_tag;
        const SourceLoc eff_loc = (active_tag != kUntaggedMemoryTag) ? detail::memdiag::t_active_tag_loc : old_loc;
        const bool eff_ignore_leak = (detail::memdiag::t_ignore_leaks_depth > 0u) || old_ignore_leak;

        void* new_ptr = self->alloc_impl(new_size, align, eff_tag, eff_loc, eff_ignore_leak, false, 2u);
        if (!new_ptr) return nullptr;
        if (actual_copy_size > 0u) {
            mem_copy(new_ptr, ptr, actual_copy_size);
        }
        self->free_impl(ptr, old_size, align, false, 2u);
        if (self->count_in_global_telemetry) {
            detail::memdiag::charge_tag_free(old_tag, old_user_size);
            detail::memdiag::charge_tag_alloc(eff_tag, eff_loc, new_ptr, new_size);
        }
        return new_ptr;
    }
};

DebugAllocator::DebugAllocator(Allocator* upstream, usize quarantine_max_bytes, bool capture_callstacks) noexcept {
    detail::memdiag::ReentrancyGuard guard;
    void* mem = system_allocator()->try_alloc_bytes(sizeof(Impl), alignof(Impl));
    if (mem) {
        m_impl = ::new (mem) Impl(upstream, quarantine_max_bytes, capture_callstacks, false);
    }
    m_alloc.alloc = &Impl::alloc_cb;
    m_alloc.realloc = &Impl::realloc_cb;
    m_alloc.free = &Impl::free_cb;
    m_alloc.ctx = m_impl;
}

DebugAllocator::~DebugAllocator() noexcept {
    if (m_impl) {
        detail::memdiag::ReentrancyGuard guard;
        m_impl->~Impl();
        system_allocator()->free_bytes(m_impl, sizeof(Impl), alignof(Impl));
        m_impl = nullptr;
    }
}

u64 DebugAllocator::live_bytes() const noexcept {
    return m_impl ? m_impl->live_bytes.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 DebugAllocator::peak_bytes() const noexcept {
    return m_impl ? m_impl->peak_bytes.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 DebugAllocator::live_blocks() const noexcept {
    return m_impl ? m_impl->live_blocks.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 DebugAllocator::total_allocs() const noexcept {
    return m_impl ? m_impl->total_allocs.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 DebugAllocator::total_frees() const noexcept {
    return m_impl ? m_impl->total_frees.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 DebugAllocator::current_alloc_id() const noexcept {
    return m_impl ? m_impl->next_id.load(MemoryOrder::Relaxed) : 0ULL;
}

void DebugAllocator::set_quarantine_max_bytes(usize max_bytes) noexcept {
    if (!m_impl) return;
    detail::memdiag::ReentrancyGuard guard;
    m_impl->quarantine_max_bytes.store(max_bytes, MemoryOrder::Relaxed);
    LockGuard<Mutex> lk(m_impl->mu);
    StackTrace trace = capture_stack_trace(1u);
    while (m_impl->quarantine_bytes > max_bytes && m_impl->quarantine_count > 0u) {
        m_impl->evict_one_quarantined_locked(true, &trace);
    }
}

void DebugAllocator::set_capture_callstacks(bool enabled) noexcept {
    if (m_impl) m_impl->capture_stacks.store(enabled, MemoryOrder::Relaxed);
}

void DebugAllocator::purge_quarantine() noexcept {
    if (!m_impl) return;
    detail::memdiag::ReentrancyGuard guard;
    LockGuard<Mutex> lk(m_impl->mu);
    m_impl->purge_quarantine_locked(true);
}

bool DebugAllocator::validate() noexcept {
    if (!m_impl) return true;
    detail::memdiag::ReentrancyGuard guard;
    StackTrace cur_trace{};
    if (m_impl->capture_stacks.load(MemoryOrder::Relaxed)) {
        cur_trace = capture_stack_trace(1u);
    }

    LockGuard<Mutex> lk(m_impl->mu);
    bool all_ok = true;
    for (usize i = 0u; i < m_impl->table.capacity(); ++i) {
        if (!m_impl->table.slot_Occupied(i)) continue;
        const detail::memdiag::BlockRecord& rec = m_impl->table.slot_value(i);
        MemoryViolationKind vkind = MemoryViolationKind::BufferOverflow;
        isize voff = 0;
        if (!Impl::verify_block_integrity(rec, vkind, voff)) {
            all_ok = false;
            MemoryViolation v{};
            v.kind = vkind;
            v.address = rec.user_ptr;
            v.expected_size = rec.user_size;
            v.expected_align = rec.user_align;
            v.fault_offset = voff;
            v.alloc_id = rec.alloc_id;
            v.thread_id = thread_id();
            v.tag_id = rec.tag_id;
            v.tag_loc = rec.tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = rec.alloc_trace;
            v.free_trace = rec.free_trace;
            detail::memdiag::dispatch_violation(v, true);
        }
    }
    return all_ok;
}

usize DebugAllocator::report_leaks(FunctionRef<void(StringRef)> emit, u64 since_alloc_id) noexcept {
    if (!m_impl) return 0u;
    detail::memdiag::ReentrancyGuard guard;
    LockGuard<Mutex> lk(m_impl->mu);

    usize leak_blocks = 0u;
    u64 leak_bytes = 0ULL;
    for (usize i = 0u; i < m_impl->table.capacity(); ++i) {
        if (!m_impl->table.slot_Occupied(i)) continue;
        const detail::memdiag::BlockRecord& rec = m_impl->table.slot_value(i);
        if (rec.is_quarantined || rec.ignore_leak || rec.alloc_id <= since_alloc_id) continue;
        ++leak_blocks;
        leak_bytes += static_cast<u64>(rec.user_size);
    }

    if (leak_blocks == 0u || !emit) {
        return leak_blocks;
    }

    detail::memdiag::emit_str(emit, "\n================ KEEL MEMORY LEAK REPORT ================\n");
    detail::memdiag::emit_str(emit, "  Leaked : ");
    detail::memdiag::emit_u64(emit, leak_bytes);
    detail::memdiag::emit_str(emit, " B across ");
    detail::memdiag::emit_u64(emit, static_cast<u64>(leak_blocks));
    detail::memdiag::emit_str(emit, " block(s)\n");

    usize shown = 0u;
    for (usize i = 0u; i < m_impl->table.capacity(); ++i) {
        if (!m_impl->table.slot_Occupied(i)) continue;
        const detail::memdiag::BlockRecord& rec = m_impl->table.slot_value(i);
        if (rec.is_quarantined || rec.ignore_leak || rec.alloc_id <= since_alloc_id) continue;

        detail::memdiag::emit_str(emit, "\n  [LEAK] alloc_id=");
        detail::memdiag::emit_u64(emit, rec.alloc_id);
        detail::memdiag::emit_str(emit, ", ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(rec.user_size));
        detail::memdiag::emit_str(emit, " B (align ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(rec.user_align));
        detail::memdiag::emit_str(emit, ") at ");
        detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(rec.user_ptr), true);
        detail::memdiag::emit_str(emit, "\n");
        detail::memdiag::emit_tag_context(emit, rec.tag_id, rec.tag_loc);
        if (!rec.alloc_trace.empty()) {
            format_stack_trace(rec.alloc_trace.as_ref(), emit);
        }
        if (++shown >= 64u && shown < leak_blocks) {
            detail::memdiag::emit_str(emit, "\n  ... (");
            detail::memdiag::emit_u64(emit, static_cast<u64>(leak_blocks - shown));
            detail::memdiag::emit_str(emit, " additional leaked block(s) omitted)\n");
            break;
        }
    }
    detail::memdiag::emit_str(emit, "=========================================================\n");
    return leak_blocks;
}

// ============================================================================
// 5. OS Guard-Page Allocator & Production GWP-ASan Sampled Pool
// ============================================================================

namespace detail::memdiag {

struct FaultInspectorEntry {
    const void* ctx = nullptr;
    bool (*diagnose)(const void* ctx, const void* fault_addr, MemoryViolation& out_v) noexcept = nullptr;
};

inline constexpr usize kMaxFaultInspectors = 16u;
inline Atomic<usize> g_fault_inspector_count{0u};
inline FaultInspectorEntry g_fault_inspectors[kMaxFaultInspectors]{};
inline OnceFlag g_fault_handler_once;

[[nodiscard]] inline bool inspect_registered_guard_fault(const void* fault_addr, MemoryViolation& out_v) noexcept {
    const usize n = g_fault_inspector_count.load(MemoryOrder::Acquire);
    for (usize i = 0u; i < n; ++i) {
        if (g_fault_inspectors[i].diagnose &&
            g_fault_inspectors[i].diagnose(g_fault_inspectors[i].ctx, fault_addr, out_v)) {
            return true;
        }
    }
    return false;
}

#if defined(_WIN32)
inline LONG WINAPI win32_guard_veh(PEXCEPTION_POINTERS ep) noexcept {
    if (!ep || !ep->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (ep->ExceptionRecord->NumberParameters < 2u) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const void* fault_addr = reinterpret_cast<const void*>(ep->ExceptionRecord->ExceptionInformation[1]);
    MemoryViolation v{};
    if (inspect_registered_guard_fault(fault_addr, v)) {
        v.current_trace = capture_stack_trace(1u);
        format_memory_violation_impl(v, [](StringRef chunk) noexcept { stderr_write(chunk); }, true);
        stderr_flush();
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#elif !defined(__EMSCRIPTEN__)
inline struct sigaction g_prev_sigsegv{};
inline struct sigaction g_prev_sigbus{};

inline void posix_guard_sigaction(int sig, siginfo_t* info, void* uctx) noexcept {
    if (info) {
        MemoryViolation v{};
        if (inspect_registered_guard_fault(info->si_addr, v)) {
            v.current_trace = capture_stack_trace(1u);
            format_memory_violation_impl(v, [](StringRef chunk) noexcept { stderr_write(chunk); }, true);
            stderr_flush();
        }
    }
    const struct sigaction& prev = (sig == SIGSEGV) ? g_prev_sigsegv : g_prev_sigbus;
    if ((prev.sa_flags & SA_SIGINFO) != 0 && prev.sa_sigaction != nullptr) {
        prev.sa_sigaction(sig, info, uctx);
        return;
    }
    if (prev.sa_handler != SIG_DFL && prev.sa_handler != SIG_IGN && prev.sa_handler != nullptr) {
        prev.sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

inline void register_fault_inspector(
    const void* ctx,
    bool (*diagnose)(const void* ctx, const void* fault_addr, MemoryViolation& out_v) noexcept
) noexcept {
    call_once(g_fault_handler_once, []() noexcept {
#if defined(_WIN32)
        // Warm up dbghelp.dll under normal thread context so VEH never needs LoadLibraryW during a fault.
        {
            Win32DbgHelp& dbg = win32_dbghelp();
            LockGuard<Mutex> lk(dbg.mu);
            dbg.ensure_loaded();
        }
        keel::discard(AddVectoredExceptionHandler(1u, &win32_guard_veh));
#elif !defined(__EMSCRIPTEN__)
        // Pre-warm _Unwind_Backtrace while heap and loader are healthy so libgcc_s is loaded before any SIGSEGV.
        keel::discard(capture_stack_trace(0u));
        struct sigaction sa{};
        sa.sa_sigaction = &posix_guard_sigaction;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_SIGINFO | SA_NODEFER;
        sigaction(SIGSEGV, &sa, &g_prev_sigsegv);
        sigaction(SIGBUS, &sa, &g_prev_sigbus);
#endif
    });

    const usize n = g_fault_inspector_count.load(MemoryOrder::Acquire);
    for (usize i = 0u; i < n; ++i) {
        if (g_fault_inspectors[i].ctx == ctx) return;
    }
    if (n < kMaxFaultInspectors) {
        g_fault_inspectors[n].ctx = ctx;
        g_fault_inspectors[n].diagnose = diagnose;
        g_fault_inspector_count.store(n + 1u, MemoryOrder::Release);
    }
}

[[nodiscard]] inline u8* os_reserve_guard_region(usize total_bytes) noexcept {
#if defined(_WIN32)
    return static_cast<u8*>(VirtualAlloc(nullptr, static_cast<SIZE_T>(total_bytes), MEM_RESERVE, PAGE_NOACCESS));
#elif defined(__EMSCRIPTEN__)
    void* p = nullptr;
    if (posix_memalign(&p, sys_page_size(), total_bytes) != 0) return nullptr;
    return static_cast<u8*>(p);
#else
    void* p = mmap(nullptr, total_bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? nullptr : static_cast<u8*>(p);
#endif
}

[[nodiscard]] inline bool os_commit_guard_pages(u8* addr, usize bytes) noexcept {
#if defined(_WIN32)
    return VirtualAlloc(addr, static_cast<SIZE_T>(bytes), MEM_COMMIT, PAGE_READWRITE) != nullptr; //-V773
#elif defined(__EMSCRIPTEN__)
    keel::unused(addr, bytes);
    return true;
#else
    return mprotect(addr, bytes, PROT_READ | PROT_WRITE) == 0;
#endif
}

inline void os_decommit_guard_pages(u8* addr, usize bytes) noexcept {
#if defined(_WIN32)
    keel::discard(VirtualFree(addr, static_cast<SIZE_T>(bytes), MEM_DECOMMIT));
#elif defined(__EMSCRIPTEN__)
    mem_set(addr, kFreePoisonByte, bytes);
#else
    keel::discard(mprotect(addr, bytes, PROT_NONE));
#if defined(MADV_DONTNEED)
    keel::discard(madvise(addr, bytes, MADV_DONTNEED));
#endif
#endif
}

inline void os_release_guard_region(u8* base, usize total_bytes) noexcept {
    if (!base) return;
#if defined(_WIN32)
    keel::unused(total_bytes);
    keel::discard(VirtualFree(base, 0, MEM_RELEASE));
#elif defined(__EMSCRIPTEN__)
    keel::unused(total_bytes);
    std::free(base);
#else
    keel::discard(munmap(base, total_bytes));
#endif
}

} // namespace detail::memdiag

struct GuardPageAllocator::Impl {
    static constexpr usize kEvictedHistoryCap = 512u;

    struct RegionSlot {
        u8* region_base = nullptr;
        usize region_bytes = 0;
        u8* commit_base = nullptr;
        usize commit_bytes = 0;
        u8* user_ptr = nullptr;
        usize user_size = 0;
        usize user_align = 0;
        usize slack_bytes = 0;
        u64 alloc_id = 0;
        MemoryTagId tag_id = kUntaggedMemoryTag;
        SourceLoc tag_loc{};
        StackTrace alloc_trace{};
        StackTrace free_trace{};
        usize next_free = kInvalidIndex;
        bool quarantined = false;
        bool occupied = false;
    };

    mutable Mutex mu{};
    usize page_size = 4096u;
    RegionSlot* slots = nullptr;
    usize slots_cap = 0u;
    usize slots_used = 0u;
    usize free_slot_head = kInvalidIndex;
    detail::memdiag::PtrSlotIndex ptr_index{};

    usize* quarantine_fifo = nullptr;
    usize quarantine_max = 64u;
    usize quarantine_head = 0u;
    usize quarantine_count = 0u;

    detail::memdiag::EvictedHistoryEntry history[kEvictedHistoryCap]{};
    usize history_cursor = 0u;

    Atomic<u64> live_bytes{0};
    Atomic<u64> live_blocks{0};
    Atomic<u64> total_allocs{0};
    Atomic<u64> total_frees{0};
    Atomic<u64> next_id{0};
    bool capture_stacks = true;
    bool count_in_global_telemetry = false;

    Impl(usize max_q, bool stacks, bool global_tel) noexcept
        : page_size(max<usize>(sys_page_size(), 4096u)),
          quarantine_max(max_q),
          capture_stacks(stacks),
          count_in_global_telemetry(global_tel) {
        if (quarantine_max > 0u) {
            quarantine_fifo = static_cast<usize*>(
                system_allocator()->try_alloc_bytes(quarantine_max * sizeof(usize), alignof(usize)));
            if (!quarantine_fifo) quarantine_max = 0u;
        }
        detail::memdiag::register_fault_inspector(this, &Impl::diagnose_static);
    }

    ~Impl() noexcept {
        for (usize i = 0u; i < slots_cap; ++i) {
            if (slots[i].occupied && slots[i].region_base) {
                detail::memdiag::os_release_guard_region(slots[i].region_base, slots[i].region_bytes);
            }
        }
        ptr_index.destroy();
        if (slots) {
            system_allocator()->free_bytes(slots, slots_cap * sizeof(RegionSlot), alignof(RegionSlot));
        }
        if (quarantine_fifo) {
            system_allocator()->free_bytes(quarantine_fifo, quarantine_max * sizeof(usize), alignof(usize));
        }
    }

    [[nodiscard]] bool acquire_slot_index(usize& out_idx) noexcept {
        if (free_slot_head != kInvalidIndex) {
            out_idx = free_slot_head;
            free_slot_head = slots[out_idx].next_free;
            slots[out_idx].next_free = kInvalidIndex;
            return true;
        }
        const usize next_cap = (slots_cap == 0u) ? 128u : (slots_cap * 2u);
        auto* next_slots = static_cast<RegionSlot*>(
            system_allocator()->try_alloc_bytes(next_cap * sizeof(RegionSlot), alignof(RegionSlot)));
        if (!next_slots) return false;
        mem_zero(next_slots, next_cap * sizeof(RegionSlot));
        if (slots) {
            mem_copy(next_slots, slots, slots_cap * sizeof(RegionSlot));
            system_allocator()->free_bytes(slots, slots_cap * sizeof(RegionSlot), alignof(RegionSlot));
        }
        out_idx = slots_cap;
        next_slots[out_idx].next_free = kInvalidIndex;
        for (usize i = slots_cap + 1u; i + 1u < next_cap; ++i) {
            next_slots[i].next_free = i + 1u;
        }
        if (slots_cap + 1u < next_cap) {
            next_slots[next_cap - 1u].next_free = free_slot_head;
            free_slot_head = slots_cap + 1u;
        }
        slots = next_slots;
        slots_cap = next_cap;
        return true;
    }

    void release_slot_index_locked(usize idx) noexcept {
        slots[idx] = RegionSlot{};
        slots[idx].next_free = free_slot_head;
        free_slot_head = idx;
        --slots_used;
    }

    void record_evicted_history_locked(const RegionSlot& s) noexcept {
        detail::memdiag::EvictedHistoryEntry& hist = history[history_cursor];
        hist.user_ptr = s.user_ptr;
        hist.user_size = s.user_size;
        hist.user_align = s.user_align;
        hist.alloc_id = s.alloc_id;
        hist.tag_id = s.tag_id;
        hist.tag_loc = s.tag_loc;
        hist.alloc_trace = s.alloc_trace;
        hist.free_trace = s.free_trace;
        history_cursor = (history_cursor + 1u) % kEvictedHistoryCap;
    }

    [[nodiscard]] const detail::memdiag::EvictedHistoryEntry* find_in_history_locked(
        const void* ptr
    ) const noexcept {
        for (usize i = 0u; i < kEvictedHistoryCap; ++i) {
            const usize idx = (history_cursor + kEvictedHistoryCap - 1u - i) % kEvictedHistoryCap;
            if (history[idx].user_ptr == ptr) {
                return &history[idx];
            }
        }
        return nullptr;
    }

    [[nodiscard]] RegionSlot* find_by_user_ptr(const void* ptr, usize& out_idx) noexcept {
        if (!ptr_index.find(ptr, out_idx) || out_idx >= slots_cap || !slots[out_idx].occupied) {
            return nullptr;
        }
        return &slots[out_idx];
    }

    static bool diagnose_static(const void* ctx, const void* fault_addr, MemoryViolation& out_v) noexcept {
        const auto* self = static_cast<const Impl*>(ctx);
        return self->diagnose_fault_impl(fault_addr, out_v);
    }

    [[nodiscard]] bool diagnose_fault_impl(const void* fault_addr, MemoryViolation& out_v) const noexcept {
        UniqueLock<Mutex> lk(mu, kTryToLock);
        if (!lk.owns_lock()) {
            return false;
        }
        const usize f = reinterpret_cast<usize>(fault_addr);
        for (usize i = 0u; i < slots_cap; ++i) {
            const RegionSlot& s = slots[i];
            if (!s.occupied || !s.region_base) continue;
            const usize r_begin = reinterpret_cast<usize>(s.region_base);
            if (f >= r_begin && f < r_begin + s.region_bytes) {
                out_v = MemoryViolation{};
                out_v.kind = MemoryViolationKind::GuardPageFault;
                out_v.address = fault_addr;
                out_v.expected_size = s.user_size;
                out_v.expected_align = s.user_align;
                out_v.fault_offset =
                    static_cast<isize>(f) - static_cast<isize>(reinterpret_cast<usize>(s.user_ptr));
                out_v.alloc_id = s.alloc_id;
                out_v.tag_id = s.tag_id;
                out_v.tag_loc = s.tag_loc;
                out_v.alloc_trace = s.alloc_trace;
                if (s.quarantined) {
                    out_v.free_trace = s.free_trace;
                }
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool handle_if_quarantined_inner_ptr(void* inner_ptr) noexcept {
        if (!inner_ptr) return false;
        detail::memdiag::ReentrancyGuard guard;
        StackTrace cur_trace{};
        if (capture_stacks) cur_trace = capture_stack_trace(2u);

        LockGuard<Mutex> lk(mu);
        const usize f = reinterpret_cast<usize>(inner_ptr);
        for (usize i = 0u; i < slots_cap; ++i) {
            const RegionSlot& s = slots[i];
            if (!s.occupied || !s.quarantined || !s.commit_base) continue;
            const usize c_begin = reinterpret_cast<usize>(s.commit_base);
            if (f >= c_begin && f < c_begin + s.commit_bytes) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::DoubleFree;
                v.address = inner_ptr;
                v.expected_size = s.user_size;
                v.expected_align = s.user_align;
                v.alloc_id = s.alloc_id;
                v.thread_id = thread_id();
                v.tag_id = s.tag_id;
                v.tag_loc = s.tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = s.alloc_trace;
                v.free_trace = s.free_trace;
                detail::memdiag::dispatch_violation(v, true);
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] void* alloc_impl(
        usize size,
        usize align,
        MemoryTagId cur_tag,
        const SourceLoc& cur_loc,
        bool charge_tag_now,
        u32 stack_skip,
        bool count_heap_telemetry = true,
        bool check_no_alloc = true
    ) noexcept {
        if (size == 0u) return nullptr;

        if (check_no_alloc && !detail::memdiag::t_in_diag && detail::memdiag::t_no_alloc_depth > 0u) [[unlikely]] {
            ++detail::memdiag::t_no_alloc_violations;
            MemoryViolation v{};
            v.kind = MemoryViolationKind::NoAllocViolation;
            v.actual_size = size;
            v.actual_align = align;
            v.thread_id = thread_id();
            v.tag_id = cur_tag;
            v.tag_loc = cur_loc;
            v.current_trace = capture_stack_trace(stack_skip);
            detail::memdiag::dispatch_violation(
                v, detail::memdiag::global_state().abort_on_no_alloc.load(MemoryOrder::Relaxed));
        }

        detail::memdiag::ReentrancyGuard guard;
        const usize eff_align = (align != 0u && (align & (align - 1u)) == 0u) ? align : kDefaultAlign;
        const usize P = page_size;

        // Data bytes needed when right-aligning `size` down to `eff_align`
        usize padded_need = 0u;
        usize data_bytes = 0u;
        usize total_region = 0u;
        const usize max_align_pad = (eff_align > P) ? eff_align : (eff_align - 1u);
        if (!detail::memdiag::checked_add(size, max_align_pad, padded_need) ||
            !detail::memdiag::checked_align_up_pow2(padded_need, P, data_bytes) ||
            !detail::memdiag::checked_add(data_bytes, 2u * P, total_region)) [[unlikely]] {
            return nullptr;
        }

        u8* region = detail::memdiag::os_reserve_guard_region(total_region);
        if (!region) return nullptr;

        u8* data_begin = region + P;
        u8* data_end = data_begin + data_bytes;
        const usize raw_end_addr = reinterpret_cast<usize>(data_end);
        const usize user_addr = (raw_end_addr - size) & ~(eff_align - 1u);
        if (user_addr < reinterpret_cast<usize>(data_begin)) [[unlikely]] {
            detail::memdiag::os_release_guard_region(region, total_region);
            return nullptr;
        }

        const usize commit_start_addr = user_addr & ~(P - 1u);
        u8* commit_base = reinterpret_cast<u8*>(commit_start_addr);
        const usize commit_bytes = raw_end_addr - commit_start_addr;

        if (!detail::memdiag::os_commit_guard_pages(commit_base, commit_bytes)) [[unlikely]] {
            detail::memdiag::os_release_guard_region(region, total_region);
            return nullptr;
        }

        u8* user_ptr = reinterpret_cast<u8*>(user_addr);
        const usize lead_bytes = static_cast<usize>(user_ptr - commit_base);
        const usize slack_bytes = static_cast<usize>(data_end - (user_ptr + size));

        for (usize i = 0u; i < lead_bytes; ++i) {
            commit_base[i] = detail::memdiag::canary_byte(user_ptr, i ^ 0x33CCu);
        }
        mem_set(user_ptr, detail::memdiag::kInitPoisonByte, size);
        for (usize i = 0u; i < slack_bytes; ++i) {
            user_ptr[size + i] = detail::memdiag::canary_byte(user_ptr, i);
        }

        const u64 id = next_id.fetch_add(1ULL, MemoryOrder::Relaxed) + 1ULL;
        const u64 trap_id = detail::memdiag::global_state().break_alloc_id.load(MemoryOrder::Relaxed);
        if (trap_id != 0ULL && id == trap_id) [[unlikely]] {
            detail::memdiag::debug_trap();
        }

        StackTrace tr{};
        if (capture_stacks) tr = capture_stack_trace(stack_skip);

        {
            LockGuard<Mutex> lk(mu);
            usize slot_idx = 0u;
            if (!acquire_slot_index(slot_idx)) [[unlikely]] {
                detail::memdiag::os_release_guard_region(region, total_region);
                return nullptr;
            }
            if (!ptr_index.insert(user_ptr, slot_idx)) [[unlikely]] {
                ++slots_used;
                release_slot_index_locked(slot_idx);
                detail::memdiag::os_release_guard_region(region, total_region);
                return nullptr;
            }
            RegionSlot& s = slots[slot_idx];
            s.region_base = region;
            s.region_bytes = total_region;
            s.commit_base = commit_base;
            s.commit_bytes = commit_bytes;
            s.user_ptr = user_ptr;
            s.user_size = size;
            s.user_align = align;
            s.slack_bytes = slack_bytes;
            s.alloc_id = id;
            s.tag_id = cur_tag;
            s.tag_loc = cur_loc;
            s.alloc_trace = tr;
            s.free_trace = StackTrace{};
            s.next_free = kInvalidIndex;
            s.quarantined = false;
            s.occupied = true;
            ++slots_used;
        }

        live_bytes.fetch_add(static_cast<u64>(size), MemoryOrder::Relaxed);
        live_blocks.fetch_add(1ULL, MemoryOrder::Relaxed);
        total_allocs.fetch_add(1ULL, MemoryOrder::Relaxed);
        if (count_in_global_telemetry && count_heap_telemetry) {
            detail::memdiag::record_telemetry_alloc(size);
            if (charge_tag_now) {
                detail::memdiag::charge_tag_alloc(cur_tag, cur_loc, user_ptr, size);
            }
        }
        return user_ptr;
    }

    static void* alloc_cb(void* ctx, usize size, usize align) noexcept {
        return static_cast<Impl*>(ctx)->alloc_impl(
            size,
            align,
            detail::memdiag::t_active_tag_id,
            detail::memdiag::t_active_tag_loc,
            true,
            2u,
            true,
            true);
    }

    void free_impl(
        void* ptr,
        usize size,
        usize align,
        bool discharge_tag_now,
        u32 stack_skip,
        bool count_heap_telemetry = true
    ) noexcept {
        if (!ptr) return;
        detail::memdiag::ReentrancyGuard guard;

        StackTrace cur_trace{};
        if (capture_stacks) cur_trace = capture_stack_trace(stack_skip);

        LockGuard<Mutex> lk(mu);
        usize idx = 0u;
        RegionSlot* s = find_by_user_ptr(ptr, idx);
        if (!s) {
            if (const detail::memdiag::EvictedHistoryEntry* hist = find_in_history_locked(ptr)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::DoubleFree;
                v.address = ptr;
                v.expected_size = hist->user_size;
                v.actual_size = size;
                v.expected_align = hist->user_align;
                v.actual_align = align;
                v.alloc_id = hist->alloc_id;
                v.thread_id = thread_id();
                v.tag_id = hist->tag_id;
                v.tag_loc = hist->tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = hist->alloc_trace;
                v.free_trace = hist->free_trace;
                detail::memdiag::dispatch_violation(v, true);
                return;
            }
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = ptr;
            v.actual_size = size;
            v.actual_align = align;
            v.thread_id = thread_id();
            v.current_trace = cur_trace;
            detail::memdiag::dispatch_violation(v, true);
            return;
        }
        if (s->quarantined) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::DoubleFree;
            v.address = ptr;
            v.expected_size = s->user_size;
            v.actual_size = size;
            v.expected_align = s->user_align;
            v.actual_align = align;
            v.alloc_id = s->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = s->tag_id;
            v.tag_loc = s->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s->alloc_trace;
            v.free_trace = s->free_trace;
            detail::memdiag::dispatch_violation(v, true);
            return;
        }
        if (s->user_size != size) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::SizeMismatch;
            v.address = ptr;
            v.expected_size = s->user_size;
            v.actual_size = size;
            v.expected_align = s->user_align;
            v.actual_align = align;
            v.alloc_id = s->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = s->tag_id;
            v.tag_loc = s->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s->alloc_trace;
            detail::memdiag::dispatch_violation(v, true);
        }
        if (s->user_align != align) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::AlignMismatch;
            v.address = ptr;
            v.expected_size = s->user_size;
            v.actual_size = size;
            v.expected_align = s->user_align;
            v.actual_align = align;
            v.alloc_id = s->alloc_id;
            v.thread_id = thread_id();
            v.tag_id = s->tag_id;
            v.tag_loc = s->tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s->alloc_trace;
            detail::memdiag::dispatch_violation(v, true);
        }

        const usize lead_bytes = static_cast<usize>(s->user_ptr - s->commit_base);
        for (usize i = 0u; i < lead_bytes; ++i) {
            if (s->commit_base[i] != detail::memdiag::canary_byte(s->user_ptr, i ^ 0x33CCu)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::BufferUnderflow;
                v.address = ptr;
                v.expected_size = s->user_size;
                v.expected_align = s->user_align;
                v.fault_offset = -static_cast<isize>(lead_bytes - i);
                v.alloc_id = s->alloc_id;
                v.thread_id = thread_id();
                v.tag_id = s->tag_id;
                v.tag_loc = s->tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = s->alloc_trace;
                detail::memdiag::dispatch_violation(v, true);
                break;
            }
        }
        for (usize i = 0u; i < s->slack_bytes; ++i) {
            if (s->user_ptr[s->user_size + i] != detail::memdiag::canary_byte(s->user_ptr, i)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::BufferOverflow;
                v.address = ptr;
                v.expected_size = s->user_size;
                v.expected_align = s->user_align;
                v.fault_offset = static_cast<isize>(s->user_size + i);
                v.alloc_id = s->alloc_id;
                v.thread_id = thread_id();
                v.tag_id = s->tag_id;
                v.tag_loc = s->tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = s->alloc_trace;
                detail::memdiag::dispatch_violation(v, true);
                break;
            }
        }

        const usize freed_sz = s->user_size;
        const MemoryTagId freed_tag = s->tag_id;
        live_bytes.fetch_sub(static_cast<u64>(freed_sz), MemoryOrder::Relaxed);
        live_blocks.fetch_sub(1ULL, MemoryOrder::Relaxed);
        total_frees.fetch_add(1ULL, MemoryOrder::Relaxed);
        if (count_in_global_telemetry && count_heap_telemetry) {
            detail::memdiag::record_telemetry_free(freed_sz);
            if (discharge_tag_now) {
                detail::memdiag::charge_tag_free(freed_tag, freed_sz);
            }
        }

        if (quarantine_max == 0u || !quarantine_fifo) {
            s->free_trace = cur_trace;
            record_evicted_history_locked(*s);
            ptr_index.erase(s->user_ptr);
            detail::memdiag::os_release_guard_region(s->region_base, s->region_bytes);
            release_slot_index_locked(idx);
            return;
        }

        detail::memdiag::os_decommit_guard_pages(s->commit_base, s->commit_bytes);
        s->quarantined = true;
        s->free_trace = cur_trace;

        if (quarantine_count == quarantine_max) {
            const usize evict_idx = quarantine_fifo[quarantine_head];
            quarantine_head = (quarantine_head + 1u) % quarantine_max;
            --quarantine_count;
            RegionSlot& ev = slots[evict_idx];
            if (ev.occupied) {
                record_evicted_history_locked(ev);
                ptr_index.erase(ev.user_ptr);
                if (ev.region_base) {
                    detail::memdiag::os_release_guard_region(ev.region_base, ev.region_bytes);
                }
                release_slot_index_locked(evict_idx);
            }
        }

        const usize q_tail = (quarantine_head + quarantine_count) % quarantine_max;
        quarantine_fifo[q_tail] = idx;
        ++quarantine_count;
    }

    static void free_cb(void* ctx, void* ptr, usize size, usize align) noexcept {
        static_cast<Impl*>(ctx)->free_impl(ptr, size, align, true, 2u);
    }

    static void* realloc_cb(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept {
        if (!ptr) return alloc_cb(ctx, new_size, align);
        if (new_size == 0u) {
            free_cb(ctx, ptr, old_size, align);
            return nullptr;
        }
        auto* self = static_cast<Impl*>(ctx);
        usize old_user_size = old_size;
        usize copy_n = min(old_size, new_size);
        MemoryTagId old_tag = kUntaggedMemoryTag;
        SourceLoc old_loc{};
        {
            detail::memdiag::ReentrancyGuard guard;
            LockGuard<Mutex> lk(self->mu);
            usize idx = 0u;
            RegionSlot* s = self->find_by_user_ptr(ptr, idx);
            if (!s || s->quarantined) {
                MemoryViolation v{};
                const detail::memdiag::EvictedHistoryEntry* hist =
                    s ? nullptr : self->find_in_history_locked(ptr);
                v.kind = (s || hist) ? MemoryViolationKind::DoubleFree : MemoryViolationKind::InvalidFree;
                v.address = ptr;
                v.actual_size = old_size;
                v.actual_align = align;
                v.thread_id = thread_id();
                if (self->capture_stacks) v.current_trace = capture_stack_trace(1u);
                if (s) {
                    v.alloc_id = s->alloc_id;
                    v.tag_id = s->tag_id;
                    v.tag_loc = s->tag_loc;
                    v.alloc_trace = s->alloc_trace;
                    v.free_trace = s->free_trace;
                } else if (hist) {
                    v.alloc_id = hist->alloc_id;
                    v.tag_id = hist->tag_id;
                    v.tag_loc = hist->tag_loc;
                    v.alloc_trace = hist->alloc_trace;
                    v.free_trace = hist->free_trace;
                }
                detail::memdiag::dispatch_violation(v, true);
                return nullptr;
            }
            old_user_size = s->user_size;
            copy_n = min(old_user_size, new_size);
            old_tag = s->tag_id;
            old_loc = s->tag_loc;
        }

        const MemoryTagId active_tag = detail::memdiag::t_active_tag_id;
        const MemoryTagId eff_tag = (active_tag != kUntaggedMemoryTag) ? active_tag : old_tag;
        const SourceLoc eff_loc = (active_tag != kUntaggedMemoryTag) ? detail::memdiag::t_active_tag_loc : old_loc;

        void* np = self->alloc_impl(new_size, align, eff_tag, eff_loc, false, 2u);
        if (!np) return nullptr;
        if (copy_n > 0u) mem_copy(np, ptr, copy_n);
        self->free_impl(ptr, old_size, align, false, 2u);
        if (self->count_in_global_telemetry) {
            detail::memdiag::charge_tag_free(old_tag, old_user_size);
            detail::memdiag::charge_tag_alloc(eff_tag, eff_loc, np, new_size);
        }
        return np;
    }
};

GuardPageAllocator::GuardPageAllocator(usize max_quarantine_slots, bool capture_callstacks) noexcept {
    detail::memdiag::ReentrancyGuard guard;
    void* mem = system_allocator()->try_alloc_bytes(sizeof(Impl), alignof(Impl));
    if (mem) {
        m_impl = ::new (mem) Impl(max_quarantine_slots, capture_callstacks, false);
    }
    m_alloc.alloc = &Impl::alloc_cb;
    m_alloc.realloc = &Impl::realloc_cb;
    m_alloc.free = &Impl::free_cb;
    m_alloc.ctx = m_impl;
}

GuardPageAllocator::~GuardPageAllocator() noexcept {
    if (m_impl) {
        detail::memdiag::ReentrancyGuard guard;
        m_impl->~Impl();
        system_allocator()->free_bytes(m_impl, sizeof(Impl), alignof(Impl));
        m_impl = nullptr;
    }
}

u64 GuardPageAllocator::live_bytes() const noexcept {
    return m_impl ? m_impl->live_bytes.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 GuardPageAllocator::live_blocks() const noexcept {
    return m_impl ? m_impl->live_blocks.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 GuardPageAllocator::total_allocs() const noexcept {
    return m_impl ? m_impl->total_allocs.load(MemoryOrder::Relaxed) : 0ULL;
}
u64 GuardPageAllocator::total_frees() const noexcept {
    return m_impl ? m_impl->total_frees.load(MemoryOrder::Relaxed) : 0ULL;
}
bool GuardPageAllocator::diagnose_fault(const void* fault_addr, MemoryViolation& out_v) const noexcept {
    return m_impl ? m_impl->diagnose_fault_impl(fault_addr, out_v) : false;
}

// ============================================================================
// 6. Production GWP-ASan Sampled Guard Pool & Telemetry Allocators
// ============================================================================

namespace detail::memdiag {

class SampledGwpPool {
public:
    static constexpr usize kDataPagesPerSlot = 4u;
    static constexpr u32 kHardMaxSlots = 256u;

    struct SlotMeta {
        u8* commit_base = nullptr;
        usize commit_bytes = 0;
        u8* user_ptr = nullptr;
        usize user_size = 0;
        usize user_align = 0;
        usize slack_bytes = 0;
        u64 alloc_id = 0;
        MemoryTagId tag_id = kUntaggedMemoryTag;
        SourceLoc tag_loc{};
        StackTrace alloc_trace{};
        StackTrace free_trace{};
        bool live = false;
        bool ever_used = false;
    };

    SampledGwpPool() noexcept {
        m_alloc.alloc = &SampledGwpPool::alloc_cb;
        m_alloc.realloc = &SampledGwpPool::realloc_cb;
        m_alloc.free = &SampledGwpPool::free_cb;
        m_alloc.ctx = this;
    }

    void configure(u32 rate, u32 max_slots, bool stacks) noexcept {
        ReentrancyGuard guard;
        LockGuard<Mutex> lk(m_mu);
        m_sample_rate.store((rate > 0u) ? rate : 1u, MemoryOrder::Relaxed);
        m_capture_stacks.store(stacks, MemoryOrder::Relaxed);
        if (m_pool_base.load(MemoryOrder::Relaxed) != nullptr) return;

        const u32 slots = min<u32>(max<u32>(max_slots, 4u), kHardMaxSlots);
        m_page_size = max<usize>(sys_page_size(), 4096u);
        m_slot_data_bytes = kDataPagesPerSlot * m_page_size;
        m_slot_stride = m_slot_data_bytes + m_page_size;
        const usize total_bytes = m_page_size + static_cast<usize>(slots) * m_slot_stride;

        u8* base = os_reserve_guard_region(total_bytes);
        if (!base) return;

        m_pool_bytes = total_bytes;
        m_num_slots = slots;
        m_free_head = 0u;
        m_free_count = slots;
        for (u32 i = 0u; i < slots; ++i) {
            m_free_ring[i] = i;
        }
        m_pool_base.store(base, MemoryOrder::Release);
        register_fault_inspector(this, &SampledGwpPool::diagnose_static);
    }

    [[nodiscard]] Allocator* allocator() noexcept { return &m_alloc; }

    [[nodiscard]] bool owns_pointer(const void* p) const noexcept {
        u8* base = m_pool_base.load(MemoryOrder::Acquire);
        if (!base || !p) return false;
        const usize off = reinterpret_cast<usize>(p) - reinterpret_cast<usize>(base);
        return off < m_pool_bytes;
    }

    [[nodiscard]] bool handle_if_not_live_inner_ptr(void* inner_ptr) noexcept {
        u8* base_ptr = m_pool_base.load(MemoryOrder::Acquire);
        if (!base_ptr || !inner_ptr) return false;
        const usize base = reinterpret_cast<usize>(base_ptr);
        const usize addr = reinterpret_cast<usize>(inner_ptr);
        if (addr >= base + m_pool_bytes) return false;

        ReentrancyGuard guard;
        StackTrace cur_trace{};
        if (m_capture_stacks.load(MemoryOrder::Relaxed)) cur_trace = capture_stack_trace(2u);

        if (addr < base + m_page_size) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = inner_ptr;
            v.thread_id = thread_id();
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return true;
        }
        const usize slot_idx = (addr - (base + m_page_size)) / m_slot_stride;
        UniqueLock<Mutex> lk(m_mu);
        if (slot_idx >= m_num_slots || !m_slots[slot_idx].ever_used) {
            lk.unlock();
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = inner_ptr;
            v.thread_id = thread_id();
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return true;
        }
        const SlotMeta s = m_slots[slot_idx];
        lk.unlock();
        if (!s.live) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::DoubleFree;
            v.address = inner_ptr;
            v.expected_size = s.user_size;
            v.expected_align = s.user_align;
            v.alloc_id = s.alloc_id;
            v.thread_id = thread_id();
            v.tag_id = s.tag_id;
            v.tag_loc = s.tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s.alloc_trace;
            v.free_trace = s.free_trace;
            dispatch_violation(v, true);
            return true;
        }
        const usize u_begin = reinterpret_cast<usize>(s.user_ptr);
        if (addr < u_begin || addr > u_begin + s.user_size) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = inner_ptr;
            v.thread_id = thread_id();
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return true;
        }
        return false;
    }

private:
    static bool diagnose_static(const void* ctx, const void* fault_addr, MemoryViolation& out_v) noexcept {
        const auto* self = static_cast<const SampledGwpPool*>(ctx);
        u8* base_ptr = self->m_pool_base.load(MemoryOrder::Acquire);
        if (!base_ptr || !fault_addr) return false;
        const usize base = reinterpret_cast<usize>(base_ptr);
        const usize f = reinterpret_cast<usize>(fault_addr);
        if ((f - base) >= self->m_pool_bytes) return false;

        UniqueLock<Mutex> lk(self->m_mu, kTryToLock);
        if (!lk.owns_lock()) return false;

        usize slot_idx = 0u;
        if (f >= base + self->m_page_size) {
            slot_idx = (f - (base + self->m_page_size)) / self->m_slot_stride;
            if (slot_idx >= self->m_num_slots) slot_idx = self->m_num_slots - 1u;
        }
        // If fault hit the leading guard page right before slot `slot_idx + 1`, prefer that slot if used.
        const SlotMeta* s = &self->m_slots[slot_idx];
        if (!s->ever_used && (slot_idx + 1u) < self->m_num_slots && self->m_slots[slot_idx + 1u].ever_used) {
            s = &self->m_slots[slot_idx + 1u];
        }
        out_v = MemoryViolation{};
        out_v.kind = MemoryViolationKind::GuardPageFault;
        out_v.address = fault_addr;
        if (s->ever_used) {
            out_v.expected_size = s->user_size;
            out_v.expected_align = s->user_align;
            out_v.fault_offset =
                static_cast<isize>(f) - static_cast<isize>(reinterpret_cast<usize>(s->user_ptr));
            out_v.alloc_id = s->alloc_id;
            out_v.tag_id = s->tag_id;
            out_v.tag_loc = s->tag_loc;
            out_v.alloc_trace = s->alloc_trace;
            if (!s->live) out_v.free_trace = s->free_trace;
        }
        return true;
    }

    [[nodiscard]] void* try_alloc_sampled(
        usize size,
        usize align,
        MemoryTagId cur_tag,
        const SourceLoc& cur_loc,
        bool charge_tag_now
    ) noexcept {
        ReentrancyGuard guard;
        const usize eff_align = (align != 0u && (align & (align - 1u)) == 0u) ? align : kDefaultAlign;
        u8* base_ptr = m_pool_base.load(MemoryOrder::Acquire);
        if (!base_ptr || eff_align > m_page_size || size > m_slot_data_bytes) {
            return nullptr;
        }

        u32 slot_idx = 0u;
        {
            LockGuard<Mutex> lk(m_mu);
            if (m_free_count == 0u) return nullptr;
            slot_idx = m_free_ring[m_free_head];
            m_free_head = (m_free_head + 1u) % m_num_slots;
            --m_free_count;
        }

        u8* slot_data_begin = base_ptr + m_page_size + static_cast<usize>(slot_idx) * m_slot_stride;
        u8* slot_data_end = slot_data_begin + m_slot_data_bytes;
        const usize end_addr = reinterpret_cast<usize>(slot_data_end);
        const usize user_addr = (end_addr - size) & ~(eff_align - 1u);
        if (user_addr < reinterpret_cast<usize>(slot_data_begin)) {
            LockGuard<Mutex> lk(m_mu);
            m_free_ring[(m_free_head + m_free_count) % m_num_slots] = slot_idx;
            ++m_free_count;
            return nullptr;
        }

        u8* commit_base = reinterpret_cast<u8*>(user_addr & ~(m_page_size - 1u));
        const usize commit_bytes = end_addr - reinterpret_cast<usize>(commit_base);
        if (!os_commit_guard_pages(commit_base, commit_bytes)) {
            LockGuard<Mutex> lk(m_mu);
            m_free_ring[(m_free_head + m_free_count) % m_num_slots] = slot_idx;
            ++m_free_count;
            return nullptr;
        }

        u8* user_ptr = reinterpret_cast<u8*>(user_addr);
        const usize lead = static_cast<usize>(user_ptr - commit_base);
        const usize slack = static_cast<usize>(slot_data_end - (user_ptr + size));
        for (usize i = 0u; i < lead; ++i) {
            commit_base[i] = canary_byte(user_ptr, i ^ 0x7711u);
        }
        mem_set(user_ptr, kInitPoisonByte, size);
        for (usize i = 0u; i < slack; ++i) {
            user_ptr[size + i] = canary_byte(user_ptr, i);
        }

        const u64 id = m_next_id.fetch_add(1ULL, MemoryOrder::Relaxed) + 1ULL;
        StackTrace tr{};
        if (m_capture_stacks.load(MemoryOrder::Relaxed)) tr = capture_stack_trace(2u);

        {
            LockGuard<Mutex> lk(m_mu);
            SlotMeta& s = m_slots[slot_idx];
            s.commit_base = commit_base;
            s.commit_bytes = commit_bytes;
            s.user_ptr = user_ptr;
            s.user_size = size;
            s.user_align = align;
            s.slack_bytes = slack;
            s.alloc_id = id;
            s.tag_id = cur_tag;
            s.tag_loc = cur_loc;
            s.alloc_trace = tr;
            s.free_trace = StackTrace{};
            s.live = true;
            s.ever_used = true;
        }
        if (charge_tag_now) {
            charge_tag_alloc(cur_tag, cur_loc, user_ptr, size);
        }
        return user_ptr;
    }

    void free_sampled(void* ptr, usize size, usize align, bool discharge_tag_now) noexcept {
        ReentrancyGuard guard;
        StackTrace cur_trace{};
        if (m_capture_stacks.load(MemoryOrder::Relaxed)) cur_trace = capture_stack_trace(2u);

        const usize base = reinterpret_cast<usize>(m_pool_base.load(MemoryOrder::Acquire));
        const usize addr = reinterpret_cast<usize>(ptr);
        if (addr < base + m_page_size) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = ptr;
            v.actual_size = size;
            v.actual_align = align;
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return;
        }
        const usize rel = addr - (base + m_page_size);
        const usize slot_idx = rel / m_slot_stride;

        LockGuard<Mutex> lk(m_mu);
        if (slot_idx >= m_num_slots) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = ptr;
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return;
        }

        SlotMeta& s = m_slots[slot_idx];
        if (!s.ever_used || s.user_ptr != ptr) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::InvalidFree;
            v.address = ptr;
            v.actual_size = size;
            v.actual_align = align;
            v.current_trace = cur_trace;
            dispatch_violation(v, true);
            return;
        }
        if (!s.live) {
            MemoryViolation v{};
            v.kind = MemoryViolationKind::DoubleFree;
            v.address = ptr;
            v.expected_size = s.user_size;
            v.actual_size = size;
            v.alloc_id = s.alloc_id;
            v.tag_id = s.tag_id;
            v.tag_loc = s.tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s.alloc_trace;
            v.free_trace = s.free_trace;
            dispatch_violation(v, true);
            return;
        }
        if (s.user_size != size || s.user_align != align) {
            MemoryViolation v{};
            v.kind = (s.user_size != size) ? MemoryViolationKind::SizeMismatch : MemoryViolationKind::AlignMismatch;
            v.address = ptr;
            v.expected_size = s.user_size;
            v.actual_size = size;
            v.expected_align = s.user_align;
            v.actual_align = align;
            v.alloc_id = s.alloc_id;
            v.tag_id = s.tag_id;
            v.tag_loc = s.tag_loc;
            v.current_trace = cur_trace;
            v.alloc_trace = s.alloc_trace;
            dispatch_violation(v, true);
        }

        for (usize i = 0u; i < s.slack_bytes; ++i) {
            if (s.user_ptr[s.user_size + i] != canary_byte(s.user_ptr, i)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::BufferOverflow;
                v.address = ptr;
                v.expected_size = s.user_size;
                v.fault_offset = static_cast<isize>(s.user_size + i);
                v.alloc_id = s.alloc_id;
                v.tag_id = s.tag_id;
                v.tag_loc = s.tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = s.alloc_trace;
                dispatch_violation(v, true);
                break;
            }
        }

        os_decommit_guard_pages(s.commit_base, s.commit_bytes);
        const MemoryTagId freed_tag = s.tag_id;
        const usize freed_sz = s.user_size;
        s.live = false;
        s.free_trace = cur_trace;
        m_free_ring[(m_free_head + m_free_count) % m_num_slots] = static_cast<u32>(slot_idx);
        ++m_free_count;
        if (discharge_tag_now) {
            charge_tag_free(freed_tag, freed_sz);
        }
    }

    static void* alloc_cb(void* ctx, usize size, usize align) noexcept {
        if (size == 0u) return nullptr;
        auto* self = static_cast<SampledGwpPool*>(ctx);

        if (--t_sample_countdown <= 0) [[unlikely]] {
            t_sample_countdown = static_cast<i32>(self->m_sample_rate.load(MemoryOrder::Relaxed));
            if (!t_in_diag && t_no_alloc_depth == 0u) {
                if (void* gp = self->try_alloc_sampled(size, align, t_active_tag_id, t_active_tag_loc, true)) {
                    record_telemetry_alloc(size);
                    return gp;
                }
            }
        }

        void* p = system_allocator()->try_alloc_bytes(size, align);
        if (p) record_telemetry_alloc(size);
        return p;
    }

    static void free_cb(void* ctx, void* ptr, usize size, usize align) noexcept {
        if (!ptr) return;
        auto* self = static_cast<SampledGwpPool*>(ctx);
        record_telemetry_free(size);
        if (!self->owns_pointer(ptr)) [[likely]] {
            system_allocator()->free_bytes(ptr, size, align);
            return;
        }
        self->free_sampled(ptr, size, align, true);
    }

    static void* realloc_cb(void* ctx, void* ptr, usize old_size, usize new_size, usize align) noexcept {
        if (!ptr) return alloc_cb(ctx, new_size, align);
        if (new_size == 0u) {
            free_cb(ctx, ptr, old_size, align);
            return nullptr;
        }
        auto* self = static_cast<SampledGwpPool*>(ctx);
        if (!self->owns_pointer(ptr)) [[likely]] {
            void* np = system_allocator()->try_realloc_bytes(ptr, old_size, new_size, align);
            if (np) {
                if (new_size > old_size) {
                    record_telemetry_alloc(new_size - old_size);
                    current_shard(global_state()).net_blocks.fetch_sub(1, MemoryOrder::Relaxed);
                } else if (old_size > new_size) {
                    record_telemetry_free(old_size - new_size);
                    current_shard(global_state()).net_blocks.fetch_add(1, MemoryOrder::Relaxed);
                }
            }
            return np;
        }

        // Validate live sampled slot and capture its inherited tag before touching `*ptr`.
        const usize base = reinterpret_cast<usize>(self->m_pool_base.load(MemoryOrder::Acquire));
        const usize addr = reinterpret_cast<usize>(ptr);
        usize old_user_size = old_size;
        usize copy_n = min(old_size, new_size);
        MemoryTagId old_tag = kUntaggedMemoryTag;
        SourceLoc old_loc{};
        {
            if (addr < base + self->m_page_size) {
                self->free_sampled(ptr, old_size, align, true);
                return nullptr;
            }
            const usize slot_idx = (addr - (base + self->m_page_size)) / self->m_slot_stride;
            UniqueLock<Mutex> lk(self->m_mu);
            if (slot_idx >= self->m_num_slots || !self->m_slots[slot_idx].ever_used ||
                self->m_slots[slot_idx].user_ptr != ptr || !self->m_slots[slot_idx].live) {
                lk.unlock();
                self->free_sampled(ptr, old_size, align, true);
                return nullptr;
            }
            const SlotMeta& s = self->m_slots[slot_idx];
            old_user_size = s.user_size;
            copy_n = min(old_user_size, new_size);
            old_tag = s.tag_id;
            old_loc = s.tag_loc;
        }

        const MemoryTagId eff_tag = (t_active_tag_id != kUntaggedMemoryTag) ? t_active_tag_id : old_tag;
        const SourceLoc eff_loc = (t_active_tag_id != kUntaggedMemoryTag) ? t_active_tag_loc : old_loc;

        void* np = nullptr;
        bool np_is_sampled = false;
        if (--t_sample_countdown <= 0) [[unlikely]] {
            t_sample_countdown = static_cast<i32>(self->m_sample_rate.load(MemoryOrder::Relaxed));
            if (!t_in_diag && t_no_alloc_depth == 0u) {
                np = self->try_alloc_sampled(new_size, align, eff_tag, eff_loc, false);
                if (np) np_is_sampled = true;
            }
        }
        if (!np) {
            if (!t_in_diag && t_no_alloc_depth > 0u) [[unlikely]] {
                ++t_no_alloc_violations;
                MemoryViolation v{};
                v.kind = MemoryViolationKind::NoAllocViolation;
                v.actual_size = new_size;
                v.actual_align = align;
                v.thread_id = thread_id();
                v.tag_id = eff_tag;
                v.tag_loc = eff_loc;
                v.current_trace = capture_stack_trace(1u);
                dispatch_violation(v, global_state().abort_on_no_alloc.load(MemoryOrder::Relaxed));
            }
            ReentrancyGuard guard;
            np = system_allocator()->try_alloc_bytes(new_size, align);
        }
        if (!np) return nullptr;

        record_telemetry_alloc(new_size);
        if (copy_n > 0u) {
            mem_copy(np, ptr, copy_n);
        }
        record_telemetry_free(old_size);
        self->free_sampled(ptr, old_size, align, false);

        charge_tag_free(old_tag, old_user_size);
        if (eff_tag != kUntaggedMemoryTag) {
            if (np_is_sampled) {
                charge_tag_alloc(eff_tag, eff_loc, np, new_size);
            } else {
                ReentrancyGuard guard;
                GlobalDiagState& st = global_state();
                RawTagShard& shard = raw_tag_shard_for(st, np);
                bool inserted = false;
                {
                    LockGuard<Mutex> lk(shard.mu);
                    inserted = shard.insert_locked(np, RawTagEntry{new_size, eff_tag, eff_loc});
                }
                if (inserted) {
                    st.raw_tagged_blocks.fetch_add(1ULL, MemoryOrder::Relaxed);
                    charge_tag_alloc(eff_tag, eff_loc, np, new_size);
                }
            }
        }
        return np;
    }

    Allocator m_alloc{};
    mutable Mutex m_mu{};
    Atomic<u8*> m_pool_base{nullptr};
    usize m_pool_bytes = 0u;
    usize m_page_size = 4096u;
    usize m_slot_data_bytes = 16384u;
    usize m_slot_stride = 20480u;
    u32 m_num_slots = 0u;
    Atomic<u32> m_sample_rate{2048u};
    Atomic<bool> m_capture_stacks{true};
    Atomic<u64> m_next_id{0ULL};
    SlotMeta m_slots[kHardMaxSlots]{};
    u32 m_free_ring[kHardMaxSlots]{};
    u32 m_free_head = 0u;
    u32 m_free_count = 0u;
};

inline void* telemetry_alloc_cb(void*, usize size, usize align) noexcept {
    void* p = system_allocator()->try_alloc_bytes(size, align);
    if (p) record_telemetry_alloc(size);
    return p;
}

inline void* telemetry_realloc_cb(void*, void* ptr, usize old_size, usize new_size, usize align) noexcept {
    if (!ptr) return telemetry_alloc_cb(nullptr, new_size, align);
    if (new_size == 0u) {
        if (ptr) {
            record_telemetry_free(old_size);
            system_allocator()->free_bytes(ptr, old_size, align);
        }
        return nullptr;
    }
    void* np = system_allocator()->try_realloc_bytes(ptr, old_size, new_size, align);
    if (np) {
        if (new_size > old_size) {
            record_telemetry_alloc(new_size - old_size);
            current_shard(global_state()).net_blocks.fetch_sub(1, MemoryOrder::Relaxed);
        } else if (old_size > new_size) {
            record_telemetry_free(old_size - new_size);
            current_shard(global_state()).net_blocks.fetch_add(1, MemoryOrder::Relaxed);
        }
    }
    return np;
}

inline void telemetry_free_cb(void*, void* ptr, usize size, usize align) noexcept {
    if (!ptr) return;
    record_telemetry_free(size);
    system_allocator()->free_bytes(ptr, size, align);
}

inline constinit Allocator g_telemetry_allocator{
    .alloc = &telemetry_alloc_cb,
    .realloc = &telemetry_realloc_cb,
    .free = &telemetry_free_cb,
    .ctx = nullptr,
};

[[nodiscard]] inline SampledGwpPool& global_sampled_pool() noexcept {
    alignas(SampledGwpPool) static u8 s_storage[sizeof(SampledGwpPool)];
    static SampledGwpPool* s_pool = ::new (static_cast<void*>(s_storage)) SampledGwpPool();
    return *s_pool;
}

} // namespace detail::memdiag

struct DebugAllocator::GlobalAccess {
    DebugAllocator::Impl impl;
    Allocator alloc{};

    GlobalAccess() noexcept : impl(system_allocator(), usize{4} * 1024u * 1024u, true, true) {
        alloc.alloc = &DebugAllocator::Impl::alloc_cb;
        alloc.realloc = &DebugAllocator::Impl::realloc_cb;
        alloc.free = &DebugAllocator::Impl::free_cb;
        alloc.ctx = &impl;
    }

    [[nodiscard]] static bool try_pool_put(Allocator* upstream, void* ptr, usize cap_bytes) noexcept {
        if (!upstream || upstream->alloc != &DebugAllocator::Impl::alloc_cb || !upstream->ctx) {
            return false;
        }
        detail::memdiag::ReentrancyGuard guard;
        auto* dbg = static_cast<DebugAllocator::Impl*>(upstream->ctx);
        StackTrace cur_trace{};
        if (dbg->capture_stacks.load(MemoryOrder::Relaxed)) {
            cur_trace = capture_stack_trace(3u);
        }
        MemoryTagId old_tag = kUntaggedMemoryTag;
        usize charged_sz = cap_bytes;
        {
            LockGuard<Mutex> lk(dbg->mu);
            if (detail::memdiag::BlockRecord* rec = dbg->table.find(ptr)) {
                const usize exp_req = (rec->logical_req_size > 0u) ? rec->logical_req_size : rec->user_size;
                MemoryViolationKind vkind = MemoryViolationKind::BufferOverflow;
                isize voff = 0;
                if (!DebugAllocator::Impl::verify_block_integrity(*rec, vkind, voff)) {
                    MemoryViolation v{};
                    v.kind = vkind;
                    v.address = ptr;
                    v.expected_size = exp_req;
                    v.expected_align = rec->user_align;
                    v.fault_offset = voff;
                    v.alloc_id = rec->alloc_id;
                    v.thread_id = thread_id();
                    v.tag_id = rec->tag_id;
                    v.tag_loc = rec->tag_loc;
                    v.current_trace = cur_trace;
                    v.alloc_trace = rec->alloc_trace;
                    detail::memdiag::dispatch_violation(v, true);
                }
                old_tag = rec->tag_id;
                charged_sz = exp_req;
                mem_set(ptr, detail::memdiag::kFreePoisonByte, min(cap_bytes, rec->user_size));
                rec->tag_id = kUntaggedMemoryTag;
                rec->tag_loc = SourceLoc{};
                rec->logical_req_size = rec->user_size;
                rec->in_caching_pool = true;
                rec->ignore_leak = true;
                rec->free_trace = cur_trace;
            } else {
                mem_set(ptr, detail::memdiag::kFreePoisonByte, cap_bytes);
            }
        }
        if (dbg->count_in_global_telemetry && old_tag != kUntaggedMemoryTag) {
            detail::memdiag::charge_tag_free(old_tag, charged_sz);
        }
        return true;
    }

    [[nodiscard]] static bool try_pool_take(
        Allocator* upstream,
        void* ptr,
        usize req_bytes,
        usize cap_bytes
    ) noexcept {
        if (!upstream || upstream->alloc != &DebugAllocator::Impl::alloc_cb || !upstream->ctx) {
            return false;
        }
        const MemoryTagId cur_tag = detail::memdiag::t_active_tag_id;
        const SourceLoc cur_loc = detail::memdiag::t_active_tag_loc;
        detail::memdiag::ReentrancyGuard guard;
        auto* dbg = static_cast<DebugAllocator::Impl*>(upstream->ctx);
        StackTrace cur_trace{};
        if (dbg->capture_stacks.load(MemoryOrder::Relaxed)) {
            cur_trace = capture_stack_trace(3u);
        }
        usize charged_req = req_bytes;
        {
            LockGuard<Mutex> lk(dbg->mu);
            if (detail::memdiag::BlockRecord* rec = dbg->table.find(ptr)) {
                auto* u_bytes = static_cast<u8*>(ptr);
                const usize check_cap = min(cap_bytes, rec->user_size);
                usize bad_off = 0u;
                if (detail::memdiag::find_corrupted_poison_byte(u_bytes, check_cap, bad_off)) {
                    MemoryViolation v{};
                    v.kind = MemoryViolationKind::WriteAfterFree;
                    v.address = ptr;
                    v.expected_size = rec->user_size;
                    v.expected_align = rec->user_align;
                    v.fault_offset = static_cast<isize>(bad_off);
                    v.alloc_id = rec->alloc_id;
                    v.thread_id = thread_id();
                    v.current_trace = cur_trace;
                    v.alloc_trace = rec->alloc_trace;
                    v.free_trace = rec->free_trace;
                    detail::memdiag::dispatch_violation(v, true);
                }
                const usize clamped_req = min(req_bytes, rec->user_size);
                mem_set(u_bytes, detail::memdiag::kInitPoisonByte, clamped_req);
                for (usize off = clamped_req; off < rec->user_size; ++off) {
                    u_bytes[off] = detail::memdiag::canary_byte(rec->user_ptr, detail::memdiag::kTailCanaryBytes + off);
                }
                rec->in_caching_pool = false;
                rec->logical_req_size = clamped_req;
                rec->tag_id = cur_tag;
                rec->tag_loc = cur_loc;
                rec->ignore_leak = (detail::memdiag::t_ignore_leaks_depth > 0u);
                if (dbg->capture_stacks.load(MemoryOrder::Relaxed)) {
                    rec->alloc_trace = cur_trace;
                }
                charged_req = clamped_req;
            } else {
                mem_set(ptr, detail::memdiag::kInitPoisonByte, req_bytes);
            }
        }
        if (dbg->count_in_global_telemetry && cur_tag != kUntaggedMemoryTag) {
            detail::memdiag::charge_tag_alloc(cur_tag, cur_loc, ptr, charged_req);
        }
        return true;
    }

    [[nodiscard]] static bool try_inplace_realloc(
        Allocator* upstream,
        void* ptr,
        usize old_req_bytes,
        usize new_req_bytes
    ) noexcept {
        if (!upstream || upstream->alloc != &DebugAllocator::Impl::alloc_cb || !upstream->ctx) {
            return false;
        }
        const MemoryTagId active_tag = detail::memdiag::t_active_tag_id;
        const SourceLoc active_loc = detail::memdiag::t_active_tag_loc;
        detail::memdiag::ReentrancyGuard guard;
        auto* dbg = static_cast<DebugAllocator::Impl*>(upstream->ctx);
        StackTrace cur_trace{};
        if (dbg->capture_stacks.load(MemoryOrder::Relaxed)) {
            cur_trace = capture_stack_trace(3u);
        }
        MemoryTagId old_tag = kUntaggedMemoryTag;
        MemoryTagId eff_tag = kUntaggedMemoryTag;
        SourceLoc eff_loc{};
        usize prev_charged = old_req_bytes;
        usize next_charged = new_req_bytes;
        {
            LockGuard<Mutex> lk(dbg->mu);
            if (detail::memdiag::BlockRecord* rec = dbg->table.find(ptr)) {
                const usize exp_req = (rec->logical_req_size > 0u) ? rec->logical_req_size : rec->user_size;
                MemoryViolationKind vkind = MemoryViolationKind::BufferOverflow;
                isize voff = 0;
                if (!DebugAllocator::Impl::verify_block_integrity(*rec, vkind, voff)) {
                    MemoryViolation v{};
                    v.kind = vkind;
                    v.address = ptr;
                    v.expected_size = exp_req;
                    v.expected_align = rec->user_align;
                    v.fault_offset = voff;
                    v.alloc_id = rec->alloc_id;
                    v.thread_id = thread_id();
                    v.tag_id = rec->tag_id;
                    v.tag_loc = rec->tag_loc;
                    v.current_trace = cur_trace;
                    v.alloc_trace = rec->alloc_trace;
                    detail::memdiag::dispatch_violation(v, true);
                }
                auto* u_bytes = static_cast<u8*>(ptr);
                prev_charged = exp_req;
                next_charged = min(new_req_bytes, rec->user_size);
                if (next_charged > prev_charged) {
                    mem_set(u_bytes + prev_charged, detail::memdiag::kInitPoisonByte, next_charged - prev_charged);
                } else if (next_charged < prev_charged) {
                    for (usize off = next_charged; off < prev_charged; ++off) {
                        u_bytes[off] =
                            detail::memdiag::canary_byte(rec->user_ptr, detail::memdiag::kTailCanaryBytes + off);
                    }
                }
                old_tag = rec->tag_id;
                eff_tag = (active_tag != kUntaggedMemoryTag) ? active_tag : old_tag;
                eff_loc = (active_tag != kUntaggedMemoryTag) ? active_loc : rec->tag_loc;
                rec->logical_req_size = next_charged;
                rec->tag_id = eff_tag;
                rec->tag_loc = eff_loc;
            }
        }
        if (dbg->count_in_global_telemetry) {
            detail::memdiag::charge_tag_free(old_tag, prev_charged);
            detail::memdiag::charge_tag_alloc(eff_tag, eff_loc, ptr, next_charged);
        }
        return true;
    }

    static void try_pool_evict(Allocator* upstream, void* ptr, usize cap_bytes) noexcept {
        if (!ptr || !upstream || upstream->alloc != &DebugAllocator::Impl::alloc_cb || !upstream->ctx) {
            return;
        }
        detail::memdiag::ReentrancyGuard guard;
        auto* dbg = static_cast<DebugAllocator::Impl*>(upstream->ctx);
        StackTrace cur_trace{};
        if (dbg->capture_stacks.load(MemoryOrder::Relaxed)) {
            cur_trace = capture_stack_trace(3u);
        }
        LockGuard<Mutex> lk(dbg->mu);
        if (detail::memdiag::BlockRecord* rec = dbg->table.find(ptr)) {
            const auto* u_bytes = static_cast<const u8*>(ptr);
            const usize check_cap = min(cap_bytes, rec->user_size);
            usize bad_off = 0u;
            if (detail::memdiag::find_corrupted_poison_byte(u_bytes, check_cap, bad_off)) {
                MemoryViolation v{};
                v.kind = MemoryViolationKind::WriteAfterFree;
                v.address = ptr;
                v.expected_size = rec->user_size;
                v.expected_align = rec->user_align;
                v.fault_offset = static_cast<isize>(bad_off);
                v.alloc_id = rec->alloc_id;
                v.thread_id = thread_id();
                v.current_trace = cur_trace;
                v.alloc_trace = rec->alloc_trace;
                v.free_trace = rec->free_trace;
                detail::memdiag::dispatch_violation(v, true);
            }
            rec->in_caching_pool = false;
        }
    }
};

struct GuardPageAllocator::GlobalAccess {
    GuardPageAllocator::Impl impl;
    Allocator alloc{};

    GlobalAccess() noexcept : impl(512u, true, true) {
        alloc.alloc = &GuardPageAllocator::Impl::alloc_cb;
        alloc.realloc = &GuardPageAllocator::Impl::realloc_cb;
        alloc.free = &GuardPageAllocator::Impl::free_cb;
        alloc.ctx = &impl;
    }
};

namespace detail::memdiag {

[[nodiscard]] inline DebugAllocator::GlobalAccess& global_full_verify() noexcept {
    alignas(DebugAllocator::GlobalAccess) static u8 s_storage[sizeof(DebugAllocator::GlobalAccess)];
    static DebugAllocator::GlobalAccess* s_inst =
        ::new (static_cast<void*>(s_storage)) DebugAllocator::GlobalAccess();
    return *s_inst;
}

[[nodiscard]] inline GuardPageAllocator::GlobalAccess& global_guard_page() noexcept {
    alignas(GuardPageAllocator::GlobalAccess) static u8 s_storage[sizeof(GuardPageAllocator::GlobalAccess)];
    static GuardPageAllocator::GlobalAccess* s_inst =
        ::new (static_cast<void*>(s_storage)) GuardPageAllocator::GlobalAccess();
    return *s_inst;
}

inline OnceFlag g_atexit_once;

inline void atexit_leak_report_hook() noexcept {
    if (!global_state().report_leaks_at_exit.load(MemoryOrder::Relaxed)) return;
    if (static_cast<MemoryDiagMode>(global_state().mode.load(MemoryOrder::Relaxed)) != MemoryDiagMode::FullVerify) {
        return;
    }
    keel::discard(report_memory_leaks([](StringRef chunk) noexcept { stderr_write(chunk); }, 0ULL));
    stderr_flush();
}

[[nodiscard]] inline bool ascii_ieq(StringRef a, StringRef b) noexcept {
    if (a.size() != b.size()) return false;
    for (usize i = 0u; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] inline bool read_small_env_var(
    const char* name_utf8,
    char (&out_buf)[32],
    StringRef& out_val
) noexcept {
    if (!name_utf8) {
        out_val = StringRef{};
        return false;
    }
#if defined(_WIN32)
    wchar_t wname[48]{};
    usize ni = 0u;
    while (ni < 47u && name_utf8[ni] != '\0') {
        wname[ni] = static_cast<wchar_t>(name_utf8[ni]);
        ++ni;
    }
    wname[ni] = L'\0';
    wchar_t wbuf[32]{};
    const DWORD wn = GetEnvironmentVariableW(wname, wbuf, 31u);
    if (wn > 0u && wn < 31u) {
        for (DWORD i = 0u; i < wn; ++i) {
            out_buf[i] = (wbuf[i] < 128u) ? static_cast<char>(wbuf[i]) : '?';
        }
        out_val = StringRef(out_buf, static_cast<usize>(wn));
        return true;
    }
#else
    if (const char* raw = std::getenv(name_utf8)) {
        out_val = StringRef(raw);
        return !out_val.empty();
    }
#endif
    out_val = StringRef{};
    return false;
}

inline void apply_env_diag_config(MemoryDiagConfig& cfg, MemoryDiagMode fallback) noexcept {
    cfg.mode = fallback;
    char buf[32]{};
    StringRef val{};
    if (read_small_env_var("KEEL_MEM_DIAG", buf, val)) {
        if (ascii_ieq(val, "0") || ascii_ieq(val, "off") || ascii_ieq(val, "none")) {
            cfg.mode = MemoryDiagMode::Off;
        } else if (ascii_ieq(val, "1") || ascii_ieq(val, "telemetry") || ascii_ieq(val, "stats")) {
            cfg.mode = MemoryDiagMode::Telemetry;
        } else if (ascii_ieq(val, "2") || ascii_ieq(val, "sampled") || ascii_ieq(val, "gwp")) {
            cfg.mode = MemoryDiagMode::Sampled;
        } else if (ascii_ieq(val, "3") || ascii_ieq(val, "full") || ascii_ieq(val, "verify") ||
                   ascii_ieq(val, "debug")) {
            cfg.mode = MemoryDiagMode::FullVerify;
        } else if (ascii_ieq(val, "full_fast") || ascii_ieq(val, "verify_fast")) {
            cfg.mode = MemoryDiagMode::FullVerify;
            cfg.capture_callstacks = false;
        } else if (ascii_ieq(val, "4") || ascii_ieq(val, "guard") || ascii_ieq(val, "guardpage")) {
            cfg.mode = MemoryDiagMode::GuardPage;
        }
    }

    char sbuf[32]{};
    StringRef sval{};
    if (read_small_env_var("KEEL_MEM_DIAG_STACKS", sbuf, sval)) {
        if (ascii_ieq(sval, "0") || ascii_ieq(sval, "false") || ascii_ieq(sval, "off")) {
            cfg.capture_callstacks = false;
        } else if (ascii_ieq(sval, "1") || ascii_ieq(sval, "true") || ascii_ieq(sval, "on")) {
            cfg.capture_callstacks = true;
        }
    }
}

[[nodiscard]] inline Allocator* allocator_for_mode(const MemoryDiagConfig& cfg) noexcept {
    switch (cfg.mode) {
    case MemoryDiagMode::Off:
        return system_allocator();
    case MemoryDiagMode::Telemetry:
        return &g_telemetry_allocator;
    case MemoryDiagMode::Sampled: {
        SampledGwpPool& pool = global_sampled_pool();
        pool.configure(cfg.sample_rate, cfg.sampled_max_slots, cfg.capture_callstacks);
        return pool.allocator();
    }
    case MemoryDiagMode::FullVerify: {
        DebugAllocator::GlobalAccess& fv = global_full_verify();
        fv.impl.quarantine_max_bytes.store(cfg.quarantine_max_bytes, MemoryOrder::Relaxed);
        fv.impl.capture_stacks.store(cfg.capture_callstacks, MemoryOrder::Relaxed);
        if (cfg.report_leaks_at_exit) {
            call_once(g_atexit_once, []() noexcept { keel::discard(std::atexit(&atexit_leak_report_hook)); });
        }
        return &fv.alloc;
    }
    case MemoryDiagMode::GuardPage: {
        GuardPageAllocator::GlobalAccess& gp = global_guard_page();
        gp.impl.capture_stacks = cfg.capture_callstacks;
        return &gp.alloc;
    }
    }
    return system_allocator();
}

} // namespace detail::memdiag

// ============================================================================
// Internal Hooks Called by memory.cpp & core.cpp
// ============================================================================

namespace detail {

[[nodiscard]] bool precheck_global_delete_quarantined(void* user_ptr) noexcept {
    if (!user_ptr) return false;
    memdiag::SampledGwpPool& sp = memdiag::global_sampled_pool();
    if (sp.owns_pointer(user_ptr)) {
        return sp.handle_if_not_live_inner_ptr(user_ptr);
    }
    GuardPageAllocator::GlobalAccess& gp = memdiag::global_guard_page();
    if (gp.impl.total_allocs.load(MemoryOrder::Relaxed) != 0ULL) {
        return gp.impl.handle_if_quarantined_inner_ptr(user_ptr);
    }
    return false;
}

void handle_corrupt_global_delete(
    void* user_ptr,
    void* est_raw_ptr,
    bool looks_poisoned_double_free,
    usize est_raw_size,
    usize eff_align
) noexcept {
    DebugAllocator::GlobalAccess& fv = memdiag::global_full_verify();
    if (default_allocator() == &fv.alloc) {
        fv.alloc.free_bytes(est_raw_ptr, est_raw_size, eff_align);
        return;
    }
    // Never pass an unverified or already-poisoned pointer to raw CRT `free` / `_aligned_free`.
    MemoryViolation v{};
    v.kind = looks_poisoned_double_free ? MemoryViolationKind::DoubleFree : MemoryViolationKind::InvalidFree;
    v.address = user_ptr;
    v.actual_size = est_raw_size;
    v.actual_align = eff_align;
    v.thread_id = thread_id();
    v.current_trace = capture_stack_trace(2u);
    memdiag::dispatch_violation(v, true);
}

[[nodiscard]] bool should_trap_no_alloc() noexcept {
    return !memdiag::t_in_diag && memdiag::t_no_alloc_depth > 0u;
}

void on_no_alloc_violation(usize size, usize align) noexcept {
    ++memdiag::t_no_alloc_violations;
    MemoryViolation v{};
    v.kind = MemoryViolationKind::NoAllocViolation;
    v.actual_size = size;
    v.actual_align = align;
    v.thread_id = thread_id();
    v.current_trace = capture_stack_trace(2u);
    memdiag::dispatch_violation(
        v, memdiag::global_state().abort_on_no_alloc.load(MemoryOrder::Relaxed));
}

[[nodiscard]] bool should_track_raw_tag_alloc() noexcept {
    return !memdiag::t_in_diag && memdiag::t_active_tag_id != kUntaggedMemoryTag;
}

void on_raw_tagged_alloc_ex(void* ptr, usize size, bool count_telemetry) noexcept {
    const MemoryTagId tid = memdiag::t_active_tag_id;
    const SourceLoc tloc = memdiag::t_active_tag_loc;
    if (!ptr || size == 0u || tid == kUntaggedMemoryTag) return;
    memdiag::ReentrancyGuard guard;
    memdiag::GlobalDiagState& st = memdiag::global_state();
    memdiag::RawTagShard& shard = memdiag::raw_tag_shard_for(st, ptr);
    bool inserted = false;
    {
        LockGuard<Mutex> lk(shard.mu);
        inserted = shard.insert_locked(ptr, memdiag::RawTagEntry{size, tid, tloc, count_telemetry});
    }
    if (inserted) {
        st.raw_tagged_blocks.fetch_add(1ULL, MemoryOrder::Relaxed);
        if (count_telemetry) {
            memdiag::record_telemetry_alloc(size);
        }
        memdiag::charge_tag_alloc(tid, tloc, ptr, size);
    }
}

void on_raw_tagged_alloc(void* ptr, usize size) noexcept {
    on_raw_tagged_alloc_ex(ptr, size, true);
}

[[nodiscard]] bool has_raw_tagged_blocks() noexcept {
    return !memdiag::t_in_diag &&
           memdiag::global_state().raw_tagged_blocks.load(MemoryOrder::Relaxed) != 0ULL;
}

void on_raw_tagged_free(void* ptr) noexcept {
    if (!ptr) return;
    memdiag::ReentrancyGuard guard;
    memdiag::GlobalDiagState& st = memdiag::global_state();
    memdiag::RawTagShard& shard = memdiag::raw_tag_shard_for(st, ptr);
    memdiag::RawTagEntry entry{};
    bool found = false;
    {
        LockGuard<Mutex> lk(shard.mu);
        found = shard.take_locked(ptr, entry);
    }
    if (found) {
        st.raw_tagged_blocks.fetch_sub(1ULL, MemoryOrder::Relaxed);
        if (entry.counted_telemetry) {
            memdiag::record_telemetry_free(entry.size);
        }
        memdiag::charge_tag_free(entry.tag_id, entry.size);
    }
}

void on_raw_tagged_realloc_ex(void* old_ptr, void* new_ptr, usize new_size, bool count_telemetry) noexcept {
    if (!new_ptr) return;
    const MemoryTagId active_tid = memdiag::t_active_tag_id;
    const SourceLoc active_loc = memdiag::t_active_tag_loc;
    memdiag::ReentrancyGuard guard;
    memdiag::GlobalDiagState& st = memdiag::global_state();

    memdiag::RawTagEntry old_entry{};
    bool had_old = false;
    if (old_ptr && st.raw_tagged_blocks.load(MemoryOrder::Relaxed) != 0ULL) {
        memdiag::RawTagShard& old_shard = memdiag::raw_tag_shard_for(st, old_ptr);
        LockGuard<Mutex> lk(old_shard.mu);
        had_old = old_shard.take_locked(old_ptr, old_entry);
    }
    if (had_old) {
        st.raw_tagged_blocks.fetch_sub(1ULL, MemoryOrder::Relaxed);
        if (old_entry.counted_telemetry) {
            memdiag::record_telemetry_free(old_entry.size);
        }
        memdiag::charge_tag_free(old_entry.tag_id, old_entry.size);
    }

    const MemoryTagId next_tid = (active_tid != kUntaggedMemoryTag) ? active_tid : old_entry.tag_id;
    const SourceLoc next_loc = (active_tid != kUntaggedMemoryTag) ? active_loc : old_entry.tag_loc;
    const bool next_tel = had_old ? old_entry.counted_telemetry : count_telemetry;
    if (next_tid != kUntaggedMemoryTag && new_size > 0u) {
        memdiag::RawTagShard& new_shard = memdiag::raw_tag_shard_for(st, new_ptr);
        bool inserted = false;
        {
            LockGuard<Mutex> lk(new_shard.mu);
            inserted = new_shard.insert_locked(new_ptr, memdiag::RawTagEntry{new_size, next_tid, next_loc, next_tel});
        }
        if (inserted) {
            st.raw_tagged_blocks.fetch_add(1ULL, MemoryOrder::Relaxed);
            if (next_tel) {
                memdiag::record_telemetry_alloc(new_size);
            }
            memdiag::charge_tag_alloc(next_tid, next_loc, new_ptr, new_size);
        }
    }
}

void on_raw_tagged_realloc(void* old_ptr, void* new_ptr, usize new_size) noexcept {
    on_raw_tagged_realloc_ex(old_ptr, new_ptr, new_size, true);
}

void on_arena_commit(usize delta_bytes) noexcept {
    if (delta_bytes == 0u) return;
    memdiag::GlobalDiagState& st = memdiag::global_state();
    const u64 cur =
        st.arena_committed_bytes.fetch_add(static_cast<u64>(delta_bytes), MemoryOrder::Relaxed) +
        static_cast<u64>(delta_bytes);
    memdiag::update_atomic_max(st.arena_peak_committed_bytes, cur);
}

void on_arena_decommit(usize released_bytes) noexcept {
    if (released_bytes == 0u) return;
    memdiag::global_state().arena_committed_bytes.fetch_sub(
        static_cast<u64>(released_bytes), MemoryOrder::Relaxed);
}

void on_arena_usage_delta(isize signed_delta_bytes) noexcept {
    if (signed_delta_bytes == 0) return;
    memdiag::GlobalDiagState& st = memdiag::global_state();
    if (signed_delta_bytes < 0) {
        // Snapshot the pre-rewind high-water mark so short-lived scratch bursts never escape `arena_peak_bytes`.
        memdiag::update_atomic_max(st.arena_peak_live_bytes, memdiag::sum_sharded_arena_live_bytes(st));
    }
    memdiag::TelemetryShard& sh = memdiag::current_shard(st);
    sh.arena_net_bytes.fetch_add(static_cast<i64>(signed_delta_bytes), MemoryOrder::Relaxed);
}

// ----------------------------------------------------------------------------
// Arena Deep Sanitizer Registry & Helpers (`FullVerify` & `GuardPage`)
// ----------------------------------------------------------------------------

constinit Atomic<u8> g_arena_fast_flags{0x80u};

namespace {

inline void refresh_arena_fast_flags(const memdiag::GlobalDiagState& st) noexcept {
    const u8 m = st.mode.load(MemoryOrder::Relaxed);
    const bool leak_active = st.leak_check_active_count.load(MemoryOrder::Relaxed) != 0u;
    u8 flags = 0u;
    if (m >= static_cast<u8>(MemoryDiagMode::Telemetry) || leak_active) {
        flags |= 0x10u; // kArenaFlagTelemetry
    }
    if (m >= static_cast<u8>(MemoryDiagMode::FullVerify)) {
        flags |= (m & 0x07u);
    } else if (leak_active) {
        flags |= static_cast<u8>(MemoryDiagMode::FullVerify);
    }
    g_arena_fast_flags.store(flags, MemoryOrder::Release);
}

struct RegisteredDiagArena {
    Arena* arena = nullptr;
    u64 owner_tid = 0;
};

struct DiagArenaRegistry {
    Mutex mu{};
    RegisteredDiagArena* items = nullptr;
    usize count = 0u;
    usize cap = 0u;
    Atomic<usize> active_count{0u};
};

[[nodiscard]] DiagArenaRegistry& diag_arena_registry() noexcept {
    alignas(DiagArenaRegistry) static u8 s_storage[sizeof(DiagArenaRegistry)];
    static DiagArenaRegistry* s_reg = ::new (static_cast<void*>(s_storage)) DiagArenaRegistry();
    return *s_reg;
}

struct DiagMetadataTlsCache {
    static constexpr usize kSmallBytes = 64u;
    static constexpr usize kLargeBytes = 512u;
    static constexpr usize kBucketAlign = 16u;
    static constexpr u32 kSmallCap = 128u;
    static constexpr u32 kLargeCap = 256u;

    void* small_head = nullptr;
    void* large_head = nullptr;
    u32 small_count = 0u;
    u32 large_count = 0u;

    ~DiagMetadataTlsCache() noexcept {
        memdiag::ReentrancyGuard guard;
        Allocator* sys = system_allocator();
        while (small_head) {
            void* next = nullptr;
            mem_copy(&next, small_head, sizeof(next));
            sys->free_bytes(small_head, kSmallBytes, kBucketAlign);
            small_head = next;
        }
        while (large_head) {
            void* next = nullptr;
            mem_copy(&next, large_head, sizeof(next));
            sys->free_bytes(large_head, kLargeBytes, kBucketAlign);
            large_head = next;
        }
        small_count = 0u;
        large_count = 0u;
    }
};

inline thread_local DiagMetadataTlsCache t_diag_meta_cache{};

} // namespace

[[nodiscard]] u8 bootstrap_arena_fast_flags() noexcept {
    keel::discard(default_allocator());
    refresh_arena_fast_flags(memdiag::global_state());
    return g_arena_fast_flags.load(MemoryOrder::Acquire);
}

[[nodiscard]] void* alloc_diag_metadata(usize bytes, usize align) noexcept {
    DiagMetadataTlsCache& cache = t_diag_meta_cache;
    if (bytes <= DiagMetadataTlsCache::kSmallBytes && align <= DiagMetadataTlsCache::kBucketAlign) {
        if (cache.small_head) {
            void* p = cache.small_head;
            void* next = nullptr;
            mem_copy(&next, p, sizeof(next));
            cache.small_head = next;
            --cache.small_count;
            return p;
        }
        memdiag::ReentrancyGuard guard;
        return system_allocator()->try_alloc_bytes(
            DiagMetadataTlsCache::kSmallBytes, DiagMetadataTlsCache::kBucketAlign);
    }
    if (bytes <= DiagMetadataTlsCache::kLargeBytes && align <= DiagMetadataTlsCache::kBucketAlign) {
        if (cache.large_head) {
            void* p = cache.large_head;
            void* next = nullptr;
            mem_copy(&next, p, sizeof(next));
            cache.large_head = next;
            --cache.large_count;
            return p;
        }
        memdiag::ReentrancyGuard guard;
        return system_allocator()->try_alloc_bytes(
            DiagMetadataTlsCache::kLargeBytes, DiagMetadataTlsCache::kBucketAlign);
    }
    memdiag::ReentrancyGuard guard;
    return system_allocator()->try_alloc_bytes(bytes, align);
}

void free_diag_metadata(void* ptr, usize bytes, usize align) noexcept {
    if (!ptr) return;
    DiagMetadataTlsCache& cache = t_diag_meta_cache;
    if (bytes <= DiagMetadataTlsCache::kSmallBytes && align <= DiagMetadataTlsCache::kBucketAlign &&
        cache.small_count < DiagMetadataTlsCache::kSmallCap) {
        mem_copy(ptr, &cache.small_head, sizeof(cache.small_head));
        cache.small_head = ptr;
        ++cache.small_count;
        return;
    }
    if (bytes > DiagMetadataTlsCache::kSmallBytes && bytes <= DiagMetadataTlsCache::kLargeBytes &&
        align <= DiagMetadataTlsCache::kBucketAlign && cache.large_count < DiagMetadataTlsCache::kLargeCap) {
        mem_copy(ptr, &cache.large_head, sizeof(cache.large_head));
        cache.large_head = ptr;
        ++cache.large_count;
        return;
    }
    memdiag::ReentrancyGuard guard;
    system_allocator()->free_bytes(ptr, bytes, align);
}

[[nodiscard]] u8 active_arena_diag_mode() noexcept {
    if (memdiag::t_in_diag) return 0u;
    const memdiag::GlobalDiagState& st = memdiag::global_state();
    const u8 m = st.mode.load(MemoryOrder::Relaxed);
    if (m >= static_cast<u8>(MemoryDiagMode::FullVerify)) {
        return m;
    }
    if (st.leak_check_active_count.load(MemoryOrder::Relaxed) != 0u) {
        return static_cast<u8>(MemoryDiagMode::FullVerify);
    }
    return 0u;
}

[[nodiscard]] u8 arena_canary_byte(const void* user_ptr, usize index) noexcept {
    return memdiag::canary_byte(user_ptr, index);
}

void arena_capture_alloc_context(
    u64& out_alloc_id,
    MemoryTagId& out_tag,
    SourceLoc& out_loc,
    StackTrace& out_trace
) noexcept {
    out_tag = memdiag::t_active_tag_id;
    out_loc = memdiag::t_active_tag_loc;
    memdiag::ReentrancyGuard guard;
    DebugAllocator::GlobalAccess& fv = memdiag::global_full_verify();
    out_alloc_id = fv.impl.next_id.fetch_add(1ULL, MemoryOrder::Relaxed) + 1ULL;
    const u64 trap_id = memdiag::global_state().break_alloc_id.load(MemoryOrder::Relaxed);
    if (trap_id != 0ULL && out_alloc_id == trap_id) [[unlikely]] {
        memdiag::debug_trap();
    }
    if (fv.impl.capture_stacks.load(MemoryOrder::Relaxed)) {
        out_trace = capture_stack_trace(2u);
    } else {
        out_trace.count = 0u;
    }
}

void arena_report_violation(
    MemoryViolationKind kind,
    const void* address,
    usize expected_size,
    usize actual_size,
    usize expected_align,
    usize actual_align,
    isize fault_offset,
    u64 alloc_id,
    MemoryTagId tag_id,
    const SourceLoc& tag_loc,
    const StackTrace& alloc_trace
) noexcept {
    if (memdiag::g_fatal_abort_in_progress.load(MemoryOrder::Relaxed)) return;
    memdiag::ReentrancyGuard guard;
    MemoryViolation v{};
    v.kind = kind;
    v.address = address;
    v.expected_size = expected_size;
    v.actual_size = actual_size;
    v.expected_align = expected_align;
    v.actual_align = actual_align;
    v.fault_offset = fault_offset;
    v.alloc_id = alloc_id;
    v.thread_id = thread_id();
    v.tag_id = tag_id;
    v.tag_loc = tag_loc;
    v.current_trace = capture_stack_trace(2u);
    v.alloc_trace = alloc_trace;
    memdiag::dispatch_violation(v, true);
}

[[nodiscard]] void* arena_guard_alloc(usize size, usize align, bool would_commit_or_spill) noexcept {
    GuardPageAllocator::GlobalAccess& gp = memdiag::global_guard_page();
    return gp.impl.alloc_impl(
        size,
        align,
        memdiag::t_active_tag_id,
        memdiag::t_active_tag_loc,
        false,
        3u,
        false,
        would_commit_or_spill);
}

void arena_guard_free(void* ptr, usize size, usize align) noexcept {
    if (!ptr) return;
    GuardPageAllocator::GlobalAccess& gp = memdiag::global_guard_page();
    gp.impl.free_impl(ptr, size, align, false, 3u, false);
}

void register_diag_arena(Arena* a) noexcept {
    if (!a) return;
    memdiag::ReentrancyGuard guard;
    DiagArenaRegistry& reg = diag_arena_registry();
    const u64 tid = thread_id();
    LockGuard<Mutex> lk(reg.mu);
    for (usize i = 0u; i < reg.count; ++i) {
        if (reg.items[i].arena == a) {
            reg.items[i].owner_tid = tid;
            return;
        }
    }
    if (reg.count == reg.cap) {
        const usize next_cap = (reg.cap == 0u) ? 32u : (reg.cap * 2u);
        auto* next_items = static_cast<RegisteredDiagArena*>(
            system_allocator()->try_alloc_bytes(next_cap * sizeof(RegisteredDiagArena), alignof(RegisteredDiagArena)));
        if (!next_items) return;
        if (reg.items) {
            mem_copy(next_items, reg.items, reg.count * sizeof(RegisteredDiagArena));
            system_allocator()->free_bytes(reg.items, reg.cap * sizeof(RegisteredDiagArena), alignof(RegisteredDiagArena));
        }
        reg.items = next_items;
        reg.cap = next_cap;
    }
    reg.items[reg.count++] = RegisteredDiagArena{a, tid};
    reg.active_count.store(reg.count, MemoryOrder::Relaxed);
}

void move_diag_arena(Arena* old_a, Arena* new_a) noexcept {
    if (!old_a || !new_a) return;
    memdiag::ReentrancyGuard guard;
    DiagArenaRegistry& reg = diag_arena_registry();
    const u64 tid = thread_id();
    LockGuard<Mutex> lk(reg.mu);
    for (usize i = 0u; i < reg.count; ++i) {
        if (reg.items[i].arena == old_a) {
            reg.items[i].arena = new_a;
            reg.items[i].owner_tid = tid;
            return;
        }
    }
}

void unregister_diag_arena(Arena* a) noexcept {
    if (!a) return;
    memdiag::ReentrancyGuard guard;
    DiagArenaRegistry& reg = diag_arena_registry();
    LockGuard<Mutex> lk(reg.mu);
    for (usize i = 0u; i < reg.count; ++i) {
        if (reg.items[i].arena == a) {
            reg.items[i] = reg.items[reg.count - 1u];
            --reg.count;
            reg.active_count.store(reg.count, MemoryOrder::Relaxed);
            return;
        }
    }
}

[[nodiscard]] bool validate_current_thread_arenas() noexcept {
    DiagArenaRegistry& reg = diag_arena_registry();
    if (reg.active_count.load(MemoryOrder::Relaxed) == 0u) return true;

    Arena* local_buf[64]{};
    usize local_n = 0u;
    const u64 my_tid = thread_id();
    {
        memdiag::ReentrancyGuard guard;
        LockGuard<Mutex> lk(reg.mu);
        for (usize i = 0u; i < reg.count && local_n < 64u; ++i) {
            if (reg.items[i].owner_tid == my_tid && reg.items[i].arena != nullptr) {
                local_buf[local_n++] = reg.items[i].arena;
            }
        }
    }
    bool ok = true;
    for (usize i = 0u; i < local_n; ++i) {
        if (!local_buf[i]->validate()) {
            ok = false;
        }
    }
    return ok;
}

// ----------------------------------------------------------------------------
// CachingAllocator Diagnostics Hooks
// ----------------------------------------------------------------------------

[[nodiscard]] bool should_bypass_default_caching_allocator() noexcept {
    const memdiag::GlobalDiagState& st = memdiag::global_state();
    if (st.mode.load(MemoryOrder::Relaxed) >= static_cast<u8>(MemoryDiagMode::FullVerify)) {
        return true;
    }
    return st.leak_check_active_count.load(MemoryOrder::Relaxed) != 0u;
}

void on_caching_alloc_attempt(usize bytes, usize align) noexcept {
    if (should_trap_no_alloc()) [[unlikely]] {
        on_no_alloc_violation(bytes, align);
    }
}

[[nodiscard]] u16 enter_allocator_metadata_scope() noexcept {
    const MemoryTagId prev = memdiag::t_active_tag_id;
    memdiag::t_active_tag_id = kUntaggedMemoryTag;
    ++memdiag::t_ignore_leaks_depth;
    return prev;
}

void leave_allocator_metadata_scope(u16 saved_tag_id) noexcept {
    memdiag::t_active_tag_id = saved_tag_id;
    if (memdiag::t_ignore_leaks_depth > 0u) {
        --memdiag::t_ignore_leaks_depth;
    }
}

void on_caching_pool_put(Allocator* upstream, void* ptr, usize req_bytes, usize cap_bytes, usize align) noexcept {
    if (!ptr) return;
    keel::unused(req_bytes, align);
    if (DebugAllocator::GlobalAccess::try_pool_put(upstream, ptr, cap_bytes)) {
        return;
    }
    if (has_raw_tagged_blocks()) {
        on_raw_tagged_free(ptr);
    }
}

void on_caching_pool_take(Allocator* upstream, void* ptr, usize req_bytes, usize cap_bytes, usize align) noexcept {
    if (!ptr) return;
    keel::unused(align);
    if (DebugAllocator::GlobalAccess::try_pool_take(upstream, ptr, req_bytes, cap_bytes)) {
        return;
    }
    if (should_track_raw_tag_alloc()) {
        on_raw_tagged_alloc_ex(ptr, req_bytes, false);
    }
}

void on_caching_pool_evict(Allocator* upstream, void* ptr, usize cap_bytes) noexcept {
    DebugAllocator::GlobalAccess::try_pool_evict(upstream, ptr, cap_bytes);
}

void on_caching_inplace_realloc(
    Allocator* upstream,
    void* ptr,
    usize old_req_bytes,
    usize new_req_bytes
) noexcept {
    if (DebugAllocator::GlobalAccess::try_inplace_realloc(upstream, ptr, old_req_bytes, new_req_bytes)) {
        return;
    }
    if (should_track_raw_tag_alloc() || has_raw_tagged_blocks()) {
        on_raw_tagged_realloc_ex(ptr, ptr, new_req_bytes, false);
    }
}

void on_caching_violation(
    u8 kind_code,
    const void* ptr,
    usize expected_sz,
    usize actual_sz,
    usize expected_al,
    usize actual_al
) noexcept {
    memdiag::ReentrancyGuard guard;
    MemoryViolation v{};
    v.kind = static_cast<MemoryViolationKind>(kind_code);
    v.address = ptr;
    v.expected_size = expected_sz;
    v.actual_size = actual_sz;
    v.expected_align = expected_al;
    v.actual_align = actual_al;
    v.thread_id = thread_id();
    v.current_trace = capture_stack_trace(2u);
    memdiag::dispatch_violation(v, true);
}

[[nodiscard]] bool try_route_diag_owned_free(void* ptr, usize bytes, usize align) noexcept {
    if (!ptr) return false;
    memdiag::SampledGwpPool& sp = memdiag::global_sampled_pool();
    if (sp.owns_pointer(ptr)) {
        sp.allocator()->free_bytes(ptr, bytes, align);
        return true;
    }
    DebugAllocator::GlobalAccess& fv = memdiag::global_full_verify();
    if (fv.impl.total_allocs.load(MemoryOrder::Relaxed) != 0ULL) {
        bool owned = false;
        {
            memdiag::ReentrancyGuard guard;
            LockGuard<Mutex> lk(fv.impl.mu);
            owned = (fv.impl.table.find(ptr) != nullptr) || (fv.impl.find_in_history(ptr) != nullptr);
        }
        if (owned) {
            fv.alloc.free_bytes(ptr, bytes, align);
            return true;
        }
    }
    GuardPageAllocator::GlobalAccess& gp = memdiag::global_guard_page();
    if (gp.impl.total_allocs.load(MemoryOrder::Relaxed) != 0ULL) {
        bool owned = false;
        {
            memdiag::ReentrancyGuard guard;
            LockGuard<Mutex> lk(gp.impl.mu);
            usize idx = 0u;
            owned = (gp.impl.find_by_user_ptr(ptr, idx) != nullptr) ||
                    (gp.impl.find_in_history_locked(ptr) != nullptr);
        }
        if (owned) {
            gp.alloc.free_bytes(ptr, bytes, align);
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool try_route_diag_owned_realloc(
    void* ptr,
    usize old_bytes,
    usize new_bytes,
    usize align,
    void*& out_new_ptr
) noexcept {
    if (!ptr) return false;
    memdiag::SampledGwpPool& sp = memdiag::global_sampled_pool();
    if (sp.owns_pointer(ptr)) {
        out_new_ptr = sp.allocator()->try_realloc_bytes(ptr, old_bytes, new_bytes, align);
        return true;
    }
    DebugAllocator::GlobalAccess& fv = memdiag::global_full_verify();
    if (fv.impl.total_allocs.load(MemoryOrder::Relaxed) != 0ULL) {
        bool owned = false;
        {
            memdiag::ReentrancyGuard guard;
            LockGuard<Mutex> lk(fv.impl.mu);
            owned = (fv.impl.table.find(ptr) != nullptr) || (fv.impl.find_in_history(ptr) != nullptr);
        }
        if (owned) {
            out_new_ptr = fv.alloc.try_realloc_bytes(ptr, old_bytes, new_bytes, align);
            return true;
        }
    }
    GuardPageAllocator::GlobalAccess& gp = memdiag::global_guard_page();
    if (gp.impl.total_allocs.load(MemoryOrder::Relaxed) != 0ULL) {
        bool owned = false;
        {
            memdiag::ReentrancyGuard guard;
            LockGuard<Mutex> lk(gp.impl.mu);
            usize idx = 0u;
            owned = (gp.impl.find_by_user_ptr(ptr, idx) != nullptr) ||
                    (gp.impl.find_in_history_locked(ptr) != nullptr);
        }
        if (owned) {
            out_new_ptr = gp.alloc.try_realloc_bytes(ptr, old_bytes, new_bytes, align);
            return true;
        }
    }
    return false;
}

[[nodiscard]] Allocator* bootstrap_default_allocator() noexcept {
    static OnceFlag s_boot_once;
    static Allocator* s_resolved = nullptr;
    call_once(s_boot_once, []() noexcept {
        constexpr auto kCompileDefault = static_cast<MemoryDiagMode>(KEEL_MEM_DIAG_DEFAULT_MODE);
        MemoryDiagConfig cfg{};
        memdiag::apply_env_diag_config(cfg, kCompileDefault);
        memdiag::GlobalDiagState& st = memdiag::global_state();
        st.mode.store(static_cast<u8>(cfg.mode), MemoryOrder::Release);
        st.report_leaks_at_exit.store(cfg.report_leaks_at_exit, MemoryOrder::Relaxed);
        st.abort_on_no_alloc.store(cfg.abort_on_no_alloc_violation, MemoryOrder::Relaxed);
        refresh_arena_fast_flags(st);
        s_resolved = memdiag::allocator_for_mode(cfg);
    });
    return s_resolved ? s_resolved : system_allocator();
}

} // namespace detail

// ============================================================================
// Public Global Controls & Scope Guards
// ============================================================================

void configure_memory_diagnostics(const MemoryDiagConfig& cfg) noexcept {
    keel::discard(default_allocator()); // ensure bootstrap ran first
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    st.mode.store(static_cast<u8>(cfg.mode), MemoryOrder::Release);
    st.report_leaks_at_exit.store(cfg.report_leaks_at_exit, MemoryOrder::Relaxed);
    st.abort_on_no_alloc.store(cfg.abort_on_no_alloc_violation, MemoryOrder::Relaxed);
    detail::refresh_arena_fast_flags(st);
    Allocator* target = detail::memdiag::allocator_for_mode(cfg);
    set_default_allocator(target);
}

MemoryDiagMode memory_diagnostics_mode() noexcept {
    keel::discard(default_allocator());
    return static_cast<MemoryDiagMode>(detail::memdiag::global_state().mode.load(MemoryOrder::Acquire));
}

MemoryStats memory_stats() noexcept {
    keel::discard(default_allocator());
    const detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    MemoryStats out{};

    i64 net_bytes = 0;
    i64 net_blocks = 0;
    u64 tot_allocs = 0;
    u64 tot_frees = 0;
    i64 arena_net = 0;
    for (usize i = 0u; i < detail::memdiag::kTelemetryShardCount; ++i) {
        net_bytes += st.shards[i].net_bytes.load(MemoryOrder::Relaxed);
        net_blocks += st.shards[i].net_blocks.load(MemoryOrder::Relaxed);
        tot_allocs += st.shards[i].total_allocs.load(MemoryOrder::Relaxed);
        tot_frees += st.shards[i].total_frees.load(MemoryOrder::Relaxed);
        arena_net += st.shards[i].arena_net_bytes.load(MemoryOrder::Relaxed);
    }

    out.heap_live_bytes = (net_bytes > 0) ? static_cast<u64>(net_bytes) : 0ULL;
    out.heap_peak_bytes = max(out.heap_live_bytes, st.observed_peak_bytes.load(MemoryOrder::Relaxed));
    out.heap_live_blocks = (net_blocks > 0) ? static_cast<u64>(net_blocks) : 0ULL;
    out.heap_total_allocs = tot_allocs;
    out.heap_total_frees = tot_frees;

    // Ensure global heap stats remain consistent (>= tagged totals) even when `MemoryTagScope` is used in `Off` mode.
    const u32 tag_n = st.tag_count.load(MemoryOrder::Acquire);
    if (tag_n > 1u) {
        u64 tagged_live = 0ULL;
        u64 tagged_max_peak = 0ULL;
        u64 tagged_blocks = 0ULL;
        u64 tagged_allocs = 0ULL;
        u64 tagged_frees = 0ULL;
        for (u32 i = 1u; i < tag_n; ++i) {
            const i64 lb = st.tags[i].live_bytes.load(MemoryOrder::Relaxed);
            const i64 lk = st.tags[i].live_blocks.load(MemoryOrder::Relaxed);
            if (lb > 0) tagged_live += static_cast<u64>(lb);
            if (lk > 0) tagged_blocks += static_cast<u64>(lk);
            tagged_max_peak = max(tagged_max_peak, st.tags[i].peak_bytes.load(MemoryOrder::Relaxed));
            tagged_allocs += st.tags[i].total_allocs.load(MemoryOrder::Relaxed);
            tagged_frees += st.tags[i].total_frees.load(MemoryOrder::Relaxed);
        }
        out.heap_live_bytes = max(out.heap_live_bytes, tagged_live);
        out.heap_peak_bytes = max(out.heap_peak_bytes, max(tagged_live, tagged_max_peak));
        out.heap_live_blocks = max(out.heap_live_blocks, tagged_blocks);
        out.heap_total_allocs = max(out.heap_total_allocs, tagged_allocs);
        out.heap_total_frees = max(out.heap_total_frees, tagged_frees);
    }

    out.arena_live_bytes = (arena_net > 0) ? static_cast<u64>(arena_net) : 0ULL;
    out.arena_peak_bytes = max(out.arena_live_bytes, st.arena_peak_live_bytes.load(MemoryOrder::Relaxed));
    out.arena_committed_bytes = st.arena_committed_bytes.load(MemoryOrder::Relaxed);
    out.arena_peak_committed_bytes = st.arena_peak_committed_bytes.load(MemoryOrder::Relaxed);
    out.violation_count = st.violation_count.load(MemoryOrder::Relaxed);
    return out;
}

void set_memory_violation_handler(MemoryViolationHandler handler, void* user_data) noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    st.violation_user_data.store(user_data, MemoryOrder::Release);
    st.violation_handler.store(handler, MemoryOrder::Release);
}

void set_break_on_alloc_id(u64 alloc_id) noexcept {
    detail::memdiag::global_state().break_alloc_id.store(alloc_id, MemoryOrder::Relaxed);
}

u64 break_on_alloc_id() noexcept {
    return detail::memdiag::global_state().break_alloc_id.load(MemoryOrder::Relaxed);
}

bool validate_heap() noexcept {
    DebugAllocator::GlobalAccess& fv = detail::memdiag::global_full_verify();
    detail::memdiag::ReentrancyGuard guard;
    StackTrace cur_trace{};
    if (fv.impl.capture_stacks.load(MemoryOrder::Relaxed)) {
        cur_trace = capture_stack_trace(1u);
    }
    bool all_ok = true;
    {
        LockGuard<Mutex> lk(fv.impl.mu);
        for (usize i = 0u; i < fv.impl.table.capacity(); ++i) {
            if (!fv.impl.table.slot_Occupied(i)) continue;
            const detail::memdiag::BlockRecord& rec = fv.impl.table.slot_value(i);
            MemoryViolationKind vkind = MemoryViolationKind::BufferOverflow;
            isize voff = 0;
            if (!DebugAllocator::Impl::verify_block_integrity(rec, vkind, voff)) {
                all_ok = false;
                MemoryViolation v{};
                v.kind = vkind;
                v.address = rec.user_ptr;
                v.expected_size = rec.user_size;
                v.expected_align = rec.user_align;
                v.fault_offset = voff;
                v.alloc_id = rec.alloc_id;
                v.thread_id = thread_id();
                v.tag_id = rec.tag_id;
                v.tag_loc = rec.tag_loc;
                v.current_trace = cur_trace;
                v.alloc_trace = rec.alloc_trace;
                v.free_trace = rec.free_trace;
                detail::memdiag::dispatch_violation(v, true);
            }
        }
    }
    if (!detail::validate_current_thread_arenas()) {
        all_ok = false;
    }
    return all_ok;
}

usize report_memory_leaks(FunctionRef<void(StringRef)> emit, u64 since_alloc_id) noexcept {
    DebugAllocator::GlobalAccess& fv = detail::memdiag::global_full_verify();
    detail::memdiag::ReentrancyGuard guard;
    LockGuard<Mutex> lk(fv.impl.mu);

    usize leak_blocks = 0u;
    u64 leak_bytes = 0ULL;
    for (usize i = 0u; i < fv.impl.table.capacity(); ++i) {
        if (!fv.impl.table.slot_Occupied(i)) continue;
        const detail::memdiag::BlockRecord& rec = fv.impl.table.slot_value(i);
        if (rec.is_quarantined || rec.ignore_leak || rec.alloc_id <= since_alloc_id) continue;
        ++leak_blocks;
        leak_bytes += static_cast<u64>(rec.user_size);
    }

    if (leak_blocks == 0u || !emit) {
        return leak_blocks;
    }

    detail::memdiag::emit_str(emit, "\n================ KEEL MEMORY LEAK REPORT ================\n");
    detail::memdiag::emit_str(emit, "  Leaked : ");
    detail::memdiag::emit_u64(emit, leak_bytes);
    detail::memdiag::emit_str(emit, " B across ");
    detail::memdiag::emit_u64(emit, static_cast<u64>(leak_blocks));
    detail::memdiag::emit_str(emit, " block(s)\n");

    usize shown = 0u;
    for (usize i = 0u; i < fv.impl.table.capacity(); ++i) {
        if (!fv.impl.table.slot_Occupied(i)) continue;
        const detail::memdiag::BlockRecord& rec = fv.impl.table.slot_value(i);
        if (rec.is_quarantined || rec.ignore_leak || rec.alloc_id <= since_alloc_id) continue;

        detail::memdiag::emit_str(emit, "\n  [LEAK] alloc_id=");
        detail::memdiag::emit_u64(emit, rec.alloc_id);
        detail::memdiag::emit_str(emit, ", ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(rec.user_size));
        detail::memdiag::emit_str(emit, " B (align ");
        detail::memdiag::emit_u64(emit, static_cast<u64>(rec.user_align));
        detail::memdiag::emit_str(emit, ") at ");
        detail::memdiag::emit_hex_ptr(emit, reinterpret_cast<usize>(rec.user_ptr), true);
        detail::memdiag::emit_str(emit, "\n");
        detail::memdiag::emit_tag_context(emit, rec.tag_id, rec.tag_loc);
        if (!rec.alloc_trace.empty()) {
            format_stack_trace(rec.alloc_trace.as_ref(), emit);
        }
        if (++shown >= 64u && shown < leak_blocks) {
            detail::memdiag::emit_str(emit, "\n  ... (");
            detail::memdiag::emit_u64(emit, static_cast<u64>(leak_blocks - shown));
            detail::memdiag::emit_str(emit, " additional leaked block(s) omitted)\n");
            break;
        }
    }
    detail::memdiag::emit_str(emit, "=========================================================\n");
    return leak_blocks;
}

// ============================================================================
// Scope Guards: NoAllocScope, IgnoreLeaksScope, LeakCheckScope
// ============================================================================

NoAllocScope::NoAllocScope(bool enabled) noexcept
    : m_start_violations(detail::memdiag::t_no_alloc_violations), m_enabled(enabled) {
    if (m_enabled) {
        ++detail::memdiag::t_no_alloc_depth;
    }
}

NoAllocScope::~NoAllocScope() noexcept {
    if (m_enabled && detail::memdiag::t_no_alloc_depth > 0u) {
        --detail::memdiag::t_no_alloc_depth;
    }
}

bool NoAllocScope::is_active() noexcept {
    return detail::memdiag::t_no_alloc_depth > 0u;
}

u32 NoAllocScope::violations() const noexcept {
    return detail::memdiag::t_no_alloc_violations - m_start_violations;
}

IgnoreLeaksScope::IgnoreLeaksScope(bool enabled) noexcept : m_enabled(enabled) {
    if (m_enabled) {
        ++detail::memdiag::t_ignore_leaks_depth;
    }
}

IgnoreLeaksScope::~IgnoreLeaksScope() noexcept {
    if (m_enabled && detail::memdiag::t_ignore_leaks_depth > 0u) {
        --detail::memdiag::t_ignore_leaks_depth;
    }
}

bool IgnoreLeaksScope::is_active() noexcept {
    return detail::memdiag::t_ignore_leaks_depth > 0u;
}

// ============================================================================
// Subsystem Memory Tags & Budget Profiling
// ============================================================================

MemoryTagId register_memory_tag(StringRef name) noexcept {
    if (name.empty() || name == "Untagged") {
        return kUntaggedMemoryTag;
    }
    if (detail::memdiag::t_cached_tag_id != kUntaggedMemoryTag &&
        detail::memdiag::t_cached_tag_ptr == name.data() &&
        detail::memdiag::t_cached_tag_len == name.size()) {
        return detail::memdiag::t_cached_tag_id;
    }

    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    FixedString<64> clamped(name);
    const u32 existing_n = st.tag_count.load(MemoryOrder::Acquire);
    for (u32 i = 1u; i < existing_n; ++i) {
        if (st.tags[i].name.as_ref() == clamped.as_ref()) {
            const auto found_id = static_cast<MemoryTagId>(i);
            detail::memdiag::t_cached_tag_ptr = name.data();
            detail::memdiag::t_cached_tag_len = name.size();
            detail::memdiag::t_cached_tag_id = found_id;
            return found_id;
        }
    }

    detail::memdiag::ReentrancyGuard guard;
    LockGuard<Mutex> lk(st.tag_reg_mu);
    const u32 cur_n = st.tag_count.load(MemoryOrder::Relaxed);
    for (u32 i = 1u; i < cur_n; ++i) {
        if (st.tags[i].name.as_ref() == clamped.as_ref()) {
            const auto found_id = static_cast<MemoryTagId>(i);
            detail::memdiag::t_cached_tag_ptr = name.data();
            detail::memdiag::t_cached_tag_len = name.size();
            detail::memdiag::t_cached_tag_id = found_id;
            return found_id;
        }
    }
    if (cur_n >= kMaxMemoryTags) {
        return kUntaggedMemoryTag;
    }
    st.tags[cur_n].name = clamped;
    st.tag_count.store(cur_n + 1u, MemoryOrder::Release);
    const auto new_id = static_cast<MemoryTagId>(cur_n);
    detail::memdiag::t_cached_tag_ptr = name.data();
    detail::memdiag::t_cached_tag_len = name.size();
    detail::memdiag::t_cached_tag_id = new_id;
    return new_id;
}

StringRef memory_tag_name(MemoryTagId id) noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    const u32 n = st.tag_count.load(MemoryOrder::Acquire);
    if (id >= n) {
        return st.tags[0].name.as_ref();
    }
    return st.tags[id].name.as_ref();
}

void set_memory_tag_budget(MemoryTagId id, u64 budget_bytes) noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    if (id < st.tag_count.load(MemoryOrder::Acquire)) {
        st.tags[id].budget_bytes.store(budget_bytes, MemoryOrder::Relaxed);
    }
}

void set_memory_tag_budget(StringRef name, u64 budget_bytes) noexcept {
    const MemoryTagId id = register_memory_tag(name);
    if (id != kUntaggedMemoryTag) {
        set_memory_tag_budget(id, budget_bytes);
    }
}

MemoryTagStats memory_tag_stats(MemoryTagId id) noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    const u32 n = st.tag_count.load(MemoryOrder::Acquire);
    MemoryTagStats out{};
    if (id >= n) return out;

    out.id = id;
    out.name = st.tags[id].name;
    if (id == kUntaggedMemoryTag) {
        const MemoryStats tot = memory_stats();
        u64 tagged_live = 0ULL;
        u64 tagged_blocks = 0ULL;
        u64 tagged_allocs = 0ULL;
        u64 tagged_frees = 0ULL;
        for (u32 i = 1u; i < n; ++i) {
            const i64 lb = st.tags[i].live_bytes.load(MemoryOrder::Relaxed);
            const i64 lk = st.tags[i].live_blocks.load(MemoryOrder::Relaxed);
            if (lb > 0) tagged_live += static_cast<u64>(lb);
            if (lk > 0) tagged_blocks += static_cast<u64>(lk);
            tagged_allocs += st.tags[i].total_allocs.load(MemoryOrder::Relaxed);
            tagged_frees += st.tags[i].total_frees.load(MemoryOrder::Relaxed);
        }
        out.live_bytes = (tot.heap_live_bytes > tagged_live) ? (tot.heap_live_bytes - tagged_live) : 0ULL;
        out.peak_bytes = max(out.live_bytes, st.tags[0].peak_bytes.load(MemoryOrder::Relaxed));
        out.budget_bytes = st.tags[0].budget_bytes.load(MemoryOrder::Relaxed);
        out.live_blocks = (tot.heap_live_blocks > tagged_blocks) ? (tot.heap_live_blocks - tagged_blocks) : 0ULL;
        out.total_allocs = (tot.heap_total_allocs > tagged_allocs) ? (tot.heap_total_allocs - tagged_allocs) : 0ULL;
        out.total_frees = (tot.heap_total_frees > tagged_frees) ? (tot.heap_total_frees - tagged_frees) : 0ULL;
        out.budget_exceeded_count = st.tags[0].budget_exceeded_count.load(MemoryOrder::Relaxed);
        return out;
    }

    const detail::memdiag::TagSlot& ts = st.tags[id];
    const i64 lb = ts.live_bytes.load(MemoryOrder::Relaxed);
    const i64 lk = ts.live_blocks.load(MemoryOrder::Relaxed);
    out.live_bytes = (lb > 0) ? static_cast<u64>(lb) : 0ULL;
    out.peak_bytes = max(out.live_bytes, ts.peak_bytes.load(MemoryOrder::Relaxed));
    out.budget_bytes = ts.budget_bytes.load(MemoryOrder::Relaxed);
    out.live_blocks = (lk > 0) ? static_cast<u64>(lk) : 0ULL;
    out.total_allocs = ts.total_allocs.load(MemoryOrder::Relaxed);
    out.total_frees = ts.total_frees.load(MemoryOrder::Relaxed);
    out.budget_exceeded_count = ts.budget_exceeded_count.load(MemoryOrder::Relaxed);
    return out;
}

MemoryTagStats memory_tag_stats(StringRef name) noexcept {
    if (name.empty() || name == "Untagged") {
        return memory_tag_stats(kUntaggedMemoryTag);
    }
    const MemoryTagId id = register_memory_tag(name);
    return memory_tag_stats(id);
}

usize collect_memory_tag_stats(MutArrayRef<MemoryTagStats> out) noexcept {
    const u32 n = detail::memdiag::global_state().tag_count.load(MemoryOrder::Acquire);
    usize written = 0u;
    for (u32 i = 0u; i < n && written < out.size(); ++i) {
        const MemoryTagStats s = memory_tag_stats(static_cast<MemoryTagId>(i));
        if (i == 0u && s.live_bytes == 0ULL && s.total_allocs == 0ULL && s.budget_bytes == 0ULL) {
            continue;
        }
        if (i > 0u && s.total_allocs == 0ULL && s.budget_bytes == 0ULL) {
            continue;
        }
        out[written++] = s;
    }
    for (usize i = 1u; i < written; ++i) {
        MemoryTagStats key = out[i];
        usize j = i;
        while (j > 0u && out[j - 1u].peak_bytes < key.peak_bytes) {
            out[j] = out[j - 1u];
            --j;
        }
        out[j] = key;
    }
    return written;
}

void reset_memory_tag_peaks() noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    const u32 n = st.tag_count.load(MemoryOrder::Acquire);
    for (u32 i = 0u; i < n; ++i) {
        const i64 lb = st.tags[i].live_bytes.load(MemoryOrder::Relaxed);
        const u64 cur = (lb > 0) ? static_cast<u64>(lb) : 0ULL;
        st.tags[i].peak_bytes.store(cur, MemoryOrder::Relaxed);
    }
}

void format_memory_tag_report(FunctionRef<void(StringRef)> emit) noexcept {
    if (!emit) return;
    detail::memdiag::ReentrancyGuard guard;
    MemoryTagStats entries[kMaxMemoryTags]{};
    const usize count = collect_memory_tag_stats(MutArrayRef<MemoryTagStats>(entries, kMaxMemoryTags));

    detail::memdiag::emit_str(emit, "\n================ KEEL SUBSYSTEM MEMORY BUDGETS ================\n");
    if (count == 0u) {
        detail::memdiag::emit_str(emit, "  (no tagged allocations recorded)\n");
    }
    for (usize i = 0u; i < count; ++i) {
        const MemoryTagStats& s = entries[i];
        detail::memdiag::emit_str(emit, "  ");
        detail::memdiag::emit_str(emit, s.name.as_ref());
        const usize pad = (s.name.size() < 24u) ? (24u - s.name.size()) : 1u;
        for (usize p = 0u; p < pad; ++p) detail::memdiag::emit_str(emit, " ");

        detail::memdiag::emit_str(emit, ": live ");
        detail::memdiag::emit_u64(emit, s.live_bytes);
        detail::memdiag::emit_str(emit, " B | peak ");
        detail::memdiag::emit_u64(emit, s.peak_bytes);
        detail::memdiag::emit_str(emit, " B | blocks ");
        detail::memdiag::emit_u64(emit, s.live_blocks);
        if (s.budget_bytes > 0ULL) {
            detail::memdiag::emit_str(emit, " | budget ");
            detail::memdiag::emit_u64(emit, s.budget_bytes);
            detail::memdiag::emit_str(emit, " B");
            if (s.over_budget()) {
                detail::memdiag::emit_str(emit, " [OVER BUDGET!]");
            }
        }
        detail::memdiag::emit_str(emit, "\n");
    }
    const MemoryStats glob = memory_stats();
    detail::memdiag::emit_str(emit, "  -------------------------------------------------------------\n");
    detail::memdiag::emit_str(emit, "  Arena Payload Used      : live ");
    detail::memdiag::emit_u64(emit, glob.arena_live_bytes);
    detail::memdiag::emit_str(emit, " B | peak ");
    detail::memdiag::emit_u64(emit, glob.arena_peak_bytes);
    detail::memdiag::emit_str(emit, " B\n");
    detail::memdiag::emit_str(emit, "  Arena Virtual Committed : live ");
    detail::memdiag::emit_u64(emit, glob.arena_committed_bytes);
    detail::memdiag::emit_str(emit, " B | peak ");
    detail::memdiag::emit_u64(emit, glob.arena_peak_committed_bytes);
    detail::memdiag::emit_str(emit, " B\n");
    detail::memdiag::emit_str(emit, "===============================================================\n");
}

MemoryTagScope::MemoryTagScope(MemoryTagId id, SourceLoc loc) noexcept
    : m_prev_id(detail::memdiag::t_active_tag_id),
      m_tag_id(id),
      m_prev_loc(detail::memdiag::t_active_tag_loc),
      m_loc(loc) {
    detail::memdiag::t_active_tag_id = m_tag_id;
    detail::memdiag::t_active_tag_loc = m_loc;
}

MemoryTagScope::MemoryTagScope(StringRef tag_name, SourceLoc loc) noexcept
    : MemoryTagScope(register_memory_tag(tag_name), loc) {}

MemoryTagScope::~MemoryTagScope() noexcept {
    detail::memdiag::t_active_tag_id = m_prev_id;
    detail::memdiag::t_active_tag_loc = m_prev_loc;
}

MemoryTagId MemoryTagScope::active_tag_id() noexcept {
    return detail::memdiag::t_active_tag_id;
}

SourceLoc MemoryTagScope::active_location() noexcept {
    return detail::memdiag::t_active_tag_loc;
}

LeakCheckScope::LeakCheckScope(bool report_on_destruction) noexcept
    : m_report_on_dtor(report_on_destruction) {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    st.leak_check_active_count.fetch_add(1u, MemoryOrder::Relaxed);
    m_prev_default = default_allocator();
    detail::refresh_arena_fast_flags(st);
    DebugAllocator::GlobalAccess& fv = detail::memdiag::global_full_verify();
    if (m_prev_default != &fv.alloc) {
        set_default_allocator(&fv.alloc);
        m_switched_alloc = true;
    }
    m_start_id = fv.impl.next_id.load(MemoryOrder::Acquire);
}

usize LeakCheckScope::check(FunctionRef<void(StringRef)> emit) noexcept {
    keel::discard(validate_heap());
    const usize leaks = report_memory_leaks(emit, m_start_id);
    m_checked_clean = (leaks == 0u);
    return leaks;
}

LeakCheckScope::~LeakCheckScope() noexcept {
    detail::memdiag::GlobalDiagState& st = detail::memdiag::global_state();
    st.leak_check_active_count.fetch_sub(1u, MemoryOrder::Relaxed);
    detail::refresh_arena_fast_flags(st);
    if (m_switched_alloc) {
        set_default_allocator(m_prev_default);
    }
    keel::discard(validate_heap());
    if (m_report_on_dtor && !m_checked_clean) {
        const usize leaks = report_memory_leaks({}, m_start_id);
        if (leaks > 0u) {
            DebugAllocator::GlobalAccess& fv = detail::memdiag::global_full_verify();
            MemoryViolation v{};
            v.kind = MemoryViolationKind::MemoryLeak;
            v.actual_size = leaks;
            v.thread_id = thread_id();
            {
                detail::memdiag::ReentrancyGuard guard;
                LockGuard<Mutex> lk(fv.impl.mu);
                for (usize i = 0u; i < fv.impl.table.capacity(); ++i) {
                    if (!fv.impl.table.slot_Occupied(i)) continue;
                    const detail::memdiag::BlockRecord& rec = fv.impl.table.slot_value(i);
                    if (!rec.is_quarantined && !rec.ignore_leak && rec.alloc_id > m_start_id) {
                        v.address = rec.user_ptr;
                        v.expected_size = rec.user_size;
                        v.expected_align = rec.user_align;
                        v.alloc_id = rec.alloc_id;
                        v.tag_id = rec.tag_id;
                        v.tag_loc = rec.tag_loc;
                        v.alloc_trace = rec.alloc_trace;
                        break;
                    }
                }
            }
            detail::memdiag::ReentrancyGuard guard;
            st.violation_count.fetch_add(1ULL, MemoryOrder::Relaxed);
            MemoryViolationHandler handler = st.violation_handler.load(MemoryOrder::Acquire);
            if (handler) {
                void* ud = st.violation_user_data.load(MemoryOrder::Acquire);
                if (handler(v, ud)) {
                    return;
                }
            }
            keel::discard(report_memory_leaks([](StringRef chunk) noexcept { stderr_write(chunk); }, m_start_id));
            stderr_flush();
        }
    }
}

} // namespace keel
