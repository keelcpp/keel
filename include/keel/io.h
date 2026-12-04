#pragma once

#include "keel/array.h"
#include "keel/optional.h"
#include "keel/result.h"
#include "keel/string.h"

namespace keel {

enum class FileMode : u8 {
    Read = 0,
    Write,     // Truncate or create for writing
    Append,    // Create or open at end for writing
    ReadWrite  // Open existing or create for reading & writing
};

enum class SeekOrigin : u8 {
    Begin = 0,
    Current,
    End
};

enum class FileLockMode : u8 {
    Shared = 0, // Multiple concurrent readers
    Exclusive   // Single writer
};

// Move-only OS file handle with sticky error support for sequential writes.
class File {
public:
    static constexpr i64 kInvalidHandle = -1;

    File() noexcept = default;
    ~File() noexcept;

    File(const File&) = delete;
    File& operator=(const File&) = delete;

    File(File&& other) noexcept;
    File& operator=(File&& other) noexcept;

    [[nodiscard]] static Result<File> open(StringRef path, FileMode mode = FileMode::Read) noexcept;

    [[nodiscard]] bool is_open() const noexcept { return m_handle != kInvalidHandle; }
    [[nodiscard]] explicit operator bool() const noexcept { return is_open() && m_sticky_error.is_ok(); }

    // Reads up to `buf.size()` bytes; returns actual bytes read (0 on EOF).
    [[nodiscard]] Result<usize> read(MutByteRef buf) noexcept;

    // Positional read at `offset` bytes from start of file.
    // Note: POSIX leaves the seek cursor unchanged; Win32 synchronous handles update the file pointer.
    [[nodiscard]] Result<usize> pread(u64 offset, MutByteRef buf) const noexcept;

    // Sequential write with sticky error: if an error occurred earlier, subsequent writes are no-ops.
    void write(ByteRef data) noexcept;
    void write_str(StringRef str) noexcept {
        write(ByteRef(reinterpret_cast<const u8*>(str.data()), str.size()));
    }

    // Positional write at `offset` bytes from start of file; returns bytes written.
    // Note: POSIX leaves the seek cursor unchanged; Win32 synchronous handles update the file pointer.
    [[nodiscard]] Result<usize> pwrite(u64 offset, ByteRef data) noexcept;

    // Advisory whole-file lock (`flock` on POSIX, `LockFileEx` on Win32).
    // `try_lock` returns ErrorCode::WouldBlock if another holder conflicts.
    [[nodiscard]] Error lock(FileLockMode mode = FileLockMode::Exclusive) noexcept;
    [[nodiscard]] Error try_lock(FileLockMode mode = FileLockMode::Exclusive) noexcept;
    [[nodiscard]] Error unlock() noexcept;

    [[nodiscard]] Error flush() noexcept;
    [[nodiscard]] Result<i64> seek(i64 offset, SeekOrigin origin = SeekOrigin::Begin) noexcept;
    [[nodiscard]] Result<i64> tell() const noexcept;
    [[nodiscard]] Result<i64> size() const noexcept;

    // Resizes (grows or truncates) the file to `new_size` bytes without disturbing the seek cursor.
    [[nodiscard]] Error resize(u64 new_size) noexcept;

    // Hints the OS filesystem to reserve `total_bytes` of disk blocks ahead of sequential writes without moving EOF.
    [[nodiscard]] Error preallocate(u64 total_bytes) noexcept;

    [[nodiscard]] Error sticky_error() const noexcept { return m_sticky_error; }

    // Flushes and closes the file, returning any sticky write error or close error.
    [[nodiscard]] Error close() noexcept;

private:
    friend File file_from_native_handle_internal(i64 handle) noexcept;
    explicit File(i64 handle) noexcept : m_handle(handle) {}

    i64 m_handle = kInvalidHandle;
    Error m_sticky_error{};
};

// Random-access read-only byte source (file, memory buffer, or virtual filesystem stream).
class ByteReader {
public:
    virtual ~ByteReader() noexcept = default;

    // Total readable byte length of the source.
    [[nodiscard]] virtual u64 size() const noexcept = 0;

    // Reads up to `buf.size()` bytes starting at `offset`; returns actual bytes read (0 on EOF).
    // Loops across short reads so returning fewer than `buf.size()` bytes indicates EOF.
    [[nodiscard]] virtual Result<usize> read_at(u64 offset, MutByteRef buf) const noexcept = 0;

    // Optional zero-copy view when the entire backing store is already contiguous in memory.
    [[nodiscard]] virtual ByteRef contiguous_view() const noexcept { return {}; }

    // Reads exactly `buf.size()` bytes at `offset`, returning EndOfFile if fewer bytes remain.
    [[nodiscard]] Error read_exact(u64 offset, MutByteRef buf) const noexcept {
        if (buf.empty()) return Error::ok();
        auto res = read_at(offset, buf);
        if (res.is_err()) return res.error();
        if (res.value() < buf.size()) return Error{ErrorCode::EndOfFile, 0};
        return Error::ok();
    }
};

// Non-owning ByteReader backed by an in-memory byte slice.
class MemoryReader final : public ByteReader {
public:
    constexpr MemoryReader() noexcept = default;
    constexpr explicit MemoryReader(ByteRef bytes) noexcept : m_bytes(bytes) {}

    [[nodiscard]] u64 size() const noexcept override { return as<u64>(m_bytes.size()); }

    [[nodiscard]] Result<usize> read_at(u64 offset, MutByteRef buf) const noexcept override {
        if (buf.empty() || offset >= as<u64>(m_bytes.size())) return usize{0};
        const usize off = as<usize>(offset);
        const usize avail = m_bytes.size() - off;
        const usize n = (buf.size() < avail) ? buf.size() : avail;
        mem_copy(buf.data(), m_bytes.data() + off, n);
        return n;
    }

    [[nodiscard]] ByteRef contiguous_view() const noexcept override { return m_bytes; }

private:
    ByteRef m_bytes{};
};

// Owning ByteReader backed by a keel::File using positional pread().
class FileReader final : public ByteReader {
public:
    FileReader() noexcept = default;
    FileReader(File&& file, u64 file_size) noexcept : m_file(keel::move(file)), m_size(file_size) {}

    FileReader(const FileReader&) = delete;
    FileReader& operator=(const FileReader&) = delete;
    FileReader(FileReader&& other) noexcept : m_file(keel::move(other.m_file)), m_size(other.m_size) {
        other.m_size = 0;
    }
    FileReader& operator=(FileReader&& other) noexcept {
        if (this != &other) {
            m_file = keel::move(other.m_file);
            m_size = other.m_size;
            other.m_size = 0;
        }
        return *this;
    }

    [[nodiscard]] static Result<FileReader> open(StringRef path) noexcept;

    [[nodiscard]] bool is_open() const noexcept { return m_file.is_open(); }
    [[nodiscard]] u64 size() const noexcept override { return m_size; }
    [[nodiscard]] Result<usize> read_at(u64 offset, MutByteRef buf) const noexcept override;

private:
    File m_file;
    u64 m_size = 0;
};

// Sequential byte sink with optional random-access header patching (`write_at`).
class ByteWriter {
public:
    virtual ~ByteWriter() noexcept = default;

    // Current sequential write offset in bytes from the start of the sink.
    [[nodiscard]] virtual u64 position() const noexcept = 0;

    // Appends `data` sequentially at `position()`, advancing `position()` by `data.size()`.
    [[nodiscard]] virtual Error write(ByteRef data) = 0;

    // Returns true if `write_at` is supported (e.g. seekable file or in-memory buffer).
    [[nodiscard]] virtual bool supports_write_at() const noexcept { return false; }

    // Overwrites `data.size()` bytes at `offset` (`offset + data.size() <= position()`) without moving `position()`.
    [[nodiscard]] virtual Error write_at(u64 offset, ByteRef data) {
        (void)offset;
        (void)data;
        return Error{ErrorCode::NotSupported, 0};
    }

    [[nodiscard]] virtual Error flush() noexcept { return Error::ok(); }
};

// ByteWriter backed by a caller-owned `Array<u8>` buffer.
class MemoryWriter final : public ByteWriter {
public:
    explicit MemoryWriter(Array<u8>& buffer) noexcept : m_buf(&buffer) {}

    [[nodiscard]] u64 position() const noexcept override {
        return m_buf ? as<u64>(m_buf->size()) : u64{0};
    }

    [[nodiscard]] Error write(ByteRef data) override {
        if (!m_buf) return Error{ErrorCode::InvalidArgument, 0};
        if (!data.empty()) {
            m_buf->append(data);
        }
        return Error::ok();
    }

    [[nodiscard]] bool supports_write_at() const noexcept override { return m_buf != nullptr; }

    [[nodiscard]] Error write_at(u64 offset, ByteRef data) override {
        if (!m_buf) return Error{ErrorCode::InvalidArgument, 0};
        if (data.empty()) return Error::ok();
        const u64 total = as<u64>(m_buf->size());
        if (offset > total || as<u64>(data.size()) > total - offset) {
            return Error{ErrorCode::OutOfRange, 0};
        }
        mem_copy(m_buf->data() + as<usize>(offset), data.data(), data.size());
        return Error::ok();
    }

private:
    Array<u8>* m_buf = nullptr;
};

// Buffered sequential + patchable ByteWriter owning a `keel::File` (default 64 KiB user-space buffer).
class BufferedFileWriter final : public ByteWriter {
public:
    static constexpr usize kDefaultBufferBytes = 65536;

    BufferedFileWriter() noexcept = default;
    ~BufferedFileWriter() noexcept;

    BufferedFileWriter(const BufferedFileWriter&) = delete;
    BufferedFileWriter& operator=(const BufferedFileWriter&) = delete;
    BufferedFileWriter(BufferedFileWriter&& other) noexcept;
    BufferedFileWriter& operator=(BufferedFileWriter&& other) noexcept;

    [[nodiscard]] static Result<BufferedFileWriter> open(StringRef path,
                                                         usize buffer_bytes = kDefaultBufferBytes,
                                                         Allocator* alloc = nullptr);
    [[nodiscard]] static Result<BufferedFileWriter> from_file(File&& file,
                                                              usize buffer_bytes = kDefaultBufferBytes,
                                                              Allocator* alloc = nullptr);

    [[nodiscard]] bool is_open() const noexcept { return m_file.is_open(); }
    [[nodiscard]] u64 position() const noexcept override { return m_pos; }

    [[nodiscard]] Error write(ByteRef data) noexcept override;
    [[nodiscard]] bool supports_write_at() const noexcept override { return m_file.is_open(); }
    [[nodiscard]] Error write_at(u64 offset, ByteRef data) noexcept override;
    [[nodiscard]] Error flush() noexcept override;
    [[nodiscard]] Error close() noexcept;

private:
    BufferedFileWriter(File&& file, Array<u8>&& buf, u64 initial_pos) noexcept
        : m_file(keel::move(file)), m_buf(keel::move(buf)), m_pos(initial_pos) {}

    [[nodiscard]] Error flush_buffer_only() noexcept;

    File m_file;
    Array<u8> m_buf;
    usize m_buffered = 0;
    u64 m_pos = 0;
};

enum class StdStream : u8 {
    Stdin = 0,
    Stdout,
    Stderr
};

struct TerminalSize {
    u32 cols = 0;
    u32 rows = 0;
};

[[nodiscard]] Result<usize> stdin_read(MutByteRef buf) noexcept;
void stdout_write(StringRef str) noexcept;
void stderr_write(StringRef str) noexcept;
void stdout_flush() noexcept;
void stderr_flush() noexcept;

// Returns true if the given standard stream is attached to an interactive terminal (TTY/console).
[[nodiscard]] bool is_tty(StdStream stream) noexcept;

// Returns current terminal dimensions in columns x rows, or kNullOpt if not a TTY or unavailable.
[[nodiscard]] Optional<TerminalSize> terminal_size(StdStream stream = StdStream::Stdout) noexcept;

// Enables ANSI/VT escape sequences and UTF-8 console output on Windows; returns true if ANSI output is active.
bool terminal_enable_ansi() noexcept;

} // namespace keel
