#pragma once

#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/memory.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace keel {

// Runtime memory diagnostics operating mode:
// - Off:        Zero heap tracking overhead (only `NoAllocScope` and `Arena` page counters remain active).
// - Telemetry:  Lock-free sharded byte/block counters + `NoAllocScope` checks (~0% overhead).
// - Sampled:    Production GWP-ASan mode: sharded telemetry + 1-in-N sampled hardware guard-page slots (< 0.5% CPU).
// - FullVerify: Deterministic 100% checking: head/tail canaries, 0xCD/0xDD poison, quarantine WAF scan, leak report.
// - GuardPage:  100% hardware OS guard page (`PAGE_NOACCESS` / `PROT_NONE`) per allocation for pinpointing faults.
enum class MemoryDiagMode : u8 {
    Off = 0,
    Telemetry = 1,
    Sampled = 2,
    FullVerify = 3,
    GuardPage = 4,
};

enum class MemoryViolationKind : u8 {
    DoubleFree = 0,
    InvalidFree = 1,
    SizeMismatch = 2,
    AlignMismatch = 3,
    BufferUnderflow = 4,
    BufferOverflow = 5,
    WriteAfterFree = 6,
    NoAllocViolation = 7,
    GuardPageFault = 8,
    MemoryLeak = 9,
    TagBudgetExceeded = 10,
};

[[nodiscard]] constexpr StringRef memory_diag_mode_name(MemoryDiagMode mode) noexcept {
    switch (mode) {
    case MemoryDiagMode::Off:
        return "Off";
    case MemoryDiagMode::Telemetry:
        return "Telemetry";
    case MemoryDiagMode::Sampled:
        return "Sampled";
    case MemoryDiagMode::FullVerify:
        return "FullVerify";
    case MemoryDiagMode::GuardPage:
        return "GuardPage";
    }
    return "Unknown";
}

[[nodiscard]] constexpr StringRef memory_violation_kind_name(MemoryViolationKind kind) noexcept {
    switch (kind) {
    case MemoryViolationKind::DoubleFree:
        return "DoubleFree";
    case MemoryViolationKind::InvalidFree:
        return "InvalidFree";
    case MemoryViolationKind::SizeMismatch:
        return "SizeMismatch";
    case MemoryViolationKind::AlignMismatch:
        return "AlignMismatch";
    case MemoryViolationKind::BufferUnderflow:
        return "BufferUnderflow";
    case MemoryViolationKind::BufferOverflow:
        return "BufferOverflow";
    case MemoryViolationKind::WriteAfterFree:
        return "WriteAfterFree";
    case MemoryViolationKind::NoAllocViolation:
        return "NoAllocViolation";
    case MemoryViolationKind::GuardPageFault:
        return "GuardPageFault";
    case MemoryViolationKind::MemoryLeak:
        return "MemoryLeak";
    case MemoryViolationKind::TagBudgetExceeded:
        return "TagBudgetExceeded";
    }
    return "Unknown";
}

// Compact zero-allocation callstack snapshot of raw instruction pointers.
struct StackTrace {
    static constexpr usize kMaxFrames = 16;
    void* frames[kMaxFrames]{};
    u32 count = 0;

    [[nodiscard]] ArrayRef<void* const> as_ref() const noexcept KEEL_LIFETIMEBOUND {
        return ArrayRef<void* const>(frames, count);
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return count == 0u; }
};

// Captures up to `out_frames.size()` return addresses from the calling thread without allocating memory.
u32 capture_stack_trace(MutArrayRef<void*> out_frames, u32 skip_frames = 1) noexcept;

// Captures up to `StackTrace::kMaxFrames` return addresses from the calling thread.
[[nodiscard]] StackTrace capture_stack_trace(u32 skip_frames = 1) noexcept;

// Lazily resolves debug symbols (`function (file:line)` or `module+0xRVA`) and streams chunks to `emit` (0 heap allocs).
void format_stack_trace(ArrayRef<void* const> frames, FunctionRef<void(StringRef)> emit) noexcept;

inline void format_stack_trace(String& out, ArrayRef<void* const> frames) {
    format_stack_trace(frames, [&out](StringRef chunk) { out.append(chunk); });
}

// Aggregate process-wide heap and virtual-arena telemetry snapshot.
struct MemoryStats {
    u64 heap_live_bytes = 0;
    u64 heap_peak_bytes = 0;
    u64 heap_live_blocks = 0;
    u64 heap_total_allocs = 0;
    u64 heap_total_frees = 0;
    u64 arena_live_bytes = 0;
    u64 arena_peak_bytes = 0;
    u64 arena_committed_bytes = 0;
    u64 arena_peak_committed_bytes = 0;
    u64 violation_count = 0;
};

// Compact 16-bit subsystem memory tag identifier (`0` = Untagged, `1 .. kMaxMemoryTags - 1` = named subsystems).
using MemoryTagId = u16;
inline constexpr MemoryTagId kUntaggedMemoryTag = 0;
inline constexpr usize kMaxMemoryTags = 256;

// Detailed diagnostic payload delivered when a memory error, leak, or subsystem budget overrun is detected.
struct MemoryViolation {
    MemoryViolationKind kind = MemoryViolationKind::InvalidFree;
    const void* address = nullptr;
    usize expected_size = 0;
    usize actual_size = 0;
    usize expected_align = 0;
    usize actual_align = 0;
    isize fault_offset = 0;
    u64 alloc_id = 0;
    u64 thread_id = 0;
    MemoryTagId tag_id = kUntaggedMemoryTag;
    SourceLoc tag_loc{};
    StackTrace current_trace{};
    StackTrace alloc_trace{};
    StackTrace free_trace{};
};

// Custom callback invoked when a memory violation occurs.
// Return `true` if the violation was handled and execution should continue (e.g. non-fatal telemetry or unit tests);
// return `false` to print the formatted diagnostic report to `stderr` and abort the process.
using MemoryViolationHandler = bool (*)(const MemoryViolation& violation, void* user_data) noexcept;

struct MemoryDiagConfig {
    MemoryDiagMode mode = MemoryDiagMode::Off;
    u32 sample_rate = 2048;
    u32 sampled_max_slots = 64;
    usize quarantine_max_bytes = usize{4} * 1024u * 1024u;
    bool capture_callstacks = true;
    bool report_leaks_at_exit = true;
    bool abort_on_no_alloc_violation = true;
};

// Configures process-wide memory diagnostics and routes `default_allocator()` accordingly.
// Existing blocks remain safely tied to the allocator instance that issued them.
void configure_memory_diagnostics(const MemoryDiagConfig& cfg) noexcept;

[[nodiscard]] MemoryDiagMode memory_diagnostics_mode() noexcept;
[[nodiscard]] MemoryStats memory_stats() noexcept;

void set_memory_violation_handler(MemoryViolationHandler handler, void* user_data = nullptr) noexcept;

// Triggers a debugger trap when allocation with `alloc_id` is issued (`0` disables the trap).
void set_break_on_alloc_id(u64 alloc_id) noexcept;
[[nodiscard]] u64 break_on_alloc_id() noexcept;

// Validates all live and quarantined blocks in the global diagnostic allocator right now.
// Returns `true` if no corruption was found, `false` if at least one block failed verification.
[[nodiscard]] bool validate_heap() noexcept;

// Formats all non-ignored live allocations (`alloc_id > since_alloc_id`) via `emit` and returns the leaked block count.
[[nodiscard]] usize report_memory_leaks(FunctionRef<void(StringRef)> emit = {}, u64 since_alloc_id = 0) noexcept;

[[nodiscard]] inline usize report_memory_leaks(String& out, u64 since_alloc_id = 0) {
    return report_memory_leaks([&out](StringRef chunk) { out.append(chunk); }, since_alloc_id);
}

// Streams a human-readable diagnostic report (including symbolized callstacks) for `violation` via `emit` (0 heap allocs).
void format_memory_violation(const MemoryViolation& violation, FunctionRef<void(StringRef)> emit) noexcept;

inline void format_memory_violation(String& out, const MemoryViolation& violation) {
    format_memory_violation(violation, [&out](StringRef chunk) { out.append(chunk); });
}

// Deterministic checking allocator wrapper:
// - Alignment-preserving head & tail canaries (supports SIMD alignments such as 64 / 4096 B)
// - 0xCD uninitialized memory poisoning & 0xDD freed memory poisoning
// - Bounded FIFO quarantine detecting Write-After-Free
// - Exact `size` & `align` verification on `free_bytes` and `realloc_bytes`
// - Double-Free and Invalid-Free detection with dual `alloc` / `free` callstacks
// - Leak reporting with `IgnoreLeaksScope` support
class DebugAllocator {
public:
    explicit DebugAllocator(
        Allocator* upstream = nullptr,
        usize quarantine_max_bytes = usize{4} * 1024u * 1024u,
        bool capture_callstacks = true
    ) noexcept;
    ~DebugAllocator() noexcept;

    DebugAllocator(const DebugAllocator&) = delete;
    DebugAllocator& operator=(const DebugAllocator&) = delete;
    DebugAllocator(DebugAllocator&&) = delete;
    DebugAllocator& operator=(DebugAllocator&&) = delete;

    [[nodiscard]] Allocator* allocator() noexcept { return &m_alloc; }

    [[nodiscard]] u64 live_bytes() const noexcept;
    [[nodiscard]] u64 peak_bytes() const noexcept;
    [[nodiscard]] u64 live_blocks() const noexcept;
    [[nodiscard]] u64 total_allocs() const noexcept;
    [[nodiscard]] u64 total_frees() const noexcept;
    [[nodiscard]] u64 current_alloc_id() const noexcept;

    void set_quarantine_max_bytes(usize max_bytes) noexcept;
    void set_capture_callstacks(bool enabled) noexcept;
    void purge_quarantine() noexcept;

    // Scans every live block's head/tail canaries and every quarantined block's 0xDD poison + canaries.
    [[nodiscard]] bool validate() noexcept;

    // Writes symbolized leak details for live blocks with `alloc_id > since_alloc_id` (excluding ignored blocks).
    [[nodiscard]] usize report_leaks(FunctionRef<void(StringRef)> emit = {}, u64 since_alloc_id = 0) noexcept;

    [[nodiscard]] usize report_leaks(String& out, u64 since_alloc_id = 0) {
        return report_leaks([&out](StringRef chunk) { out.append(chunk); }, since_alloc_id);
    }

    struct GlobalAccess;

private:
    friend bool validate_heap() noexcept;
    friend usize report_memory_leaks(FunctionRef<void(StringRef)> emit, u64 since_alloc_id) noexcept;
    friend class LeakCheckScope;
    struct Impl;
    Allocator m_alloc{};
    Impl* m_impl = nullptr;
};

// Hardware guard-page allocator (`VirtualAlloc` / `mmap` + `PAGE_NOACCESS` / `PROT_NONE`):
// Places the end of each allocation flush against an inaccessible OS guard page (rounded down to preserve
// alignment `align`, with canary bytes in any alignment slack gap) and immediately revokes read/write page
// permissions upon `free_bytes` so Buffer Overflows and Use-After-Free trap on the exact offending instruction.
class GuardPageAllocator {
public:
    explicit GuardPageAllocator(usize max_quarantine_slots = 64, bool capture_callstacks = true) noexcept;
    ~GuardPageAllocator() noexcept;

    GuardPageAllocator(const GuardPageAllocator&) = delete;
    GuardPageAllocator& operator=(const GuardPageAllocator&) = delete;
    GuardPageAllocator(GuardPageAllocator&&) = delete;
    GuardPageAllocator& operator=(GuardPageAllocator&&) = delete;

    [[nodiscard]] Allocator* allocator() noexcept { return &m_alloc; }

    [[nodiscard]] u64 live_bytes() const noexcept;
    [[nodiscard]] u64 live_blocks() const noexcept;
    [[nodiscard]] u64 total_allocs() const noexcept;
    [[nodiscard]] u64 total_frees() const noexcept;

    // Checks whether `fault_addr` belongs to a live or quarantined region of this allocator and populates `out_v`.
    [[nodiscard]] bool diagnose_fault(const void* fault_addr, MemoryViolation& out_v) const noexcept;

    struct GlobalAccess;

private:
    struct Impl;
    Allocator m_alloc{};
    Impl* m_impl = nullptr;
};

// Thread-local real-time zero-allocation scope guard (active in all modes, including default `Off` Release builds).
// Any heap allocation attempted on the calling thread while a `NoAllocScope` is active records a `NoAllocViolation`.
class NoAllocScope {
public:
    explicit NoAllocScope(bool enabled = true) noexcept;
    ~NoAllocScope() noexcept;

    NoAllocScope(const NoAllocScope&) = delete;
    NoAllocScope& operator=(const NoAllocScope&) = delete;
    NoAllocScope(NoAllocScope&&) = delete;
    NoAllocScope& operator=(NoAllocScope&&) = delete;

    [[nodiscard]] static bool is_active() noexcept;
    [[nodiscard]] u32 violations() const noexcept;

private:
    u32 m_start_violations = 0;
    bool m_enabled = false;
};

// Marks allocations performed on the calling thread within this scope as intentional process-lifetime allocations
// (excluded from `report_memory_leaks` and `LeakCheckScope`, e.g. lazy global thread pools or immortal caches).
class IgnoreLeaksScope {
public:
    explicit IgnoreLeaksScope(bool enabled = true) noexcept;
    ~IgnoreLeaksScope() noexcept;

    IgnoreLeaksScope(const IgnoreLeaksScope&) = delete;
    IgnoreLeaksScope& operator=(const IgnoreLeaksScope&) = delete;
    IgnoreLeaksScope(IgnoreLeaksScope&&) = delete;
    IgnoreLeaksScope& operator=(IgnoreLeaksScope&&) = delete;

    [[nodiscard]] static bool is_active() noexcept;

private:
    bool m_enabled = false;
};

// Per-subsystem memory usage & budget telemetry snapshot (`MemoryTagScope`).
struct MemoryTagStats {
    MemoryTagId id = kUntaggedMemoryTag;
    FixedString<64> name{};
    u64 live_bytes = 0;
    u64 peak_bytes = 0;
    u64 budget_bytes = 0; // 0 = unlimited
    u64 live_blocks = 0;
    u64 total_allocs = 0;
    u64 total_frees = 0;
    u64 budget_exceeded_count = 0;

    [[nodiscard]] constexpr bool over_budget() const noexcept {
        return budget_bytes > 0ULL && live_bytes > budget_bytes;
    }
};

// Registers (or looks up) a subsystem memory tag name (up to `kMaxMemoryTags - 1` distinct tags; returns 0 if full).
// Pre-registering a static `MemoryTagId` lets hot paths push `MemoryTagScope(tag_id)` in ~2 ns with zero hashing.
[[nodiscard]] MemoryTagId register_memory_tag(StringRef name) noexcept;
[[nodiscard]] StringRef memory_tag_name(MemoryTagId id) noexcept;

// Sets an optional byte budget for a subsystem tag (`0` clears the budget limit).
// When a tagged allocation pushes `live_bytes > budget_bytes`, increments `budget_exceeded_count` and emits a
// non-fatal `MemoryViolationKind::TagBudgetExceeded` notification to `MemoryViolationHandler` (if installed).
void set_memory_tag_budget(MemoryTagId id, u64 budget_bytes) noexcept;
void set_memory_tag_budget(StringRef name, u64 budget_bytes) noexcept;

// Queries live/peak/budget statistics for a single tag or collects all registered tags with activity/budgets.
[[nodiscard]] MemoryTagStats memory_tag_stats(MemoryTagId id) noexcept;
[[nodiscard]] MemoryTagStats memory_tag_stats(StringRef name) noexcept;
[[nodiscard]] usize collect_memory_tag_stats(MutArrayRef<MemoryTagStats> out) noexcept;
void reset_memory_tag_peaks() noexcept;

// Streams a human-readable subsystem memory budget & usage table (sorted by peak usage descending).
void format_memory_tag_report(FunctionRef<void(StringRef)> emit) noexcept;
inline void format_memory_tag_report(String& out) {
    format_memory_tag_report([&out](StringRef chunk) { out.append(chunk); });
}

// Scoped thread-local subsystem memory attribution guard with automatic compile-time `SourceLoc` capture.
// Works out of the box in ALL modes (including default `Off` Release builds), supports nested scopes,
// accurately attributes cross-scope and cross-thread frees back to the originating tag, and attaches
// `Tag + file:line` context to leak/corruption reports (including on stripped binaries and WebAssembly).
class MemoryTagScope {
public:
    explicit MemoryTagScope(MemoryTagId id, SourceLoc loc = SourceLoc::current()) noexcept;
    explicit MemoryTagScope(StringRef tag_name, SourceLoc loc = SourceLoc::current()) noexcept;
    ~MemoryTagScope() noexcept;

    MemoryTagScope(const MemoryTagScope&) = delete;
    MemoryTagScope& operator=(const MemoryTagScope&) = delete;
    MemoryTagScope(MemoryTagScope&&) = delete;
    MemoryTagScope& operator=(MemoryTagScope&&) = delete;

    [[nodiscard]] MemoryTagId tag_id() const noexcept { return m_tag_id; }
    [[nodiscard]] SourceLoc location() const noexcept { return m_loc; }

    [[nodiscard]] static MemoryTagId active_tag_id() noexcept;
    [[nodiscard]] static SourceLoc active_location() noexcept;

private:
    MemoryTagId m_prev_id = kUntaggedMemoryTag;
    MemoryTagId m_tag_id = kUntaggedMemoryTag;
    SourceLoc m_prev_loc{};
    SourceLoc m_loc{};
};

// Scoped leak and heap-corruption verifier for tests and bounded subsystems.
// Temporarily routes `default_allocator()` through the global `DebugAllocator` if not already in `FullVerify` mode,
// validates all heap canaries on exit, and checks that zero blocks allocated inside the scope remain leaked.
class LeakCheckScope {
public:
    explicit LeakCheckScope(bool report_on_destruction = true) noexcept;
    ~LeakCheckScope() noexcept;

    LeakCheckScope(const LeakCheckScope&) = delete;
    LeakCheckScope& operator=(const LeakCheckScope&) = delete;
    LeakCheckScope(LeakCheckScope&&) = delete;
    LeakCheckScope& operator=(LeakCheckScope&&) = delete;

    // Checks heap integrity and leaks accumulated since scope entry right now without waiting for destruction.
    [[nodiscard]] usize check(FunctionRef<void(StringRef)> emit = {}) noexcept;

    [[nodiscard]] usize check(String& out) {
        return check([&out](StringRef chunk) { out.append(chunk); });
    }

    [[nodiscard]] u64 start_alloc_id() const noexcept { return m_start_id; }

private:
    Allocator* m_prev_default = nullptr;
    u64 m_start_id = 0;
    bool m_switched_alloc = false;
    bool m_report_on_dtor = true;
    bool m_checked_clean = false;
};

} // namespace keel
