#pragma once

#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/memory.h"
#include "keel/thread.h"

namespace keel {

// Logical CPU hardware thread count (>= 1).
[[nodiscard]] u32 hardware_concurrency() noexcept;

// Fast user-space sense-reversing barrier for multi-phase SPMD parallel regions (`parallel_team`).
// Cache-line sized and aligned to prevent false sharing with neighboring stack/heap state.
class alignas(kCacheLineSize) TeamBarrier {
public:
    explicit TeamBarrier(u32 count) noexcept : m_count(count), m_rem(count) { keel::unused(m_pad); }

    TeamBarrier(const TeamBarrier&) = delete;
    TeamBarrier& operator=(const TeamBarrier&) = delete;

    [[nodiscard]] u32 num_threads() const noexcept { return m_count; }

    void wait(u32& local_sense) noexcept {
        if (m_count <= 1u) return;
        const u32 next_sense = local_sense ^ 1u;
        local_sense = next_sense;
        if (m_rem.fetch_sub(1u, MemoryOrder::AcqRel) == 1u) {
            m_rem.store(m_count, MemoryOrder::Relaxed);
            m_sense.store(next_sense, MemoryOrder::Release);
        } else {
            u32 spin = 0u;
            while (m_sense.load(MemoryOrder::Acquire) != next_sense) {
                cpu_pause();
                if (++spin > 65536u) {
                    thread_yield();
                    spin = 0u;
                }
            }
        }
    }

private:
    u32 m_count = 1u;
    Atomic<u32> m_rem{1u};
    Atomic<u32> m_sense{0u};
    [[maybe_unused]] u8 m_pad[kCacheLineSize - 3 * sizeof(u32)]{};
};

// Returns true when the calling thread is executing inside `ThreadPool::run`, `parallel_for`, or `parallel_team`.
[[nodiscard]] bool in_parallel_region() noexcept;

// Executes a collaborative SPMD team job across up to `num_threads` threads (`tid` in `0 .. actual_threads - 1`).
// - `num_threads == 0` selects `sys_physical_cpu_count()`.
// - Nested calls or concurrent team contention safely fall back to inline 1-thread execution (`fn(0, 1, barrier)`).
void parallel_team(u32 num_threads, FunctionRef<void(u32 tid, u32 num_threads, TeamBarrier& barrier)> fn) noexcept;

// Persistent zero-allocation worker pool for data-parallel loops.
// The calling thread executes chunk 0 directly while N-1 background workers execute chunks 1..N-1,
// avoiding OS oversubscription and extra thread wakeups.
class ThreadPool {
public:
    // Process-wide singleton sized to `hardware_concurrency()` on first call.
    [[nodiscard]] static ThreadPool& global();

    // `num_workers == 0` selects `hardware_concurrency()`.
    // `num_workers == 1` spawns zero background threads and executes tasks inline.
    explicit ThreadPool(u32 num_workers = 0, Allocator* alloc = nullptr);
    ~ThreadPool() noexcept;

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    [[nodiscard]] u32 num_workers() const noexcept { return m_num_workers; }

    // Splits `[0, count)` evenly across active workers and blocks until all chunks finish.
    // `max_workers` (> 0) caps concurrency for memory-bandwidth-bound kernels (`0` = use all workers).
    // Nested calls from inside a running pool task execute inline without deadlocking.
    void run(usize count, FunctionRef<void(usize begin, usize end)> fn, u32 max_workers = 0);

private:
    struct Impl;
    struct ExitHook;
    friend struct ExitHook;

    void shutdown_for_process_exit() noexcept;

    [[maybe_unused]] Impl* m_impl = nullptr;
    Allocator* m_alloc = nullptr;
    u32 m_num_workers = 1;
};

// Executes `fn(begin, end)` across `[0, count)`:
// - Sequentially inline on the caller (`fn(0, count)`) when `count < min_threshold`, `max_workers == 1`,
//   or `ThreadPool::global().num_workers() <= 1`.
// - In parallel across `ThreadPool::global()` otherwise, with zero heap allocations.
template <typename F>
    requires requires(F& f, usize begin, usize end) { f(begin, end); }
inline void parallel_for(usize count, usize min_threshold, F&& fn, u32 max_workers = 0) {
    if (count == 0) return;
    if (count >= min_threshold && max_workers != 1) {
        ThreadPool& pool = ThreadPool::global();
        if (pool.num_workers() > 1) {
            pool.run(count, FunctionRef<void(usize, usize)>(fn), max_workers);
            return;
        }
    }
    fn(usize{0}, count);
}

} // namespace keel
