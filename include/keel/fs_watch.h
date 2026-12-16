#pragma once

#include "keel/core.h"
#include "keel/error.h"
#include "keel/function_ref.h"
#include "keel/memory.h"
#include "keel/result.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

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

} // namespace keel
