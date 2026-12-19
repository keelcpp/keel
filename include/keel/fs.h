#pragma once

#include "keel/array.h"
#include "keel/function_ref.h"
#include "keel/io.h"
#include "keel/result.h"
#include "keel/string.h"

namespace keel {

// Stack-first UTF-8 path buffer (255 inline bytes before spilling to Allocator*).
using PathBuf = SmallString<256>;

// Platform native path separator ('\\' on Win32, '/' elsewhere), PATH list separator (';' / ':'),
// and native text line ending ("\r\n" / "\n").
[[nodiscard]] constexpr char fs_native_sep() noexcept {
#if defined(_WIN32)
    return '\\';
#else
    return '/';
#endif
}

[[nodiscard]] constexpr char fs_path_list_sep() noexcept {
#if defined(_WIN32)
    return ';';
#else
    return ':';
#endif
}

[[nodiscard]] constexpr StringRef fs_line_ending() noexcept {
#if defined(_WIN32)
    return "\r\n";
#else
    return "\n";
#endif
}

// Pure UTF-8 string path manipulation (paths always use `/` separator across all platforms).
[[nodiscard]] StringRef path_dirname(StringRef path) noexcept;
[[nodiscard]] StringRef path_basename(StringRef path) noexcept;
[[nodiscard]] StringRef path_stem(StringRef path) noexcept;
[[nodiscard]] StringRef path_extension(StringRef path) noexcept;
[[nodiscard]] bool path_is_absolute(StringRef path) noexcept;

void path_append(String& base, StringRef seg);

namespace detail {
template <usize N> void path_append_small(SmallString<N>& base, StringRef seg) {
    if (seg.empty()) {
        for (usize i = 0; i < base.size(); ++i) {
            if (base[i] == '\\') base[i] = '/';
        }
        return;
    }
    const char* cur = base.data();
    if (seg.data() >= cur && seg.data() <= cur + base.size()) {
        const usize off = as<usize>(seg.data() - cur);
        const usize len = seg.size();
        base.reserve(base.size() + 1 + len);
        seg = StringRef(base.data() + off, len);
    }
    if (base.empty() || path_is_absolute(seg)) {
        base.assign(seg);
    } else {
        base.reserve(base.size() + 1 + seg.size());
        const char last = base.back();
        if (last != '/' && last != '\\') {
            base.push_back('/');
        }
        usize seg_start = 0;
        while (seg_start < seg.size() && (seg[seg_start] == '/' || seg[seg_start] == '\\')) {
            ++seg_start;
        }
        base.append(seg.substr(seg_start));
    }
    for (usize i = 0; i < base.size(); ++i) {
        if (base[i] == '\\') base[i] = '/';
    }
}
} // namespace detail

template <usize N> void path_append(SmallString<N>& base, StringRef seg) {
    detail::path_append_small(base, seg);
}

// Overwrites `out` with `a` joined with `b` using `/` separators (safe if `a` or `b` aliases `out`).
// Prefer `path_join_buf(...)` for zero-heap value-returning stack buffers (`PathBuf`).
void path_join_into(StringRef a, StringRef b, String& out);

template <usize N> void path_join_into(StringRef a, StringRef b, SmallString<N>& out) {
    const char* cur = out.data();
    const usize cur_len = out.size();
    const bool a_aliases = a.data() >= cur && a.data() <= cur + cur_len;
    const bool b_aliases = b.data() >= cur && b.data() <= cur + cur_len;
    if (a_aliases || b_aliases) {
        PathBuf tmp;
        path_join_into(a, b, tmp);
        out.assign(tmp.as_ref());
        return;
    }
    out.clear();
    if (b.empty()) {
        out.append(a);
    } else if (a.empty() || path_is_absolute(b)) {
        out.append(b);
    } else {
        out.reserve(a.size() + 1 + b.size());
        out.append(a);
        const char last = a.back();
        if (last != '/' && last != '\\') {
            out.push_back('/');
        }
        usize b_start = 0;
        while (b_start < b.size() && (b[b_start] == '/' || b[b_start] == '\\')) {
            ++b_start;
        }
        out.append(b.substr(b_start));
    }
    for (usize i = 0; i < out.size(); ++i) {
        if (out[i] == '\\') out[i] = '/';
    }
}

[[nodiscard]] inline PathBuf path_join_buf(StringRef a, StringRef b, Allocator* alloc = nullptr) {
    PathBuf out(alloc);
    path_join_into(a, b, out);
    return out;
}

[[nodiscard]] inline PathBuf path_join_buf(StringRef a, StringRef b, StringRef c, Allocator* alloc = nullptr) {
    PathBuf out(alloc);
    path_join_into(a, b, out);
    path_append(out, c);
    return out;
}

[[nodiscard]] inline PathBuf path_join_buf(
    StringRef a,
    StringRef b,
    StringRef c,
    StringRef d,
    Allocator* alloc = nullptr
) {
    PathBuf out(alloc);
    path_join_into(a, b, out);
    path_append(out, c);
    path_append(out, d);
    return out;
}

[[nodiscard]] PathBuf path_join_parts_buf(ArrayRef<StringRef> parts, Allocator* alloc = nullptr);

[[nodiscard]] String path_join(StringRef a, StringRef b, Allocator* alloc = nullptr);
[[nodiscard]] String path_join(StringRef a, StringRef b, StringRef c, Allocator* alloc = nullptr);
[[nodiscard]] String path_join(StringRef a, StringRef b, StringRef c, StringRef d, Allocator* alloc = nullptr);
[[nodiscard]] String path_join_parts(ArrayRef<StringRef> parts, Allocator* alloc = nullptr);

void path_normalize_into(StringRef path, String& out);
void path_normalize_into(StringRef path, PathBuf& out);

template <usize N>
    requires(N != 256)
void path_normalize_into(StringRef path, SmallString<N>& out) {
    PathBuf tmp(out.allocator());
    path_normalize_into(path, tmp);
    out.assign(tmp.as_ref());
}

[[nodiscard]] PathBuf path_normalize_buf(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] String path_normalize(StringRef path, Allocator* alloc = nullptr);

struct FileStat {
    u64 size = 0;
    i64 mtime_ns = 0; // Modification time in nanoseconds since Unix epoch
    bool is_dir = false;
    bool is_file = false;
};

struct DirEntry {
    StringRef name{};
    StringRef full_path{};
    bool is_dir = false;
    bool is_file = false;
};

[[nodiscard]] bool fs_exists(StringRef path) noexcept;
[[nodiscard]] bool fs_is_dir(StringRef path) noexcept;
[[nodiscard]] bool fs_is_file(StringRef path) noexcept;
[[nodiscard]] Result<FileStat> fs_stat(StringRef path) noexcept;

[[nodiscard]] Result<Array<u8>> fs_read_file(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_read_text(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] Error fs_write_file(StringRef path, ByteRef data) noexcept;
[[nodiscard]] Error fs_write_text(StringRef path, StringRef text) noexcept;

// Atomically replaces `path` by writing to a unique sibling temp file, flushing to disk (`fsync`/
// `FlushFileBuffers`), and atomically renaming into place. Cleans up the temp file on failure.
[[nodiscard]] Error fs_write_file_atomic(StringRef path, ByteRef data) noexcept;
[[nodiscard]] Error fs_write_text_atomic(StringRef path, StringRef text) noexcept;

[[nodiscard]] Error fs_create_dir(StringRef path) noexcept;
[[nodiscard]] Error fs_create_dirs(StringRef path) noexcept;
[[nodiscard]] Error fs_remove(StringRef path) noexcept;
[[nodiscard]] Error fs_remove_all(StringRef path) noexcept;
[[nodiscard]] Error fs_rename(StringRef from, StringRef to) noexcept;
[[nodiscard]] Error fs_copy_file(StringRef from, StringRef to) noexcept;
[[nodiscard]] Error fs_set_mtime_now(StringRef path) noexcept;

[[nodiscard]] Result<String> fs_current_dir(Allocator* alloc = nullptr);
[[nodiscard]] Error fs_set_current_dir(StringRef path) noexcept;
[[nodiscard]] Result<String> fs_temp_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_create_temp_dir(StringRef prefix = "keel_", Allocator* alloc = nullptr);

// Atomically created & opened unique temporary file (eliminates TOCTOU races).
struct TempFile {
    File file;
    String path;
};
[[nodiscard]] Result<TempFile> fs_create_temp_file(StringRef prefix = "keel_", Allocator* alloc = nullptr);

// Filesystem volume capacity & free space at `path`.
struct DiskSpace {
    u64 total_bytes = 0;     // Total capacity of the filesystem
    u64 free_bytes = 0;      // Total unallocated bytes (including root/reserved blocks)
    u64 available_bytes = 0; // Bytes available to the calling non-privileged user
};
[[nodiscard]] Result<DiskSpace> fs_disk_space(StringRef path) noexcept;

// Symbolic link inspection, creation, and resolution.
[[nodiscard]] bool fs_is_symlink(StringRef path) noexcept;
[[nodiscard]] Error fs_create_symlink(StringRef target, StringRef link_path) noexcept;
[[nodiscard]] Result<String> fs_read_symlink(StringRef link_path, Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_home_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_config_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_data_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_cache_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_exe_path(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_exe_dir(Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_absolute(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_realpath(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] Result<String> fs_weakly_canonical(StringRef raw_path, Allocator* alloc = default_allocator());
[[nodiscard]] bool fs_is_strict_subpath(StringRef parent_dir, StringRef candidate_path);

// Returns true if both paths exist and resolve to the exact same underlying filesystem object
// (`FILE_ID_INFO` / `BY_HANDLE_FILE_INFORMATION` on Win32; `st_dev` + `st_ino` on POSIX).
[[nodiscard]] bool fs_same_file(StringRef a, StringRef b) noexcept;

// Iterates immediate entries in `dir_path` (excluding `.` and `..`). Return false from `callback` to stop early.
[[nodiscard]] Error fs_read_dir(StringRef dir_path, FunctionRef<bool(const DirEntry&)> callback);

// Recursively walks `dir_path` (without following directory symlinks/reparse points). Return false to stop early.
[[nodiscard]] Error fs_walk_dir(StringRef dir_path, FunctionRef<bool(const DirEntry&)> callback);

// Validates a single entry basename (not a path). Returns empty StringRef when valid, or an error description.
[[nodiscard]] StringRef path_validate_filename(StringRef name) noexcept;

// Suggests the first collision-free default basename inside `target_dir`
// (e.g. "script1.m", "script2.m" when `always_number_first == true`, or
// "new_folder", "new_folder2" when `always_number_first == false`).
[[nodiscard]] String path_suggest_default_name(
    StringRef target_dir,
    StringRef base_stem,
    StringRef ext = {},
    bool always_number_first = true,
    Allocator* alloc = nullptr
);

// Resolves a collision-free normalized destination path inside `target_dir` (`foo.m` -> `foo_copy.m` -> `foo_copy2.m`).
[[nodiscard]] String path_build_unique_copy(
    StringRef target_dir,
    StringRef entry_name,
    bool is_dir,
    Allocator* alloc = nullptr
);

struct CopyTreeOptions {
    bool overwrite_existing = false;
};

// Recursively copies directory `src_dir` to `dst_dir` using a snapshot-first manifest with cycle prevention.
[[nodiscard]] Error fs_copy_tree(
    StringRef src_dir,
    StringRef dst_dir,
    CopyTreeOptions opts = {}
);

// Non-destructive move: atomic rename with transparent cross-volume copy+remove fallback and cycle prevention.
[[nodiscard]] Error fs_move(StringRef from, StringRef to);

} // namespace keel
