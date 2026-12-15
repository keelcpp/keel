#include "keel/thread_pool.h"
#include "keel/exception.h"
#include "keel/sysinfo.h"
#include "keel/time.h"

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#define KEEL_TP_BACKEND_NONE 1
#elif defined(_WIN32)
#define KEEL_TP_BACKEND_WIN32 1
#include "win32_compat.h"
#include <intrin.h>
#else
#define KEEL_TP_BACKEND_POSIX 1
#include <pthread.h>
#include <unistd.h>
#endif

namespace keel {

namespace detail::tp {

thread_local bool t_in_parallel = false;

struct InParallelGuard {
    bool prev;
    InParallelGuard() noexcept : prev(t_in_parallel) { t_in_parallel = true; }
    ~InParallelGuard() noexcept { t_in_parallel = prev; }
};

#if !defined(KEEL_TP_BACKEND_NONE)

#if defined(KEEL_TP_BACKEND_WIN32)

struct Mutex {
    SRWLOCK lock = SRWLOCK_INIT;
    void acquire() noexcept { AcquireSRWLockExclusive(&lock); }
    [[nodiscard]] bool try_acquire() noexcept { return TryAcquireSRWLockExclusive(&lock) != 0; }
    void release() noexcept { ReleaseSRWLockExclusive(&lock); }
};

struct CondVar {
    CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;
    void wait(Mutex& m) noexcept { SleepConditionVariableSRW(&cv, &m.lock, INFINITE, 0); }
    void notify_one() noexcept { WakeConditionVariable(&cv); }
    void notify_all() noexcept { WakeAllConditionVariable(&cv); }
};

using ThreadHandle = HANDLE;

#else // KEEL_TP_BACKEND_POSIX

struct Mutex {
    pthread_mutex_t lock;
    Mutex() noexcept { pthread_mutex_init(&lock, nullptr); }
    ~Mutex() noexcept { pthread_mutex_destroy(&lock); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    void acquire() noexcept { pthread_mutex_lock(&lock); }
    [[nodiscard]] bool try_acquire() noexcept { return pthread_mutex_trylock(&lock) == 0; }
    void release() noexcept { pthread_mutex_unlock(&lock); }
};

struct CondVar {
    pthread_cond_t cv;
    CondVar() noexcept { pthread_cond_init(&cv, nullptr); }
    ~CondVar() noexcept { pthread_cond_destroy(&cv); }
    CondVar(const CondVar&) = delete;
    CondVar& operator=(const CondVar&) = delete;
    void wait(Mutex& m) noexcept { pthread_cond_wait(&cv, &m.lock); }
    void notify_one() noexcept { pthread_cond_signal(&cv); }
    void notify_all() noexcept { pthread_cond_broadcast(&cv); }
};

using ThreadHandle = pthread_t;

#endif

struct LockGuard {
    Mutex& m;
    explicit LockGuard(Mutex& mu) noexcept : m(mu) { m.acquire(); }
    ~LockGuard() noexcept { m.release(); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;
};

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
class GlobalTeamPool {
public:
    static constexpr u32 kMaxTeamThreads = 128u;
    static constexpr u32 kFastSpinIters = 4096u;
    static constexpr u64 kPoliteSpinWindowNs = 200000ULL;

    struct alignas(kCacheLineSize) WorkerSlot {
        GlobalTeamPool* pool = nullptr;
        u32 worker_id = 0u;
        u64 init_epoch = 0ULL;
        Atomic<u64> target_epoch{0ULL};
        Atomic<u32> sleeping{0u};
        Mutex mu{};
        CondVar cv{};
    };

    GlobalTeamPool() noexcept = default;
    ~GlobalTeamPool() noexcept = default;
    GlobalTeamPool(const GlobalTeamPool&) = delete;
    GlobalTeamPool& operator=(const GlobalTeamPool&) = delete;

    void shutdown_for_process_exit() noexcept {
#if defined(KEEL_TP_BACKEND_WIN32)
        // On Windows, RtlExitUserProcess / FreeLibrary holds the loader lock and may have already
        // terminated worker threads; locking SRWLOCKs or waiting on thread handles can deadlock.
        m_shutdown.store(1u, MemoryOrder::SeqCst);
        for (u32 i = 0u; i < m_spawned; ++i) {
            if (m_handles[i] != nullptr) {
                CloseHandle(m_handles[i]);
                m_handles[i] = nullptr;
            }
        }
#else
        m_submit_mu.acquire();
        if (m_shutdown.exchange(1u, MemoryOrder::SeqCst) == 0u) {
            for (u32 i = 0u; i < m_spawned; ++i) {
                WorkerSlot& slot = m_slots[i];
                LockGuard lk(slot.mu);
                slot.cv.notify_one();
            }
            for (u32 i = 0u; i < m_spawned; ++i) {
                pthread_join(m_handles[i], nullptr);
            }
        }
        m_submit_mu.release();
#endif
    }

    void run(u32 num_threads, FunctionRef<void(u32, u32, TeamBarrier&)> fn) noexcept {
        if (!fn) return;
        const u32 target = (num_threads == 0u) ? sys_physical_cpu_count() : num_threads;
        if (target <= 1u || t_in_parallel || m_shutdown.load(MemoryOrder::Acquire) != 0u) {
            InParallelGuard guard;
            TeamBarrier single(1u);
            fn(0u, 1u, single);
            return;
        }
        if (!m_submit_mu.try_acquire()) {
            InParallelGuard guard;
            TeamBarrier single(1u);
            fn(0u, 1u, single);
            return;
        }
        if (m_shutdown.load(MemoryOrder::Acquire) != 0u) {
            m_submit_mu.release();
            InParallelGuard guard;
            TeamBarrier single(1u);
            fn(0u, 1u, single);
            return;
        }

        const u32 req = (target <= kMaxTeamThreads) ? target : kMaxTeamThreads;
        const u32 want_bg = req - 1u;
        const u64 cur_seq = m_seq;

        while (m_spawned < want_bg && (m_spawned + 1u) < kMaxTeamThreads) {
            const u32 idx = m_spawned;
            WorkerSlot* slot = &m_slots[idx];
            slot->pool = this;
            slot->worker_id = idx + 1u;
            slot->init_epoch = cur_seq;
            slot->target_epoch.store(cur_seq, MemoryOrder::Relaxed);
            slot->sleeping.store(0u, MemoryOrder::Relaxed);
#if defined(KEEL_TP_BACKEND_WIN32)
            HANDLE h = CreateThread(nullptr, 0, &GlobalTeamPool::thread_entry, slot, 0, nullptr);
            if (!h) break;
            m_handles[idx] = h;
#else
            if (pthread_create(&m_handles[idx], nullptr, &GlobalTeamPool::thread_entry, slot) != 0) {
                break;
            }
#endif
            ++m_spawned;
        }

        const u32 actual_bg = (want_bg <= m_spawned) ? want_bg : m_spawned;
        const u32 actual_nt = actual_bg + 1u;
        if (actual_nt <= 1u) {
            m_submit_mu.release();
            InParallelGuard guard;
            TeamBarrier single(1u);
            fn(0u, 1u, single);
            return;
        }

        TeamBarrier barrier(actual_nt);
        m_task_fn = fn;
        m_task_barrier = &barrier;
        m_active_threads = actual_nt;
        m_caller_sleeping.store(0u, MemoryOrder::Relaxed);
        m_remaining.store(actual_bg, MemoryOrder::Release);
        const u64 next_ep = cur_seq + 1ULL;
        m_seq = next_ep;

        for (u32 i = 0u; i < actual_bg; ++i) {
            WorkerSlot& slot = m_slots[i];
            slot.target_epoch.store(next_ep, MemoryOrder::SeqCst);
            if (slot.sleeping.load(MemoryOrder::SeqCst) != 0u) {
                LockGuard lk(slot.mu);
                slot.cv.notify_one();
            }
        }

        {
            InParallelGuard guard;
            fn(0u, actual_nt, barrier);
        }

        for (u32 fspin = 0u; fspin < 32768u; ++fspin) {
            if (m_remaining.load(MemoryOrder::Acquire) == 0u) break;
            cpu_pause();
        }
        if (m_remaining.load(MemoryOrder::Acquire) != 0u) {
            const u64 t0 = monotonic_ns();
            while (m_remaining.load(MemoryOrder::Acquire) != 0u) {
                for (u32 p = 0u; p < 64u; ++p) {
                    if (m_remaining.load(MemoryOrder::Acquire) == 0u) break;
                    cpu_pause();
                }
                if (m_remaining.load(MemoryOrder::Acquire) == 0u) break;
                if (monotonic_ns() - t0 >= kPoliteSpinWindowNs) break;
                thread_yield();
            }
        }
        if (m_remaining.load(MemoryOrder::Acquire) != 0u) {
            m_caller_sleeping.store(1u, MemoryOrder::SeqCst);
            if (m_remaining.load(MemoryOrder::SeqCst) != 0u) {
                LockGuard lk(m_done_mu);
                while (m_remaining.load(MemoryOrder::Acquire) != 0u) {
                    m_cv_done.wait(m_done_mu);
                }
            }
            m_caller_sleeping.store(0u, MemoryOrder::Relaxed);
        }

        m_task_barrier = nullptr;
        m_task_fn = {};
        m_submit_mu.release();
    }

private:
#if defined(KEEL_TP_BACKEND_WIN32)
    static DWORD WINAPI thread_entry(LPVOID param) noexcept {
        thread_set_name("keel-team");
        auto* slot = static_cast<WorkerSlot*>(param);
        slot->pool->worker_loop(slot);
        return 0;
    }
#else
    static void* thread_entry(void* param) noexcept {
        thread_set_name("keel-team");
        auto* slot = static_cast<WorkerSlot*>(param);
        slot->pool->worker_loop(slot);
        return nullptr;
    }
#endif

    void worker_loop(WorkerSlot* slot) noexcept {
        const u32 id = slot->worker_id;
        u64 seen_epoch = slot->init_epoch;

        for (;;) {
            u64 cur_ep = 0ULL;
            bool woke = false;

            for (u32 fspin = 0u; fspin < kFastSpinIters; ++fspin) {
                if (m_shutdown.load(MemoryOrder::Acquire) != 0u) return;
                cur_ep = slot->target_epoch.load(MemoryOrder::Acquire);
                if (cur_ep != seen_epoch) {
                    seen_epoch = cur_ep;
                    woke = true;
                    break;
                }
                cpu_pause();
            }

            if (!woke) {
                u64 polite_start_ns = 0ULL;
                u32 polite_rounds = 0u;
                for (;;) {
                    if (m_shutdown.load(MemoryOrder::Acquire) != 0u) return;
                    for (u32 p = 0u; p < 32u; ++p) {
                        cur_ep = slot->target_epoch.load(MemoryOrder::Acquire);
                        if (cur_ep != seen_epoch) {
                            seen_epoch = cur_ep;
                            woke = true;
                            break;
                        }
                        cpu_pause();
                    }
                    if (woke) break;
                    thread_yield();
                    if ((++polite_rounds & 7u) == 0u) {
                        const u64 now = monotonic_ns();
                        if (polite_start_ns == 0ULL) {
                            polite_start_ns = now;
                        } else if (now - polite_start_ns >= kPoliteSpinWindowNs) {
                            break;
                        }
                    }
                }
            }

            if (!woke) {
                slot->sleeping.store(1u, MemoryOrder::SeqCst);
                {
                    LockGuard lk(slot->mu);
                    while (m_shutdown.load(MemoryOrder::Acquire) == 0u) {
                        cur_ep = slot->target_epoch.load(MemoryOrder::SeqCst);
                        if (cur_ep != seen_epoch) break;
                        slot->cv.wait(slot->mu);
                    }
                }
                slot->sleeping.store(0u, MemoryOrder::Relaxed);
                if (m_shutdown.load(MemoryOrder::Acquire) != 0u) return;
                seen_epoch = cur_ep;
            }

            if (m_shutdown.load(MemoryOrder::Acquire) != 0u) return;

            const u32 active = m_active_threads;
            if (id < active) {
                InParallelGuard guard;
                m_task_fn(id, active, *m_task_barrier);
            }
            if (m_remaining.fetch_sub(1u, MemoryOrder::SeqCst) == 1u) {
                if (m_caller_sleeping.load(MemoryOrder::SeqCst) != 0u) {
                    LockGuard lk(m_done_mu);
                    m_cv_done.notify_one();
                }
            }
        }
    }

    Mutex m_submit_mu{};
    Mutex m_done_mu{};
    CondVar m_cv_done{};

    Atomic<u32> m_remaining{0u};
    Atomic<u32> m_caller_sleeping{0u};
    Atomic<u32> m_shutdown{0u};

    FunctionRef<void(u32, u32, TeamBarrier&)> m_task_fn{};
    TeamBarrier* m_task_barrier = nullptr;
    u64 m_seq = 0ULL;
    u32 m_active_threads = 1u;

    ThreadHandle m_handles[kMaxTeamThreads]{};
    WorkerSlot m_slots[kMaxTeamThreads]{};
    u32 m_spawned = 0u;
};
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#endif

struct TeamPoolExitHook {
    GlobalTeamPool* pool = nullptr;
    explicit TeamPoolExitHook(GlobalTeamPool* p) noexcept : pool(p) {}
    ~TeamPoolExitHook() noexcept {
        if (pool) pool->shutdown_for_process_exit();
    }
};

[[nodiscard]] inline GlobalTeamPool& global_team_pool() noexcept {
    alignas(GlobalTeamPool) static u8 s_storage[sizeof(GlobalTeamPool)];
    static GlobalTeamPool* s_pool = ::new (static_cast<void*>(s_storage)) GlobalTeamPool();
    static TeamPoolExitHook s_exit_hook(s_pool);
    keel::unused(s_exit_hook);
    return *s_pool;
}

#endif // !KEEL_TP_BACKEND_NONE

} // namespace detail::tp

bool in_parallel_region() noexcept { return detail::tp::t_in_parallel; }

void parallel_team(u32 num_threads, FunctionRef<void(u32 tid, u32 num_threads, TeamBarrier& barrier)> fn) noexcept {
    if (!fn) return;
#if defined(KEEL_TP_BACKEND_NONE)
    keel::unused(num_threads);
    detail::tp::InParallelGuard guard;
    TeamBarrier single(1u);
    fn(0u, 1u, single);
#else
    detail::tp::global_team_pool().run(num_threads, fn);
#endif
}

u32 hardware_concurrency() noexcept {
#if defined(KEEL_TP_BACKEND_NONE)
    return 1u;
#elif defined(KEEL_TP_BACKEND_WIN32)
    SYSTEM_INFO sysinfo{};
    GetSystemInfo(&sysinfo);
    return sysinfo.dwNumberOfProcessors > 0 ? as<u32>(sysinfo.dwNumberOfProcessors) : 1u;
#else
    const long n = ::sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? as<u32>(n) : 1u;
#endif
}

struct ThreadPool::Impl {
#if !defined(KEEL_TP_BACKEND_NONE)
    struct WorkerArg {
        Impl* pool = nullptr;
        u32 worker_id = 0; // 1 .. num_workers - 1
    };

    Allocator* alloc = nullptr;
    detail::tp::ThreadHandle* threads = nullptr;
    WorkerArg* args = nullptr;
    u32 spawned_threads = 0;
    u32 allocated_threads = 0;

    detail::tp::Mutex submit_mu{};
    detail::tp::Mutex mu{};
    detail::tp::CondVar cv_start{};
    detail::tp::CondVar cv_done{};

    FunctionRef<void(usize, usize)> task_fn{};
    usize task_count = 0;
    u32 active = 0;
    Atomic<u32> remaining{0u};
    Atomic<u64> epoch{0ULL};
    Atomic<u32> shutdown{0u};

#if KEEL_HAS_EXCEPTIONS
    std::exception_ptr captured_ex{};
#endif

    void worker_loop(u32 id) noexcept {
        u64 seen_epoch = 0;
        for (;;) {
            FunctionRef<void(usize, usize)> fn{};
            usize n = 0;
            u32 k = 0;

            for (u32 spin = 0; spin < 2000; ++spin) {
                if (shutdown.load(MemoryOrder::Acquire) != 0u ||
                    epoch.load(MemoryOrder::Acquire) != seen_epoch) {
                    break;
                }
                cpu_pause();
            }

            {
                detail::tp::LockGuard lk(mu);
                while (shutdown.load(MemoryOrder::Acquire) == 0u &&
                       epoch.load(MemoryOrder::Acquire) == seen_epoch) {
                    cv_start.wait(mu);
                }
                if (shutdown.load(MemoryOrder::Acquire) != 0u) {
                    return;
                }
                seen_epoch = epoch.load(MemoryOrder::Relaxed);
                if (id >= active) {
                    continue;
                }
                fn = task_fn;
                n = task_count;
                k = active;
            }

            const usize chunk = (n + as<usize>(k) - 1) / as<usize>(k);
            const usize start = as<usize>(id) * chunk;
            const usize end = (start + chunk < n) ? (start + chunk) : n;

            if (start < end) {
                detail::tp::InParallelGuard in_pool_guard;
#if KEEL_HAS_EXCEPTIONS
                try {
                    fn(start, end);
                } catch (...) {
                    detail::tp::LockGuard lk(mu);
                    if (!captured_ex) {
                        captured_ex = std::current_exception();
                    }
                }
#else
                fn(start, end);
#endif
            }

            if (remaining.fetch_sub(1u, MemoryOrder::AcqRel) == 1u) {
                detail::tp::LockGuard lk(mu);
                cv_done.notify_one();
            }
        }
    }

#if defined(KEEL_TP_BACKEND_WIN32)
    static DWORD WINAPI thread_entry(LPVOID param) noexcept {
        auto* warg = static_cast<WorkerArg*>(param);
        warg->pool->worker_loop(warg->worker_id);
        return 0;
    }
#else
    static void* thread_entry(void* param) noexcept {
        auto* warg = static_cast<WorkerArg*>(param);
        warg->pool->worker_loop(warg->worker_id);
        return nullptr;
    }
#endif
#endif // !KEEL_TP_BACKEND_NONE
};

struct ThreadPool::ExitHook {
    ThreadPool* pool = nullptr;
    explicit ExitHook(ThreadPool* p) noexcept : pool(p) {}
    ~ExitHook() noexcept {
        if (pool) pool->shutdown_for_process_exit();
    }
};

void ThreadPool::shutdown_for_process_exit() noexcept {
#if !defined(KEEL_TP_BACKEND_NONE)
    if (!m_impl) return;
#if defined(KEEL_TP_BACKEND_WIN32)
    m_impl->shutdown.store(1u, MemoryOrder::SeqCst);
    for (u32 i = 0; i < m_impl->spawned_threads; ++i) {
        if (m_impl->threads[i] != nullptr) {
            CloseHandle(m_impl->threads[i]);
            m_impl->threads[i] = nullptr;
        }
    }
#else
    m_impl->submit_mu.acquire();
    if (m_impl->shutdown.exchange(1u, MemoryOrder::SeqCst) == 0u) {
        {
            detail::tp::LockGuard lk(m_impl->mu);
            m_impl->epoch.fetch_add(1ULL, MemoryOrder::Release);
        }
        m_impl->cv_start.notify_all();
        for (u32 i = 0; i < m_impl->spawned_threads; ++i) {
            pthread_join(m_impl->threads[i], nullptr);
        }
    }
    m_impl->submit_mu.release();
#endif
#endif
}

ThreadPool& ThreadPool::global() {
    alignas(ThreadPool) static u8 s_storage[sizeof(ThreadPool)];
    static ThreadPool* s_pool = ::new (static_cast<void*>(s_storage)) ThreadPool(0, default_allocator());
    static ExitHook s_exit_hook(s_pool);
    keel::unused(s_exit_hook);
    return *s_pool;
}

ThreadPool::ThreadPool(u32 num_workers, Allocator* alloc)
    : m_alloc(alloc ? alloc : default_allocator()) {
    const u32 target = (num_workers == 0) ? sys_available_cpu_count() : num_workers;
#if defined(KEEL_TP_BACKEND_NONE)
    keel::unused(target);
    m_num_workers = 1;
#else
    if (target <= 1) {
        m_num_workers = 1;
        return;
    }

    const u32 bg_count = target - 1;
    void* mem = m_alloc->try_alloc_bytes(sizeof(Impl), alignof(Impl));
    if (!mem) {
        m_num_workers = 1;
        return;
    }
    m_impl = ::new (mem) Impl{};
    m_impl->alloc = m_alloc;

    m_impl->threads = static_cast<detail::tp::ThreadHandle*>(
        m_alloc->try_alloc_bytes(sizeof(detail::tp::ThreadHandle) * bg_count, alignof(detail::tp::ThreadHandle)));
    m_impl->args = static_cast<Impl::WorkerArg*>(
        m_alloc->try_alloc_bytes(sizeof(Impl::WorkerArg) * bg_count, alignof(Impl::WorkerArg)));

    if (!m_impl->threads || !m_impl->args) {
        if (m_impl->threads) {
            m_alloc->free_bytes(m_impl->threads, sizeof(detail::tp::ThreadHandle) * bg_count,
                                alignof(detail::tp::ThreadHandle));
        }
        if (m_impl->args) {
            m_alloc->free_bytes(m_impl->args, sizeof(Impl::WorkerArg) * bg_count, alignof(Impl::WorkerArg));
        }
        m_impl->~Impl();
        m_alloc->free_bytes(m_impl, sizeof(Impl), alignof(Impl));
        m_impl = nullptr;
        m_num_workers = 1;
        return;
    }

    u32 spawned = 0;
    for (u32 i = 0; i < bg_count; ++i) {
        m_impl->args[i].pool = m_impl;
        m_impl->args[i].worker_id = i + 1;
#if defined(KEEL_TP_BACKEND_WIN32)
        HANDLE h = CreateThread(nullptr, 0, &Impl::thread_entry, &m_impl->args[i], 0, nullptr);
        if (!h) break;
        m_impl->threads[i] = h;
#else
        if (pthread_create(&m_impl->threads[i], nullptr, &Impl::thread_entry, &m_impl->args[i]) != 0) {
            break;
        }
#endif
        ++spawned;
    }

    m_impl->spawned_threads = spawned;
    m_impl->allocated_threads = bg_count;
    if (spawned == 0) {
        m_alloc->free_bytes(m_impl->threads, sizeof(detail::tp::ThreadHandle) * bg_count,
                            alignof(detail::tp::ThreadHandle));
        m_alloc->free_bytes(m_impl->args, sizeof(Impl::WorkerArg) * bg_count, alignof(Impl::WorkerArg));
        m_impl->~Impl();
        m_alloc->free_bytes(m_impl, sizeof(Impl), alignof(Impl));
        m_impl = nullptr;
        m_num_workers = 1;
        return;
    }

    m_num_workers = spawned + 1;
#endif
}

ThreadPool::~ThreadPool() noexcept {
#if !defined(KEEL_TP_BACKEND_NONE)
    if (!m_impl) return;
    if (m_impl->shutdown.exchange(1u, MemoryOrder::SeqCst) == 0u) {
        {
            detail::tp::LockGuard lk(m_impl->mu);
            m_impl->epoch.fetch_add(1ULL, MemoryOrder::Release);
        }
        m_impl->cv_start.notify_all();

        for (u32 i = 0; i < m_impl->spawned_threads; ++i) {
#if defined(KEEL_TP_BACKEND_WIN32)
            if (m_impl->threads[i] != nullptr) {
                WaitForSingleObject(m_impl->threads[i], INFINITE);
                CloseHandle(m_impl->threads[i]);
            }
#else
            pthread_join(m_impl->threads[i], nullptr);
#endif
        }
    }

    const u32 alloc_slots = m_impl->allocated_threads;
    m_alloc->free_bytes(m_impl->threads, sizeof(detail::tp::ThreadHandle) * alloc_slots,
                        alignof(detail::tp::ThreadHandle));
    m_alloc->free_bytes(m_impl->args, sizeof(Impl::WorkerArg) * alloc_slots, alignof(Impl::WorkerArg));
    m_impl->~Impl();
    m_alloc->free_bytes(m_impl, sizeof(Impl), alignof(Impl));
    m_impl = nullptr;
#endif
}

void ThreadPool::run(usize count, FunctionRef<void(usize begin, usize end)> fn, u32 max_workers) {
    if (count == 0 || !fn) return;

#if defined(KEEL_TP_BACKEND_NONE)
    keel::unused(max_workers);
    detail::tp::InParallelGuard in_pool_guard;
    fn(0, count);
#else
    if (detail::tp::t_in_parallel || !m_impl || m_impl->shutdown.load(MemoryOrder::Acquire) != 0u) {
        detail::tp::InParallelGuard in_pool_guard;
        fn(0, count);
        return;
    }

    u32 k = m_num_workers;
    if (max_workers > 0 && max_workers < k) {
        k = max_workers;
    }
    if (as<usize>(k) > count) {
        k = as<u32>(count);
    }
    if (k <= 1) {
        detail::tp::InParallelGuard in_pool_guard;
        fn(0, count);
        return;
    }

    m_impl->submit_mu.acquire();
    if (m_impl->shutdown.load(MemoryOrder::Acquire) != 0u) {
        m_impl->submit_mu.release();
        detail::tp::InParallelGuard in_pool_guard;
        fn(0, count);
        return;
    }

    {
        detail::tp::LockGuard lk(m_impl->mu);
        m_impl->task_fn = fn;
        m_impl->task_count = count;
        m_impl->active = k;
        m_impl->remaining.store(k - 1, MemoryOrder::Release);
        m_impl->epoch.fetch_add(1ULL, MemoryOrder::Release);
    }
    m_impl->cv_start.notify_all();

    const usize chunk = (count + as<usize>(k) - 1) / as<usize>(k);
    const usize end0 = (chunk < count) ? chunk : count;
    if (end0 > 0) {
        detail::tp::InParallelGuard in_pool_guard;
#if KEEL_HAS_EXCEPTIONS
        try {
            fn(0, end0);
        } catch (...) {
            detail::tp::LockGuard lk(m_impl->mu);
            if (!m_impl->captured_ex) {
                m_impl->captured_ex = std::current_exception();
            }
        }
#else
        fn(0, end0);
#endif
    }

    for (u32 spin = 0; spin < 2000; ++spin) {
        if (m_impl->remaining.load(MemoryOrder::Acquire) == 0u) break;
        cpu_pause();
    }

#if KEEL_HAS_EXCEPTIONS
    std::exception_ptr ex{};
#endif
    {
        detail::tp::LockGuard lk(m_impl->mu);
        while (m_impl->remaining.load(MemoryOrder::Acquire) != 0u) {
            m_impl->cv_done.wait(m_impl->mu);
        }
        m_impl->active = 0;
        m_impl->task_fn = nullptr;
        m_impl->task_count = 0;
#if KEEL_HAS_EXCEPTIONS
        ex = static_cast<std::exception_ptr&&>(m_impl->captured_ex);
        m_impl->captured_ex = nullptr;
#endif
    }

    m_impl->submit_mu.release();

#if KEEL_HAS_EXCEPTIONS
    if (ex) {
        std::rethrow_exception(ex);
    }
#endif
#endif
}

} // namespace keel

#undef KEEL_TP_BACKEND_NONE
#undef KEEL_TP_BACKEND_WIN32
#undef KEEL_TP_BACKEND_POSIX
