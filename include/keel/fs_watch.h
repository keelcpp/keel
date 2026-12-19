#pragma once

#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/error.h"
#include "keel/function.h"
#include "keel/function_ref.h"
#include "keel/memory.h"
#include "keel/result.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"
#include "keel/sync.h"
#include "keel/thread.h"

namespace keel {

enum class WatchEventKind : u8 {
    Added = 0,
    Modified,
    Removed,
    Renamed
};

struct WatchEvent {
    WatchEventKind kind = WatchEventKind::Modified;
    StringRef path{}; // Valid for the duration of the poll() callback invocation
};

// Cross-platform move-only RAII filesystem directory watcher
// (`inotify` on Linux, `ReadDirectoryChangesW` on Windows, `kqueue` on macOS/BSD).
class FileWatcher {
public:
    FileWatcher() noexcept = default;
    ~FileWatcher() noexcept = default;

    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;

    FileWatcher(FileWatcher&& other) noexcept = default;
    FileWatcher& operator=(FileWatcher&& other) noexcept = default;

    [[nodiscard]] static Result<FileWatcher> create(Allocator* alloc = nullptr);

    // Starts watching `dir_path` (and subdirectories if `recursive == true`).
    [[nodiscard]] Error watch_dir(StringRef dir_path, bool recursive = false);

    // Stops watching `dir_path` (and its watched subdirectories if added recursively).
    [[nodiscard]] Error unwatch_dir(StringRef dir_path) noexcept;

    // Polls for filesystem change events up to `timeout_ms` milliseconds (0 = non-blocking).
    // Invokes `callback` for each observed event; return false from `callback` to stop early.
    [[nodiscard]] Error poll(u64 timeout_ms, FunctionRef<bool(const WatchEvent&)> callback);

    [[nodiscard]] bool is_open() const noexcept { return static_cast<bool>(m_impl); }
    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(m_impl); }

    void close() noexcept { m_impl.reset(); }

private:
    struct Impl;
    SmallPtr<Impl, 80> m_impl;
};

struct CoalescedWatchConfig {
    u64 quiet_gap_ms = 35u;
    u64 max_burst_ms = 120u;
    bool recursive = true;
};

// Background worker-thread directory watcher wrapping `FileWatcher` with TOCTOU-free rebinding,
// quiet-gap / max-burst coalescing, and a thread-safe wake callback.
class CoalescedFileWatcher {
public:
    using WakeFn = Function<void()>;

    explicit CoalescedFileWatcher(CoalescedWatchConfig cfg = {}) noexcept;
    ~CoalescedFileWatcher() noexcept;

    CoalescedFileWatcher(const CoalescedFileWatcher&) = delete;
    CoalescedFileWatcher& operator=(const CoalescedFileWatcher&) = delete;

    void set_wake_callback(WakeFn wake);
    void set_watched_dir(StringRef dir);
    void stop() noexcept;

    [[nodiscard]] bool consume_dirty() noexcept {
        return m_dirty.exchange(false, MemoryOrder::AcqRel);
    }
    void clear_dirty() noexcept {
        m_dirty.store(false, MemoryOrder::Release);
    }

private:
    void trigger_wake() noexcept;
    void worker_loop();

    CoalescedWatchConfig m_cfg{};
    String m_cached_dir{};
    Mutex m_dir_mutex{};
    CondVar m_cv{};
    String m_target_dir{};
    u64 m_target_seq = 0u;

    Mutex m_wake_mutex{};
    WakeFn m_wake{};

    Atomic<bool> m_running{false};
    Atomic<bool> m_stop{false};
    Atomic<bool> m_dirty{false};
    Thread m_thread{};
};

} // namespace keel
