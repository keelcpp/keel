#include "keel/io.h"
#include "keel/arena.h"
#include "keel/small_array.h"
#include "keel/utf8.h"

#include <cstdio>

#if defined(_WIN32)
#include "win32_compat.h"
#else
#include <cerrno>
#include <fcntl.h>
#if !defined(__EMSCRIPTEN__)
#include <sys/file.h>
#include <sys/ioctl.h>
#endif
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace keel {

File file_from_native_handle_internal(i64 handle) noexcept { return File(handle); }

namespace detail {

#if defined(_WIN32)
Error win32_error_to_keel(DWORD err) noexcept {
    switch (err) {
    case ERROR_SUCCESS:
        return Error::ok();
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
        return Error{ErrorCode::NotFound, as<i32>(err)};
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return Error{ErrorCode::PermissionDenied, as<i32>(err)};
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        return Error{ErrorCode::AlreadyExists, as<i32>(err)};
    case ERROR_INVALID_PARAMETER:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
        return Error{ErrorCode::InvalidArgument, as<i32>(err)};
    case ERROR_HANDLE_EOF:
        return Error{ErrorCode::EndOfFile, as<i32>(err)};
    default:
        return Error{ErrorCode::IoError, as<i32>(err)};
    }
}

// Converts UTF-8 path (with `/` or `\`) into null-terminated UTF-16 `wchar_t` buffer in `out`.
bool utf8_path_to_win32_wide(StringRef utf8_path, SmallArray<wchar_t, 260>& out) {
    if (utf8_path.empty() || !utf8_validate(utf8_path)) return false;

    const int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path.data(),
                                         as<int>(utf8_path.size()), nullptr, 0);
    if (wlen <= 0) return false;

    const bool needs_long_prefix = (wlen >= MAX_PATH - 12) && !utf8_path.starts_with("\\\\");
    const usize prefix_len = needs_long_prefix ? 4 : 0;
    out.clear();
    out.reserve(prefix_len + as<usize>(wlen) + 1);
    if (needs_long_prefix) {
        out.push_back(L'\\');
        out.push_back(L'\\');
        out.push_back(L'?');
        out.push_back(L'\\');
    }
    for (int i = 0; i < wlen; ++i) {
        out.push_back(L'\0');
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path.data(), as<int>(utf8_path.size()),
                        out.data() + prefix_len, wlen);
    for (usize i = prefix_len; i < out.size(); ++i) {
        if (out[i] == L'/') out[i] = L'\\';
    }
    out.push_back(L'\0');
    return true;
}

void win32_wide_to_utf8_path(const wchar_t* wstr, usize wlen, String& out) {
    out.clear();
    if (!wstr || wlen == 0) return;
    // Strip `\\?\` prefix if present
    if (wlen >= 4 && wstr[0] == L'\\' && wstr[1] == L'\\' && wstr[2] == L'?' && wstr[3] == L'\\') {
        wstr += 4;
        wlen -= 4;
    }
    const int u8len =
        WideCharToMultiByte(CP_UTF8, 0, wstr, as<int>(wlen), nullptr, 0, nullptr, nullptr);
    if (u8len <= 0) return;
    out.resize(as<usize>(u8len));
    WideCharToMultiByte(CP_UTF8, 0, wstr, as<int>(wlen), out.data(), u8len, nullptr, nullptr);
    for (usize i = 0; i < out.size(); ++i) {
        if (out[i] == '\\') out[i] = '/';
    }
}
#else
Error errno_to_keel(int err) noexcept {
    switch (err) {
    case 0:
        return Error::ok();
    case ENOENT:
        return Error{ErrorCode::NotFound, err};
    case EACCES:
    case EPERM:
        return Error{ErrorCode::PermissionDenied, err};
    case EEXIST:
        return Error{ErrorCode::AlreadyExists, err};
    case EINVAL:
    case ENAMETOOLONG:
        return Error{ErrorCode::InvalidArgument, err};
    case EAGAIN:
#if defined(EWOULDBLOCK) && EWOULDBLOCK != EAGAIN
    case EWOULDBLOCK:
#endif
        return Error{ErrorCode::WouldBlock, err};
    case ENOSYS:
    case ENOTSUP:
        return Error{ErrorCode::NotSupported, err};
    default:
        return Error{ErrorCode::IoError, err};
    }
}
#endif

} // namespace detail

File::~File() noexcept { keel::discard(close()); }

File::File(File&& other) noexcept : m_handle(other.m_handle), m_sticky_error(other.m_sticky_error) {
    other.m_handle = kInvalidHandle;
    other.m_sticky_error = Error::ok();
}

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        keel::discard(close());
        m_handle = other.m_handle;
        m_sticky_error = other.m_sticky_error;
        other.m_handle = kInvalidHandle;
        other.m_sticky_error = Error::ok();
    }
    return *this;
}

Result<File> File::open(StringRef path, FileMode mode) noexcept {
    if (path.empty()) return Error{ErrorCode::InvalidArgument, 0};

#if defined(_WIN32)
    ArenaTemp scratch = get_scratch();
    SmallArray<wchar_t, 260> wpath(scratch.allocator());
    if (!detail::utf8_path_to_win32_wide(path, wpath)) {
        return Error{ErrorCode::InvalidArgument, 0};
    }

    DWORD access = 0;
    DWORD creation = 0;
    switch (mode) {
    case FileMode::Read:
        access = GENERIC_READ;
        creation = OPEN_EXISTING;
        break;
    case FileMode::Write:
        access = GENERIC_WRITE;
        creation = CREATE_ALWAYS;
        break;
    case FileMode::Append:
        access = FILE_APPEND_DATA;
        creation = OPEN_ALWAYS;
        break;
    case FileMode::ReadWrite:
        access = GENERIC_READ | GENERIC_WRITE;
        creation = OPEN_ALWAYS;
        break;
    }

    HANDLE h = CreateFileW(wpath.data(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           creation, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return File(reinterpret_cast<i64>(h));
#else
    ArenaTemp scratch = get_scratch();
    String cpath = String::from(path, scratch.allocator());

    int flags = 0;
    switch (mode) {
    case FileMode::Read:
        flags = O_RDONLY;
        break;
    case FileMode::Write:
        flags = O_WRONLY | O_CREAT | O_TRUNC;
        break;
    case FileMode::Append:
        flags = O_WRONLY | O_CREAT | O_APPEND;
        break;
    case FileMode::ReadWrite:
        flags = O_RDWR | O_CREAT;
        break;
    }
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    const int fd = ::open(cpath.c_str(), flags, 0666);
    if (fd < 0) {
        return detail::errno_to_keel(errno);
    }
    return File(as<i64>(fd));
#endif
}

Result<usize> File::read(MutArrayRef<u8> buf) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (buf.empty()) return usize{0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    const DWORD to_read = (buf.size() > 0x7FFFFFFFu) ? 0x7FFFFFFFu : static_cast<DWORD>(buf.size());
    DWORD bytes_read = 0;
    if (!ReadFile(h, buf.data(), to_read, &bytes_read, nullptr)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return as<usize>(bytes_read);
#else
    const int fd = as<int>(m_handle);
    const ssize_t n = ::read(fd, buf.data(), buf.size());
    if (n < 0) {
        return detail::errno_to_keel(errno);
    }
    return as<usize>(n);
#endif
}

void File::write(ArrayRef<u8> data) noexcept {
    if (m_sticky_error.is_err()) return;
    if (!is_open()) {
        m_sticky_error = Error{ErrorCode::InvalidArgument, 0};
        return;
    }
    if (data.empty()) return;

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    const u8* p = data.data();
    usize rem = data.size();
    while (rem > 0) {
        const DWORD chunk = (rem > 0x7FFFFFFFu) ? 0x7FFFFFFFu : static_cast<DWORD>(rem);
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, nullptr)) {
            m_sticky_error = detail::win32_error_to_keel(GetLastError());
            return;
        }
        p += written;
        rem -= as<usize>(written);
    }
#else
    const int fd = as<int>(m_handle);
    const u8* p = data.data();
    usize rem = data.size();
    while (rem > 0) {
        const ssize_t n = ::write(fd, p, rem);
        if (n < 0) {
            if (errno == EINTR) continue;
            m_sticky_error = detail::errno_to_keel(errno);
            return;
        }
        p += n;
        rem -= as<usize>(n);
    }
#endif
}

Error File::flush() noexcept {
    if (m_sticky_error.is_err()) return m_sticky_error;
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    if (!FlushFileBuffers(h)) {
        m_sticky_error = detail::win32_error_to_keel(GetLastError());
        return m_sticky_error;
    }
    return Error::ok();
#else
    const int fd = as<int>(m_handle);
    if (::fsync(fd) != 0) {
        m_sticky_error = detail::errno_to_keel(errno);
        return m_sticky_error;
    }
    return Error::ok();
#endif
}

Result<i64> File::seek(i64 offset, SeekOrigin origin) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    DWORD method = FILE_BEGIN;
    if (origin == SeekOrigin::Current) method = FILE_CURRENT;
    else if (origin == SeekOrigin::End) method = FILE_END;
    LARGE_INTEGER li_off{};
    li_off.QuadPart = offset;
    LARGE_INTEGER li_new{};
    if (!SetFilePointerEx(h, li_off, &li_new, method)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return as<i64>(li_new.QuadPart);
#else
    const int fd = as<int>(m_handle);
    int whence = SEEK_SET;
    if (origin == SeekOrigin::Current) whence = SEEK_CUR;
    else if (origin == SeekOrigin::End) whence = SEEK_END;
    const off_t pos = ::lseek(fd, static_cast<off_t>(offset), whence);
    if (pos == static_cast<off_t>(-1)) {
        return detail::errno_to_keel(errno);
    }
    return as<i64>(pos);
#endif
}

Result<i64> File::tell() const noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    LARGE_INTEGER zero{};
    LARGE_INTEGER pos{};
    if (!SetFilePointerEx(h, zero, &pos, FILE_CURRENT)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return as<i64>(pos.QuadPart);
#else
    const int fd = as<int>(m_handle);
    const off_t pos = ::lseek(fd, 0, SEEK_CUR);
    if (pos == static_cast<off_t>(-1)) {
        return detail::errno_to_keel(errno);
    }
    return as<i64>(pos);
#endif
}

Result<i64> File::size() const noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return as<i64>(sz.QuadPart);
#else
    const int fd = as<int>(m_handle);
    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        return detail::errno_to_keel(errno);
    }
    return as<i64>(st.st_size);
#endif
}

Error File::resize(u64 new_size) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (new_size > as<u64>(Limits<i64>::kMax)) return Error{ErrorCode::OutOfRange, 0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(m_handle));
    FILE_END_OF_FILE_INFO eof_info{};
    eof_info.EndOfFile.QuadPart = static_cast<LONGLONG>(new_size);
    if (!SetFileInformationByHandle(h, FileEndOfFileInfo, &eof_info, sizeof(eof_info))) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return Error::ok();
#else
    const int fd = as<int>(m_handle);
    for (;;) {
        if (::ftruncate(fd, static_cast<off_t>(new_size)) == 0) {
            return Error::ok();
        }
        if (errno == EINTR) continue;
        return detail::errno_to_keel(errno);
    }
#endif
}

Error File::preallocate(u64 total_bytes) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (total_bytes == 0u) return Error::ok();
    if (total_bytes > as<u64>(Limits<i64>::kMax)) return Error{ErrorCode::OutOfRange, 0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(m_handle));
    FILE_ALLOCATION_INFO alloc_info{};
    alloc_info.AllocationSize.QuadPart = static_cast<LONGLONG>(total_bytes);
    if (!SetFileInformationByHandle(h, FileAllocationInfo, &alloc_info, sizeof(alloc_info))) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return Error::ok();
#elif defined(__linux__) && defined(FALLOC_FL_KEEP_SIZE)
    const int fd = as<int>(m_handle);
    for (;;) {
        if (::fallocate(fd, FALLOC_FL_KEEP_SIZE, 0, static_cast<off_t>(total_bytes)) == 0) {
            return Error::ok();
        }
        if (errno == EINTR) continue;
        if (errno == EOPNOTSUPP || errno == ENOSYS) return Error::ok();
        return detail::errno_to_keel(errno);
    }
#else
    return Error::ok();
#endif
}

Error File::close() noexcept {
    const Error sticky = m_sticky_error;
    m_sticky_error = Error::ok();
    if (!is_open()) return sticky;

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    m_handle = kInvalidHandle;
    if (!CloseHandle(h)) {
        const Error close_err = detail::win32_error_to_keel(GetLastError());
        return sticky.is_err() ? sticky : close_err;
    }
    return sticky;
#else
    const int fd = as<int>(m_handle);
    m_handle = kInvalidHandle;
    if (::close(fd) != 0) {
        const Error close_err = detail::errno_to_keel(errno);
        return sticky.is_err() ? sticky : close_err;
    }
    return sticky;
#endif
}

void stdout_write(StringRef str) noexcept {
    if (!str.empty()) {
        keel::discard(std::fwrite(str.data(), 1, str.size(), stdout));
    }
}

void stderr_write(StringRef str) noexcept {
    if (!str.empty()) {
        keel::discard(std::fwrite(str.data(), 1, str.size(), stderr));
    }
}

void stdout_flush() noexcept { keel::discard(std::fflush(stdout)); }
void stderr_flush() noexcept { keel::discard(std::fflush(stderr)); }

Result<usize> File::pread(u64 offset, MutByteRef buf) const noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (offset > as<u64>(Limits<i64>::kMax)) return Error{ErrorCode::OutOfRange, 0};
    if (buf.empty()) return usize{0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(m_handle));
    const DWORD to_read = (buf.size() > 0x7FFFFFFFu) ? 0x7FFFFFFFu : static_cast<DWORD>(buf.size());
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFULL);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD bytes_read = 0;
    if (!ReadFile(h, buf.data(), to_read, &bytes_read, &ov)) {
        const DWORD e = GetLastError();
        if (e == ERROR_HANDLE_EOF) return usize{0};
        return detail::win32_error_to_keel(e);
    }
    return as<usize>(bytes_read);
#else
    const int fd = as<int>(m_handle);
    for (;;) {
        const ssize_t n = ::pread(fd, buf.data(), buf.size(), static_cast<off_t>(offset));
        if (n < 0) {
            if (errno == EINTR) continue;
            return detail::errno_to_keel(errno);
        }
        return as<usize>(n);
    }
#endif
}

Result<usize> File::pwrite(u64 offset, ByteRef data) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (offset > as<u64>(Limits<i64>::kMax)) return Error{ErrorCode::OutOfRange, 0};
    if (data.empty()) return usize{0};

#if defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(m_handle));
    usize total = 0;
    while (total < data.size()) {
        const usize rem = data.size() - total;
        const DWORD chunk = (rem > 0x7FFFFFFFu) ? 0x7FFFFFFFu : static_cast<DWORD>(rem);
        OVERLAPPED ov{};
        const u64 uoff = offset + static_cast<u64>(total);
        ov.Offset = static_cast<DWORD>(uoff & 0xFFFFFFFFULL);
        ov.OffsetHigh = static_cast<DWORD>(uoff >> 32);
        DWORD written = 0;
        if (!WriteFile(h, data.data() + total, chunk, &written, &ov)) {
            return detail::win32_error_to_keel(GetLastError());
        }
        if (written == 0) return Error{ErrorCode::IoError, 0};
        total += as<usize>(written);
    }
    return total;
#else
    const int fd = as<int>(m_handle);
    usize total = 0;
    while (total < data.size()) {
        const ssize_t n =
            ::pwrite(fd, data.data() + total, data.size() - total, static_cast<off_t>(offset + as<u64>(total)));
        if (n < 0) {
            if (errno == EINTR) continue;
            return detail::errno_to_keel(errno);
        }
        if (n == 0) return Error{ErrorCode::IoError, 0};
        total += as<usize>(n);
    }
    return total;
#endif
}

namespace detail::io_lock_impl {

inline Error do_file_lock(i64 handle, FileLockMode mode, bool non_blocking) noexcept {
#if defined(__EMSCRIPTEN__)
    keel::unused(handle, mode, non_blocking);
    return Error{ErrorCode::NotSupported, 0};
#elif defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(handle));
    DWORD flags = 0;
    if (mode == FileLockMode::Exclusive) flags |= LOCKFILE_EXCLUSIVE_LOCK;
    if (non_blocking) flags |= LOCKFILE_FAIL_IMMEDIATELY;
    OVERLAPPED ov{};
    if (!LockFileEx(h, flags, 0, MAXDWORD, MAXDWORD, &ov)) {
        const DWORD e = GetLastError();
        if (non_blocking && e == ERROR_LOCK_VIOLATION) {
            return Error{ErrorCode::WouldBlock, as<i32>(e)};
        }
        return detail::win32_error_to_keel(e);
    }
    return Error::ok();
#else
    const int fd = as<int>(handle);
    int op = (mode == FileLockMode::Exclusive) ? LOCK_EX : LOCK_SH;
    if (non_blocking) op |= LOCK_NB;
    for (;;) {
        if (::flock(fd, op) == 0) return Error::ok();
        if (errno == EINTR) continue;
        return detail::errno_to_keel(errno);
    }
#endif
}

} // namespace detail::io_lock_impl

Error File::lock(FileLockMode mode) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    return detail::io_lock_impl::do_file_lock(m_handle, mode, false);
}

Error File::try_lock(FileLockMode mode) noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
    return detail::io_lock_impl::do_file_lock(m_handle, mode, true);
}

Error File::unlock() noexcept {
    if (!is_open()) return Error{ErrorCode::InvalidArgument, 0};
#if defined(__EMSCRIPTEN__)
    return Error{ErrorCode::NotSupported, 0};
#elif defined(_WIN32)
    HANDLE h = reinterpret_cast<HANDLE>(static_cast<isize>(m_handle));
    OVERLAPPED ov{};
    if (!UnlockFileEx(h, 0, MAXDWORD, MAXDWORD, &ov)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    return Error::ok();
#else
    const int fd = as<int>(m_handle);
    for (;;) {
        if (::flock(fd, LOCK_UN) == 0) return Error::ok();
        if (errno == EINTR) continue;
        return detail::errno_to_keel(errno);
    }
#endif
}

Result<usize> stdin_read(MutArrayRef<u8> buf) noexcept {
    if (buf.empty()) return usize{0};
#if defined(_WIN32)
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE) return Error{ErrorCode::IoError, 0};
    const DWORD to_read = (buf.size() > 0x7FFFFFFFu) ? 0x7FFFFFFFu : static_cast<DWORD>(buf.size());
    DWORD nread = 0;
    if (!ReadFile(h, buf.data(), to_read, &nread, nullptr)) {
        const DWORD e = GetLastError();
        if (e == ERROR_BROKEN_PIPE || e == ERROR_HANDLE_EOF) return usize{0};
        return detail::win32_error_to_keel(e);
    }
    return as<usize>(nread);
#else
    for (;;) {
        const ssize_t n = ::read(STDIN_FILENO, buf.data(), buf.size());
        if (n < 0) {
            if (errno == EINTR) continue;
            return detail::errno_to_keel(errno);
        }
        return as<usize>(n);
    }
#endif
}

bool is_tty(StdStream stream) noexcept {
#if defined(__EMSCRIPTEN__)
    keel::unused(stream);
    return false;
#elif defined(_WIN32)
    DWORD id = STD_OUTPUT_HANDLE;
    if (stream == StdStream::Stdin) id = STD_INPUT_HANDLE;
    else if (stream == StdStream::Stderr) id = STD_ERROR_HANDLE;
    HANDLE h = GetStdHandle(id);
    if (!h || h == INVALID_HANDLE_VALUE) return false;
    DWORD mode = 0;
    return GetConsoleMode(h, &mode) != 0;
#else
    int fd = STDOUT_FILENO;
    if (stream == StdStream::Stdin) fd = STDIN_FILENO;
    else if (stream == StdStream::Stderr) fd = STDERR_FILENO;
    return ::isatty(fd) != 0;
#endif
}

Optional<TerminalSize> terminal_size(StdStream stream) noexcept {
#if defined(__EMSCRIPTEN__)
    keel::unused(stream);
    return kNullOpt;
#elif defined(_WIN32)
    DWORD id = STD_OUTPUT_HANDLE;
    if (stream == StdStream::Stdin) id = STD_INPUT_HANDLE;
    else if (stream == StdStream::Stderr) id = STD_ERROR_HANDLE;
    HANDLE h = GetStdHandle(id);
    if (!h || h == INVALID_HANDLE_VALUE) return kNullOpt;
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!GetConsoleScreenBufferInfo(h, &csbi)) return kNullOpt;
    const i32 cols = as<i32>(csbi.srWindow.Right) - as<i32>(csbi.srWindow.Left) + 1;
    const i32 rows = as<i32>(csbi.srWindow.Bottom) - as<i32>(csbi.srWindow.Top) + 1;
    if (cols <= 0 || rows <= 0) return kNullOpt;
    return TerminalSize{as<u32>(cols), as<u32>(rows)};
#else
    int fd = STDOUT_FILENO;
    if (stream == StdStream::Stdin) fd = STDIN_FILENO;
    else if (stream == StdStream::Stderr) fd = STDERR_FILENO;
    struct winsize ws{};
    if (::ioctl(fd, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0 || ws.ws_row == 0) {
        return kNullOpt;
    }
    return TerminalSize{as<u32>(ws.ws_col), as<u32>(ws.ws_row)};
#endif
}

bool terminal_enable_ansi() noexcept {
#if defined(__EMSCRIPTEN__)
    return false;
#elif defined(_WIN32)
    keel::discard(SetConsoleOutputCP(CP_UTF8));
    keel::discard(SetConsoleCP(CP_UTF8));
    static constexpr DWORD kEnableVtProcessing = 0x0004u;
    bool ok_any = false;
    const DWORD handles[2] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (usize i = 0; i < 2; ++i) {
        HANDLE h = GetStdHandle(handles[i]);
        if (!h || h == INVALID_HANDLE_VALUE) continue;
        DWORD mode = 0;
        if (GetConsoleMode(h, &mode)) {
            if (SetConsoleMode(h, mode | kEnableVtProcessing)) {
                ok_any = true;
            }
        }
    }
    return ok_any;
#else
    return is_tty(StdStream::Stdout) || is_tty(StdStream::Stderr);
#endif
}

Result<FileReader> FileReader::open(StringRef path) noexcept {
    KEEL_TRY_ASSIGN(File file, File::open(path, FileMode::Read));
    KEEL_TRY_ASSIGN(i64 sz, file.size());
    if (sz < 0) return Error{ErrorCode::IoError, 0};
    return FileReader(keel::move(file), as<u64>(sz));
}

Result<usize> FileReader::read_at(u64 offset, MutArrayRef<u8> buf) const noexcept {
    if (!m_file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (buf.empty() || offset >= m_size) return usize{0};
    const u64 max_i64 = as<u64>(Limits<i64>::kMax);
    if (offset > max_i64) return Error{ErrorCode::OutOfRange, 0};

    usize total = 0;
    while (total < buf.size()) {
        const u64 cur = offset + as<u64>(total);
        if (cur >= m_size) break;
        if (cur > max_i64) return Error{ErrorCode::OutOfRange, 0};
        const u64 rem_file = m_size - cur;
        const usize rem_buf = buf.size() - total;
        const usize to_read = (as<u64>(rem_buf) < rem_file) ? rem_buf : as<usize>(rem_file);
        auto res = m_file.pread(cur, MutByteRef(buf.data() + total, to_read));
        if (res.is_err()) return res.error();
        if (res.value() == 0) break;
        total += res.value();
    }
    return total;
}

BufferedFileWriter::~BufferedFileWriter() noexcept { keel::discard(close()); }

BufferedFileWriter::BufferedFileWriter(BufferedFileWriter&& other) noexcept
    : m_file(keel::move(other.m_file)),
      m_buf(keel::move(other.m_buf)),
      m_buffered(other.m_buffered),
      m_pos(other.m_pos) {
    other.m_buffered = 0;
    other.m_pos = 0;
}

BufferedFileWriter& BufferedFileWriter::operator=(BufferedFileWriter&& other) noexcept {
    if (this != &other) {
        keel::discard(close());
        m_file = keel::move(other.m_file);
        m_buf = keel::move(other.m_buf);
        m_buffered = other.m_buffered;
        m_pos = other.m_pos;
        other.m_buffered = 0;
        other.m_pos = 0;
    }
    return *this;
}

Result<BufferedFileWriter> BufferedFileWriter::open(StringRef path, usize buffer_bytes, Allocator* alloc) {
    KEEL_TRY_ASSIGN(File file, File::open(path, FileMode::Write));
    return from_file(keel::move(file), buffer_bytes, alloc);
}

Result<BufferedFileWriter> BufferedFileWriter::from_file(File&& file, usize buffer_bytes, Allocator* alloc) {
    if (!file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    KEEL_TRY_ASSIGN(i64 cur, file.tell());
    if (cur < 0) return Error{ErrorCode::IoError, 0};
    const usize cap = (buffer_bytes >= 4096u) ? buffer_bytes : usize{4096};
    Array<u8> buf(cap, u8{0}, alloc);
    return BufferedFileWriter(keel::move(file), keel::move(buf), as<u64>(cur));
}

Error BufferedFileWriter::flush_buffer_only() noexcept {
    if (m_buffered == 0) return m_file.sticky_error();
    if (!m_file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    m_file.write(ByteRef(m_buf.data(), m_buffered));
    m_buffered = 0;
    return m_file.sticky_error();
}

Error BufferedFileWriter::write(ByteRef data) noexcept {
    if (!m_file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (m_file.sticky_error().is_err()) return m_file.sticky_error();
    if (data.empty()) return Error::ok();

    const usize cap = m_buf.size();
    if (data.size() <= cap - m_buffered) {
        mem_copy(m_buf.data() + m_buffered, data.data(), data.size());
        m_buffered += data.size();
        m_pos += as<u64>(data.size());
        return Error::ok();
    }

    KEEL_TRY(flush_buffer_only());
    if (data.size() >= cap) {
        m_file.write(data);
        if (m_file.sticky_error().is_err()) return m_file.sticky_error();
    } else {
        mem_copy(m_buf.data(), data.data(), data.size());
        m_buffered = data.size();
    }
    m_pos += as<u64>(data.size());
    return Error::ok();
}

Error BufferedFileWriter::write_at(u64 offset, ByteRef data) noexcept {
    if (!m_file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    if (data.empty()) return Error::ok();
    if (offset > m_pos || as<u64>(data.size()) > m_pos - offset) {
        return Error{ErrorCode::OutOfRange, 0};
    }
    const u64 max_i64 = as<u64>(Limits<i64>::kMax);
    if (m_pos > max_i64) return Error{ErrorCode::OutOfRange, 0};

    KEEL_TRY(flush_buffer_only());

    usize written = 0;
    while (written < data.size()) {
        auto pw = m_file.pwrite(offset + as<u64>(written),
                                ByteRef(data.data() + written, data.size() - written));
        if (pw.is_err()) return pw.error();
        if (pw.value() == 0) return Error{ErrorCode::IoError, 0};
        written += pw.value();
    }

    // Restore sequential file cursor (Win32 synchronous handles move cursor during pwrite).
    auto sk = m_file.seek(as<i64>(m_pos), SeekOrigin::Begin);
    if (sk.is_err()) return sk.error();
    return Error::ok();
}

Error BufferedFileWriter::flush() noexcept {
    if (!m_file.is_open()) return Error{ErrorCode::InvalidArgument, 0};
    KEEL_TRY(flush_buffer_only());
    return m_file.flush();
}

Error BufferedFileWriter::close() noexcept {
    if (!m_file.is_open()) return Error::ok();
    const Error fl_err = flush_buffer_only();
    const Error cl_err = m_file.close();
    m_buffered = 0;
    return fl_err.is_err() ? fl_err : cl_err;
}

} // namespace keel
