#include "keel/process.h"
#include "keel/arena.h"
#include "keel/atomic.h"
#include "keel/env.h"
#include "keel/fs.h"
#include "keel/hash.h"
#include "keel/number.h"
#include "keel/os_signal.h"
#include "keel/small_array.h"
#include "keel/time.h"
#include "keel/utf8.h"

namespace keel::detail {

#if !defined(__EMSCRIPTEN__)
[[nodiscard]] static SmallString<96> build_process_lock_key(StringRef app_id) noexcept {
    SmallString<96> key;
    const usize prefix_len = min(app_id.size(), usize{48});
    for (usize i = 0; i < prefix_len; ++i) {
        const char c = app_id[i];
        if (is_ascii_alnum(c) || c == '.' || c == '-' || c == '_') {
            key.push_back(c);
        } else {
            key.push_back('_');
        }
    }
    key.push_back('_');
    const u64 h = hash_bytes(app_id.data(), app_id.size());
    static constexpr char kHex[] = "0123456789abcdef";
    for (i32 shift = 60; shift >= 0; shift -= 4) {
        key.push_back(kHex[(h >> as<u32>(shift)) & 0xFu]);
    }
    return key;
}
#endif

} // namespace keel::detail

namespace keel {

bool process_interrupt_requested() noexcept {
    return os_signal_pending(kOsSignalShutdown);
}

void process_reset_interrupt() noexcept {
    os_signal_clear(kOsSignalShutdown);
}

void process_install_interrupt_handler() noexcept {
    static Atomic<u32> s_installed{0};
    if (s_installed.exchange(1, MemoryOrder::AcqRel) == 0) {
        static OsSignalGuard s_guard = OsSignalGuard::subscribe(kOsSignalShutdown);
        (void)s_guard;
    }
}

u64 process_rss_bytes() noexcept {
    return process_memory_info().rss_bytes;
}

} // namespace keel

#if defined(__EMSCRIPTEN__)

#include <emscripten/stack.h>
#include <malloc.h>

namespace keel {

Result<ProcessOutput> process_run(ArrayRef<StringRef> /*argv*/, const ProcessOptions& /*opts*/, Allocator* /*alloc*/) {
    return Error{ErrorCode::NotSupported, 0};
}

Result<ProcessOutput> process_run_shell(StringRef /*command*/, const ProcessOptions& /*opts*/, Allocator* /*alloc*/) {
    return Error{ErrorCode::NotSupported, 0};
}

Optional<String> process_which(StringRef /*program*/, Allocator* /*alloc*/) { return kNullOpt; }

u64 process_id() noexcept { return 1; }

Optional<usize> thread_stack_remaining_bytes() noexcept {
    return as<usize>(emscripten_stack_get_free());
}

ProcessMemoryInfo process_memory_info() noexcept {
    const u64 linearBytes = as<u64>(__builtin_wasm_memory_size(0)) * 65536ULL;
    const struct mallinfo mi = mallinfo();
    const u64 used = (mi.uordblks > 0) ? as<u64>(as<u32>(mi.uordblks)) : linearBytes;
    return ProcessMemoryInfo{used, used, linearBytes};
}

u64 process_cpu_time_ns() noexcept { return 0; }

Result<ProcessLock> ProcessLock::try_acquire(StringRef /*app_id*/, LockScope /*scope*/) noexcept {
    return Error{ErrorCode::NotSupported, 0};
}

void ProcessLock::release() noexcept { m_handle = 0; }

ChildProcess::~ChildProcess() noexcept { close_handle(); }
void ChildProcess::close_handle() noexcept { m_handle = 0; }
Result<ChildProcess> ChildProcess::spawn(ArrayRef<StringRef>, const ProcessOptions&) {
    return Error{ErrorCode::NotSupported, 0};
}
Result<Optional<i32>> ChildProcess::try_wait() noexcept { return Error{ErrorCode::NotSupported, 0}; }
Result<i32> ChildProcess::wait() noexcept { return Error{ErrorCode::NotSupported, 0}; }
Result<i32> ChildProcess::wait_for_ms(u64) noexcept { return Error{ErrorCode::NotSupported, 0}; }
Error ChildProcess::kill() noexcept { return Error{ErrorCode::NotSupported, 0}; }

Result<Array<String>> process_args(Allocator* alloc) { return Array<String>(alloc); }

} // namespace keel

#elif defined(_WIN32)

#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include "win32_compat.h"
#include <processthreadsapi.h>
#include <psapi.h>

namespace keel {

namespace detail {
Error win32_error_to_keel(DWORD err) noexcept;
bool utf8_path_to_win32_wide(StringRef utf8_path, SmallArray<wchar_t, 260>& out);

static bool proc_utf8_to_wide(StringRef utf8, Array<wchar_t>& out) {
    out.clear();
    if (utf8.empty()) {
        out.push_back(L'\0');
        return true;
    }
    if (!utf8_validate(utf8)) return false;
    const int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                         as<int>(utf8.size()), nullptr, 0);
    if (wlen <= 0) return false;
    out.resize(as<usize>(wlen) + 1);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), as<int>(utf8.size()),
                        out.data(), wlen);
    out[as<usize>(wlen)] = L'\0';
    return true;
}

// Windows CreateProcessW argument quoting (Microsoft CommandLineToArgvW rules).
static void append_win32_arg(String& cmdline, StringRef arg) {
    bool needs_quotes = arg.empty();
    for (usize i = 0; i < arg.size() && !needs_quotes; ++i) {
        const char c = arg[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '"') needs_quotes = true;
    }
    if (!needs_quotes) {
        cmdline.append(arg);
        return;
    }
    cmdline.push_back('"');
    usize backslashes = 0;
    for (usize i = 0; i < arg.size(); ++i) {
        const char c = arg[i];
        if (c == '\\') {
            ++backslashes;
        } else if (c == '"') {
            for (usize k = 0; k < backslashes * 2 + 1; ++k) cmdline.push_back('\\');
            cmdline.push_back('"');
            backslashes = 0;
        } else {
            for (usize k = 0; k < backslashes; ++k) cmdline.push_back('\\');
            backslashes = 0;
            cmdline.push_back(c);
        }
    }
    for (usize k = 0; k < backslashes * 2; ++k) cmdline.push_back('\\');
    cmdline.push_back('"');
}

struct WinPipeReaderCtx {
    HANDLE pipe = nullptr;
    String* dst = nullptr;
    usize max_bytes = 0;
};

static DWORD WINAPI win_pipe_reader_thread(LPVOID param) {
    auto* ctx = static_cast<WinPipeReaderCtx*>(param);
    char buf[4096];
    DWORD nread = 0;
    while (ReadFile(ctx->pipe, buf, sizeof(buf), &nread, nullptr) && nread > 0) {
        if (ctx->max_bytes == 0 || ctx->dst->size() < ctx->max_bytes) {
            usize to_add = as<usize>(nread);
            if (ctx->max_bytes != 0 && ctx->dst->size() + to_add > ctx->max_bytes) {
                to_add = ctx->max_bytes - ctx->dst->size();
            }
            ctx->dst->append(StringRef(buf, to_add));
        }
    }
    return 0;
}

struct WinPipeWriterCtx {
    HANDLE pipe = nullptr;
    StringRef data{};
};

static DWORD WINAPI win_pipe_writer_thread(LPVOID param) {
    auto* ctx = static_cast<WinPipeWriterCtx*>(param);
    usize off = 0;
    while (off < ctx->data.size()) {
        const usize rem = ctx->data.size() - off;
        const DWORD chunk = (rem > 0x40000000u) ? 0x40000000u : as<DWORD>(rem);
        DWORD written = 0;
        if (!WriteFile(ctx->pipe, ctx->data.data() + off, chunk, &written, nullptr) || written == 0) {
            break;
        }
        off += as<usize>(written);
    }
    CloseHandle(ctx->pipe);
    return 0;
}

static bool build_win32_env_block(ArrayRef<ProcessEnvVar> overrides, Array<wchar_t>& block) {
    if (overrides.empty()) return true;
    LPWCH cur_env = GetEnvironmentStringsW();
    if (!cur_env) return false;

    // Collect existing entries, omitting overridden names (case-insensitive on Windows).
    Array<Array<wchar_t>> override_names;
    Array<Array<wchar_t>> override_entries;
    override_names.reserve(overrides.size());
    override_entries.reserve(overrides.size());
    for (usize i = 0; i < overrides.size(); ++i) {
        Array<wchar_t> wname;
        if (!proc_utf8_to_wide(overrides[i].name, wname)) {
            FreeEnvironmentStringsW(cur_env);
            return false;
        }
        String kv;
        kv.reserve(overrides[i].name.size() + 1 + overrides[i].value.size());
        kv.append(overrides[i].name);
        kv.push_back('=');
        kv.append(overrides[i].value);
        Array<wchar_t> wkv;
        if (!proc_utf8_to_wide(kv, wkv)) {
            FreeEnvironmentStringsW(cur_env);
            return false;
        }
        override_names.push_back(keel::move(wname));
        override_entries.push_back(keel::move(wkv));
    }

    auto is_overridden = [&](const wchar_t* entry, usize eq_pos) -> bool {
        for (usize i = 0; i < override_names.size(); ++i) {
            const usize nlen = override_names[i].size() - 1;
            if (nlen == eq_pos && _wcsnicmp(entry, override_names[i].data(), eq_pos) == 0) {
                return true;
            }
        }
        return false;
    };

    block.clear();
    const wchar_t* p = cur_env;
    while (*p != L'\0') {
        usize len = 0;
        usize eq_pos = kInvalidIndex;
        while (p[len] != L'\0') {
            if (p[len] == L'=' && eq_pos == kInvalidIndex && len > 0) eq_pos = len;
            ++len;
        }
        if (eq_pos == kInvalidIndex || !is_overridden(p, eq_pos)) {
            for (usize k = 0; k <= len; ++k) block.push_back(p[k]);
        }
        p += len + 1;
    }
    FreeEnvironmentStringsW(cur_env);

    for (usize i = 0; i < override_entries.size(); ++i) {
        const auto& e = override_entries[i];
        for (usize k = 0; k < e.size(); ++k) block.push_back(e[k]);
    }
    block.push_back(L'\0');
    return true;
}

static Result<ProcessOutput> run_win32_cmdline(StringRef cmdline_utf8, const ProcessOptions& opts, Allocator* alloc) {
    Allocator* a = alloc ? alloc : default_allocator();
    Array<wchar_t> wcmd;
    if (!proc_utf8_to_wide(cmdline_utf8, wcmd)) {
        return Error{ErrorCode::InvalidData, 0};
    }

    SmallArray<wchar_t, 260> wcwd;
    const wchar_t* cwd_ptr = nullptr;
    if (!opts.cwd.empty()) {
        if (!utf8_path_to_win32_wide(opts.cwd, wcwd)) {
            return Error{ErrorCode::InvalidArgument, 0};
        }
        cwd_ptr = wcwd.data();
    }

    Array<wchar_t> env_block;
    void* env_ptr = nullptr;
    DWORD creation_flags = 0;
    if (!opts.env.empty()) {
        if (!build_win32_env_block(opts.env, env_block)) {
            return Error{ErrorCode::InvalidData, 0};
        }
        env_ptr = env_block.data();
        creation_flags |= CREATE_UNICODE_ENVIRONMENT;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE in_read = nullptr, in_write = nullptr;
    HANDLE out_read = nullptr, out_write = nullptr;
    HANDLE err_read = nullptr, err_write = nullptr;
    const bool need_in = !opts.stdin_data.empty();
    const bool need_out = opts.capture_stdout || opts.merge_stderr;
    const bool need_err = opts.capture_stderr && !opts.merge_stderr;
    const bool need_any_pipe = need_in || need_out || need_err;

    auto close_pipes = [&]() {
        if (in_read) CloseHandle(in_read);
        if (in_write) CloseHandle(in_write);
        if (out_read) CloseHandle(out_read);
        if (out_write) CloseHandle(out_write);
        if (err_read) CloseHandle(err_read);
        if (err_write) CloseHandle(err_write);
    };

    if (need_in) {
        if (!CreatePipe(&in_read, &in_write, &sa, 0)) {
            const DWORD err = GetLastError();
            close_pipes();
            return win32_error_to_keel(err);
        }
        SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    }
    if (need_out) {
        if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
            const DWORD err = GetLastError();
            close_pipes();
            return win32_error_to_keel(err);
        }
        SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    }
    if (need_err) {
        if (!CreatePipe(&err_read, &err_write, &sa, 0)) {
            const DWORD err = GetLastError();
            close_pipes();
            return win32_error_to_keel(err);
        }
        SetHandleInformation(err_read, HANDLE_FLAG_INHERIT, 0);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    if (need_any_pipe) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = need_in ? in_read : GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = need_out ? out_write : GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError = opts.merge_stderr ? out_write : (need_err ? err_write : GetStdHandle(STD_ERROR_HANDLE));
    }

    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, need_any_pipe ? TRUE : FALSE,
                                   creation_flags, env_ptr, cwd_ptr, &si, &pi);
    if (!ok) {
        const DWORD err = GetLastError();
        close_pipes();
        return win32_error_to_keel(err);
    }

    if (in_read) {
        CloseHandle(in_read);
        in_read = nullptr;
    }
    if (out_write) {
        CloseHandle(out_write);
        out_write = nullptr;
    }
    if (err_write) {
        CloseHandle(err_write);
        err_write = nullptr;
    }

    ProcessOutput result{-1, String(a), String(a)};

    HANDLE in_thread = nullptr;
    WinPipeWriterCtx in_ctx{in_write, opts.stdin_data};
    if (in_write) {
        in_thread = CreateThread(nullptr, 0, win_pipe_writer_thread, &in_ctx, 0, nullptr);
        if (!in_thread) {
            win_pipe_writer_thread(&in_ctx);
        }
        in_write = nullptr; // owned/closed by win_pipe_writer_thread
    }

    HANDLE out_thread = nullptr;
    WinPipeReaderCtx out_ctx{out_read, &result.stdout_text, opts.max_output_bytes};
    if (out_read) {
        out_thread = CreateThread(nullptr, 0, win_pipe_reader_thread, &out_ctx, 0, nullptr);
    }

    HANDLE err_thread = nullptr;
    WinPipeReaderCtx err_ctx{err_read, &result.stderr_text, opts.max_output_bytes};
    if (err_read) {
        err_thread = CreateThread(nullptr, 0, win_pipe_reader_thread, &err_ctx, 0, nullptr);
    }

    bool timed_out = false;
    if (opts.timeout_ms > 0) {
        const DWORD wait_ms = (opts.timeout_ms >= 0xFFFFFFFEULL) ? 0xFFFFFFFEu : as<DWORD>(opts.timeout_ms);
        if (WaitForSingleObject(pi.hProcess, wait_ms) == WAIT_TIMEOUT) {
            timed_out = true;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, INFINITE);
        }
    } else {
        WaitForSingleObject(pi.hProcess, INFINITE);
    }

    auto join_helper_thread = [&](HANDLE& th) {
        if (!th) return;
        if (timed_out) {
            for (u32 attempt = 0; attempt < 10u; ++attempt) {
                (void)CancelSynchronousIo(th);
                if (WaitForSingleObject(th, 50u) == WAIT_OBJECT_0) break;
            }
        }
        WaitForSingleObject(th, INFINITE);
        CloseHandle(th);
        th = nullptr;
    };

    join_helper_thread(in_thread);
    if (out_thread) {
        join_helper_thread(out_thread);
    } else if (out_read && !timed_out) {
        win_pipe_reader_thread(&out_ctx);
    }
    if (out_read) {
        CloseHandle(out_read);
        out_read = nullptr;
    }

    if (err_thread) {
        join_helper_thread(err_thread);
    } else if (err_read && !timed_out) {
        win_pipe_reader_thread(&err_ctx);
    }
    if (err_read) {
        CloseHandle(err_read);
        err_read = nullptr;
    }

    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    result.exit_code = as<i32>(exit_code);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (timed_out) {
        return Error{ErrorCode::TimedOut, 0};
    }
    return result;
}
} // namespace detail

Result<ProcessOutput> process_run(ArrayRef<StringRef> argv, const ProcessOptions& opts, Allocator* alloc) {
    if (argv.empty() || argv[0].empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    String cmdline;
    for (usize i = 0; i < argv.size(); ++i) {
        if (i > 0) cmdline.push_back(' ');
        detail::append_win32_arg(cmdline, argv[i]);
    }
    return detail::run_win32_cmdline(cmdline, opts, alloc);
}

Result<ProcessOutput> process_run_shell(StringRef command, const ProcessOptions& opts, Allocator* alloc) {
    if (command.empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    String full_cmd;
    full_cmd.reserve(command.size() + 16);
    full_cmd.append("cmd.exe /c \"");
    full_cmd.append(command);
    full_cmd.push_back('"');
    return detail::run_win32_cmdline(full_cmd, opts, alloc);
}

Optional<String> process_which(StringRef program, Allocator* alloc) {
    if (program.empty()) return kNullOpt;
    for (usize i = 0; i < program.size(); ++i) {
        const auto ch = as<u8>(program[i]);
        if (ch < 0x20u || ch == 0x7Fu) return kNullOpt;
    }
    Allocator* a = alloc ? alloc : default_allocator();

    // Build PATHEXT list
    SmallArray<String, 8> exts;
    Optional<String> pathext = env_get("PATHEXT");
    const StringRef ext_list = pathext.has_value() && !pathext->empty()
                                   ? pathext->as_ref()
                                   : StringRef(".COM;.EXE;.BAT;.CMD");
    usize pos = 0;
    while (pos <= ext_list.size()) {
        const usize sep = ext_list.find(';', pos);
        const StringRef tok = (sep == kInvalidIndex) ? ext_list.substr(pos) : ext_list.substr(pos, sep - pos);
        if (!tok.empty()) exts.push_back(String::from(tok));
        if (sep == kInvalidIndex) break;
        pos = sep + 1;
    }

    auto try_candidate = [&](StringRef cand) -> Optional<String> {
        if (fs_is_file(cand)) return String::from(cand, a);
        if (path_extension(cand).empty()) {
            for (usize i = 0; i < exts.size(); ++i) {
                String with_ext(a);
                with_ext.reserve(cand.size() + exts[i].size());
                with_ext.append(cand);
                with_ext.append(exts[i]);
                if (fs_is_file(with_ext)) return with_ext;
            }
        }
        return kNullOpt;
    };

    if (program.contains('/') || program.contains('\\')) {
        return try_candidate(program);
    }

    Optional<String> path_env = env_get("PATH");
    if (!path_env.has_value() || path_env->empty()) return kNullOpt;

    const StringRef path_ref = path_env->as_ref();
    pos = 0;
    while (pos <= path_ref.size()) {
        const usize sep = path_ref.find(';', pos);
        StringRef dir = (sep == kInvalidIndex) ? path_ref.substr(pos) : path_ref.substr(pos, sep - pos);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
            dir = dir.substr(1, dir.size() - 2);
        }
        if (!dir.empty()) {
            String cand = path_join(dir, program, a);
            if (auto found = try_candidate(cand); found.has_value()) return found;
        }
        if (sep == kInvalidIndex) break;
        pos = sep + 1;
    }
    return kNullOpt;
}

u64 process_id() noexcept { return as<u64>(GetCurrentProcessId()); }

Optional<usize> thread_stack_remaining_bytes() noexcept {
    volatile char marker = 0;
    const ULONG_PTR cur = reinterpret_cast<ULONG_PTR>(&marker);
    ULONG_PTR low_limit = 0;
#if defined(_WIN32_WINNT) && (_WIN32_WINNT >= 0x0602)
    ULONG_PTR high_limit = 0;
    GetCurrentThreadStackLimits(&low_limit, &high_limit);
#else
    static thread_local ULONG_PTR s_cached_low = 0;
    static thread_local bool s_resolved = false;
    if (!s_resolved) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == sizeof(mbi) &&
            mbi.AllocationBase != nullptr) {
            s_cached_low = reinterpret_cast<ULONG_PTR>(mbi.AllocationBase);
        }
        s_resolved = true;
    }
    low_limit = s_cached_low;
#endif
    if (low_limit == 0) return kNullOpt;
    return (cur > low_limit) ? as<usize>(cur - low_limit) : usize{0};
}

ProcessMemoryInfo process_memory_info() noexcept {
    // ABI-exact layout of Windows 10/11 PROCESS_MEMORY_COUNTERS_EX2 (avoids SDK version gating).
    struct WinProcessMemoryCountersEx2 {
        DWORD   cb;
        DWORD   PageFaultCount;
        SIZE_T  PeakWorkingSetSize;
        SIZE_T  WorkingSetSize;
        SIZE_T  QuotaPeakPagedPoolUsage;
        SIZE_T  QuotaPagedPoolUsage;
        SIZE_T  QuotaPeakNonPagedPoolUsage;
        SIZE_T  QuotaNonPagedPoolUsage;
        SIZE_T  PagefileUsage;
        SIZE_T  PeakPagefileUsage;
        SIZE_T  PrivateUsage;
        SIZE_T  PrivateWorkingSetSize;
        ULONG64 SharedCommitUsage;
    };
    static_assert(sizeof(WinProcessMemoryCountersEx2) ==
                  sizeof(PROCESS_MEMORY_COUNTERS_EX) + sizeof(SIZE_T) + sizeof(ULONG64));

    const HANDLE self = GetCurrentProcess();
    WinProcessMemoryCountersEx2 ex2{};
    ex2.cb = sizeof(ex2);
    if (GetProcessMemoryInfo(self, reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&ex2), sizeof(ex2))) {
        return ProcessMemoryInfo{
            as<u64>(ex2.WorkingSetSize),
            as<u64>(ex2.PrivateWorkingSetSize),
            as<u64>(ex2.PrivateUsage)
        };
    }

    PROCESS_MEMORY_COUNTERS_EX ex{};
    ex.cb = sizeof(ex);
    if (GetProcessMemoryInfo(self, reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&ex), sizeof(ex))) {
        return ProcessMemoryInfo{
            as<u64>(ex.WorkingSetSize),
            as<u64>(ex.PrivateUsage),
            as<u64>(ex.PrivateUsage)
        };
    }

    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(self, &pmc, sizeof(pmc))) {
        const u64 ws = as<u64>(pmc.WorkingSetSize);
        return ProcessMemoryInfo{ws, ws, as<u64>(pmc.PagefileUsage)};
    }
    return ProcessMemoryInfo{};
}

u64 process_cpu_time_ns() noexcept {
    FILETIME creation{}, exit_t{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit_t, &kernel, &user)) {
        return 0;
    }
    ULARGE_INTEGER k{}, u{};
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return as<u64>(k.QuadPart + u.QuadPart) * 100ULL;
}

Result<ProcessLock> ProcessLock::try_acquire(StringRef app_id, LockScope scope) noexcept {
    if (app_id.empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    const SmallString<96> key = detail::build_process_lock_key(app_id);
    SmallString<128> name;
    name.append((scope == LockScope::System) ? StringRef("Global\\keel_lock_") : StringRef("Local\\keel_lock_"));
    name.append(key.as_ref());

    wchar_t wname[128];
    const usize n = min(name.size(), usize{127});
    for (usize i = 0; i < n; ++i) {
        wname[i] = static_cast<wchar_t>(as<u8>(name[i]));
    }
    wname[n] = L'\0';

    HANDLE h = CreateMutexW(nullptr, FALSE, wname);
    if (!h) {
        return detail::win32_error_to_keel(GetLastError());
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(h);
        return Error{ErrorCode::AlreadyExists, as<i32>(ERROR_ALREADY_EXISTS)};
    }
    return ProcessLock(reinterpret_cast<usize>(h));
}

void ProcessLock::release() noexcept {
    if (m_handle != 0) {
        CloseHandle(reinterpret_cast<HANDLE>(m_handle));
        m_handle = 0;
    }
}

ChildProcess::~ChildProcess() noexcept { close_handle(); }

void ChildProcess::close_handle() noexcept {
    if (m_handle != 0) {
        CloseHandle(reinterpret_cast<HANDLE>(m_handle));
        m_handle = 0;
    }
}

Result<ChildProcess> ChildProcess::spawn(ArrayRef<StringRef> argv, const ProcessOptions& opts) {
    if (argv.empty() || argv[0].empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    String cmdline;
    for (usize i = 0; i < argv.size(); ++i) {
        if (i > 0) cmdline.push_back(' ');
        detail::append_win32_arg(cmdline, argv[i]);
    }
    Array<wchar_t> wcmd;
    if (!detail::proc_utf8_to_wide(cmdline, wcmd)) {
        return Error{ErrorCode::InvalidData, 0};
    }
    SmallArray<wchar_t, 260> wcwd;
    const wchar_t* cwd_ptr = nullptr;
    if (!opts.cwd.empty()) {
        if (!detail::utf8_path_to_win32_wide(opts.cwd, wcwd)) {
            return Error{ErrorCode::InvalidArgument, 0};
        }
        cwd_ptr = wcwd.data();
    }
    Array<wchar_t> env_block;
    void* env_ptr = nullptr;
    DWORD creation_flags = 0;
    if (!opts.env.empty()) {
        if (!detail::build_win32_env_block(opts.env, env_block)) {
            return Error{ErrorCode::InvalidData, 0};
        }
        env_ptr = env_block.data();
        creation_flags |= CREATE_UNICODE_ENVIRONMENT;
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, creation_flags, env_ptr, cwd_ptr, &si, &pi)) {
        return detail::win32_error_to_keel(GetLastError());
    }
    CloseHandle(pi.hThread);
    ChildProcess out;
    out.m_handle = reinterpret_cast<usize>(pi.hProcess);
    out.m_pid = as<u64>(pi.dwProcessId);
    out.m_exited = false;
    return out;
}

Result<Optional<i32>> ChildProcess::try_wait() noexcept {
    if (m_exited) return Optional<i32>(m_exit_code);
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    const DWORD wr = WaitForSingleObject(h, 0);
    if (wr == WAIT_TIMEOUT) return Optional<i32>(kNullOpt);
    if (wr != WAIT_OBJECT_0) return detail::win32_error_to_keel(GetLastError());
    DWORD code = 0;
    GetExitCodeProcess(h, &code);
    m_exit_code = as<i32>(code);
    m_exited = true;
    close_handle();
    return Optional<i32>(m_exit_code);
}

Result<i32> ChildProcess::wait() noexcept {
    if (m_exited) return m_exit_code;
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    if (WaitForSingleObject(h, INFINITE) != WAIT_OBJECT_0) {
        return detail::win32_error_to_keel(GetLastError());
    }
    DWORD code = 0;
    GetExitCodeProcess(h, &code);
    m_exit_code = as<i32>(code);
    m_exited = true;
    close_handle();
    return m_exit_code;
}

Result<i32> ChildProcess::wait_for_ms(u64 timeout_ms) noexcept {
    if (m_exited) return m_exit_code;
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    const DWORD ms = (timeout_ms >= 0xFFFFFFFEULL) ? 0xFFFFFFFEu : as<DWORD>(timeout_ms);
    const DWORD wr = WaitForSingleObject(h, ms);
    if (wr == WAIT_TIMEOUT) return Error{ErrorCode::TimedOut, 0};
    if (wr != WAIT_OBJECT_0) return detail::win32_error_to_keel(GetLastError());
    DWORD code = 0;
    GetExitCodeProcess(h, &code);
    m_exit_code = as<i32>(code);
    m_exited = true;
    close_handle();
    return m_exit_code;
}

Error ChildProcess::kill() noexcept {
    if (m_exited || m_handle == 0) return Error::ok();
    HANDLE h = reinterpret_cast<HANDLE>(m_handle);
    if (!TerminateProcess(h, 1)) {
        const DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED) {
            return detail::win32_error_to_keel(e);
        }
    }
    return Error::ok();
}

Result<Array<String>> process_args(Allocator* alloc) {
    Allocator* a = alloc ? alloc : default_allocator();
    Array<String> out(a);
    const wchar_t* p = GetCommandLineW();
    if (!p) return out;

    auto push_wide_arg = [&](const SmallArray<wchar_t, 128>& warg) {
        if (warg.empty()) {
            out.push_back(String(a));
            return;
        }
        const int u8len =
            WideCharToMultiByte(CP_UTF8, 0, warg.data(), as<int>(warg.size()), nullptr, 0, nullptr, nullptr);
        if (u8len <= 0) {
            out.push_back(String(a));
            return;
        }
        String s(a);
        s.resize(as<usize>(u8len));
        WideCharToMultiByte(CP_UTF8, 0, warg.data(), as<int>(warg.size()), s.data(), u8len, nullptr, nullptr);
        out.push_back(keel::move(s));
    };

    // Parse argv[0] (executable name) per Windows CommandLineToArgvW rules
    while (*p == L' ' || *p == L'\t') ++p;
    if (*p != L'\0') {
        SmallArray<wchar_t, 128> arg0;
        if (*p == L'"') {
            ++p;
            while (*p != L'\0' && *p != L'"') arg0.push_back(*p++);
            if (*p == L'"') ++p;
        } else {
            while (*p != L'\0' && *p != L' ' && *p != L'\t') arg0.push_back(*p++);
        }
        push_wide_arg(arg0);
    }

    // Parse remaining arguments
    while (*p != L'\0') {
        while (*p == L' ' || *p == L'\t') ++p;
        if (*p == L'\0') break;
        SmallArray<wchar_t, 128> arg;
        bool in_quotes = false;
        while (*p != L'\0') {
            if (!in_quotes && (*p == L' ' || *p == L'\t')) break;
            if (*p == L'\\') {
                usize bs = 0;
                while (*p == L'\\') {
                    ++bs;
                    ++p;
                }
                if (*p == L'"') {
                    for (usize k = 0; k < bs / 2u; ++k) arg.push_back(L'\\');
                    if ((bs & 1u) != 0) {
                        arg.push_back(L'"');
                    } else {
                        in_quotes = !in_quotes;
                    }
                    ++p;
                } else {
                    for (usize k = 0; k < bs; ++k) arg.push_back(L'\\');
                }
            } else if (*p == L'"') {
                if (in_quotes && p[1] == L'"') {
                    arg.push_back(L'"');
                    p += 2;
                } else {
                    in_quotes = !in_quotes;
                    ++p;
                }
            } else {
                arg.push_back(*p++);
            }
        }
        push_wide_arg(arg);
    }
    return out;
}

} // namespace keel

#else // POSIX

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#include <mach/mach.h>
#endif

namespace keel {

namespace detail {
Error errno_to_keel(int err) noexcept;

static bool set_cloexec(int fd) noexcept {
    int flags = ::fcntl(fd, F_GETFD);
    if (flags < 0) return false;
    return ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
}

static bool create_cloexec_pipe(int fds[2]) noexcept {
    if (::pipe(fds) != 0) return false;
    if (!set_cloexec(fds[0]) || !set_cloexec(fds[1])) {
        ::close(fds[0]);
        ::close(fds[1]);
        fds[0] = fds[1] = -1;
        return false;
    }
    return true;
}

static bool is_executable_file_posix(const char* path) noexcept {
    struct stat st {};
    if (::stat(path, &st) != 0) return false;
    if (!S_ISREG(st.st_mode)) return false;
    return ::access(path, X_OK) == 0;
}
} // namespace detail

Result<ProcessOutput> process_run(ArrayRef<StringRef> argv, const ProcessOptions& opts, Allocator* alloc) {
    if (argv.empty() || argv[0].empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    Allocator* a = alloc ? alloc : default_allocator();

    // Prepare null-terminated strings BEFORE fork() to avoid heap allocations in the child process.
    Array<String> arg_storage;
    arg_storage.reserve(argv.size());
    Array<char*> c_argv;
    c_argv.reserve(argv.size() + 1);
    for (usize i = 0; i < argv.size(); ++i) {
        arg_storage.push_back(String::from(argv[i]));
    }
    for (usize i = 0; i < arg_storage.size(); ++i) {
        c_argv.push_back(const_cast<char*>(arg_storage[i].c_str()));
    }
    c_argv.push_back(nullptr);

    String cwd_storage;
    const char* c_cwd = nullptr;
    if (!opts.cwd.empty()) {
        cwd_storage = String::from(opts.cwd);
        c_cwd = cwd_storage.c_str();
    }

    Array<String> env_names;
    Array<String> env_vals;
    if (!opts.env.empty()) {
        env_names.reserve(opts.env.size());
        env_vals.reserve(opts.env.size());
        for (usize i = 0; i < opts.env.size(); ++i) {
            if (opts.env[i].name.empty()) return Error{ErrorCode::InvalidArgument, 0};
            env_names.push_back(String::from(opts.env[i].name));
            env_vals.push_back(String::from(opts.env[i].value));
        }
    }

    const bool need_in = !opts.stdin_data.empty();
    const bool need_out = opts.capture_stdout || opts.merge_stderr;
    const bool need_err = opts.capture_stderr && !opts.merge_stderr;

    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    int exec_pipe[2] = {-1, -1}; // Reports child exec/chdir errno back to parent

    auto close_all_pipes = [&]() {
        if (in_pipe[0] >= 0) ::close(in_pipe[0]);
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        if (out_pipe[0] >= 0) ::close(out_pipe[0]);
        if (out_pipe[1] >= 0) ::close(out_pipe[1]);
        if (err_pipe[0] >= 0) ::close(err_pipe[0]);
        if (err_pipe[1] >= 0) ::close(err_pipe[1]);
        if (exec_pipe[0] >= 0) ::close(exec_pipe[0]);
        if (exec_pipe[1] >= 0) ::close(exec_pipe[1]);
    };

    if (need_in && !detail::create_cloexec_pipe(in_pipe)) {
        const int err = errno;
        close_all_pipes();
        return detail::errno_to_keel(err);
    }
    if (need_out && !detail::create_cloexec_pipe(out_pipe)) {
        const int err = errno;
        close_all_pipes();
        return detail::errno_to_keel(err);
    }
    if (need_err && !detail::create_cloexec_pipe(err_pipe)) {
        const int err = errno;
        close_all_pipes();
        return detail::errno_to_keel(err);
    }
    if (!detail::create_cloexec_pipe(exec_pipe)) {
        const int err = errno;
        close_all_pipes();
        return detail::errno_to_keel(err);
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        const int err = errno;
        close_all_pipes();
        return detail::errno_to_keel(err);
    }

    if (pid == 0) {
        // Child process
        ::close(exec_pipe[0]);
        if (need_in) {
            ::close(in_pipe[1]);
            while (::dup2(in_pipe[0], STDIN_FILENO) < 0 && errno == EINTR) {}
            ::close(in_pipe[0]);
        }
        if (need_out) {
            ::close(out_pipe[0]);
            while (::dup2(out_pipe[1], STDOUT_FILENO) < 0 && errno == EINTR) {}
            if (opts.merge_stderr) {
                while (::dup2(out_pipe[1], STDERR_FILENO) < 0 && errno == EINTR) {}
            }
            ::close(out_pipe[1]);
        }
        if (need_err) {
            ::close(err_pipe[0]);
            while (::dup2(err_pipe[1], STDERR_FILENO) < 0 && errno == EINTR) {}
            ::close(err_pipe[1]);
        }

        if (c_cwd && ::chdir(c_cwd) != 0) {
            int child_err = errno;
            const ssize_t ignored = ::write(exec_pipe[1], &child_err, sizeof(child_err));
            (void)ignored;
            ::_exit(127);
        }

        for (usize i = 0; i < env_names.size(); ++i) {
            ::setenv(env_names[i].c_str(), env_vals[i].c_str(), 1);
        }

        ::execvp(c_argv[0], c_argv.data());
        int child_err = errno;
        const ssize_t ignored = ::write(exec_pipe[1], &child_err, sizeof(child_err));
        (void)ignored;
        ::_exit(child_err == ENOENT ? 127 : 126);
    }

    // Parent process
    ::close(exec_pipe[1]);
    if (in_pipe[0] >= 0) ::close(in_pipe[0]);
    if (out_pipe[1] >= 0) ::close(out_pipe[1]);
    if (err_pipe[1] >= 0) ::close(err_pipe[1]);

    // Check if child reported a pre-exec/exec failure via CLOEXEC pipe.
    int child_exec_errno = 0;
    ssize_t er = 0;
    do {
        er = ::read(exec_pipe[0], &child_exec_errno, sizeof(child_exec_errno));
    } while (er < 0 && errno == EINTR);
    ::close(exec_pipe[0]);

    if (er == static_cast<ssize_t>(sizeof(child_exec_errno))) {
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        if (out_pipe[0] >= 0) ::close(out_pipe[0]);
        if (err_pipe[0] >= 0) ::close(err_pipe[0]);
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        return detail::errno_to_keel(child_exec_errno);
    }

    if (in_pipe[1] >= 0) {
        const int fl = ::fcntl(in_pipe[1], F_GETFL, 0);
        if (fl >= 0) (void)::fcntl(in_pipe[1], F_SETFL, fl | O_NONBLOCK);
#if defined(F_SETNOSIGPIPE)
        (void)::fcntl(in_pipe[1], F_SETNOSIGPIPE, 1);
#endif
    }

    const u64 start_ns = monotonic_ns();
    u64 deadline_ns = 0;
    if (opts.timeout_ms > 0) {
        const u64 max_add_ms = (Limits<u64>::kMax - start_ns) / 1000000ULL;
        deadline_ns = (opts.timeout_ms >= max_add_ms) ? Limits<u64>::kMax : (start_ns + opts.timeout_ms * 1000000ULL);
    }

    ProcessOutput result{-1, String(a), String(a)};

    // Drain stdout/stderr and feed stdin concurrently with poll() so full pipe buffers cannot deadlock.
    int read_fds[2] = {out_pipe[0], err_pipe[0]};
    int in_fd = in_pipe[1];
    usize stdin_off = 0;
    String* dsts[2] = {&result.stdout_text, &result.stderr_text};
    char buf[4096];
    bool timed_out = false;

    while (in_fd >= 0 || read_fds[0] >= 0 || read_fds[1] >= 0) {
        int poll_timeout = -1;
        if (opts.timeout_ms > 0) {
            const u64 now = monotonic_ns();
            if (now >= deadline_ns) {
                timed_out = true;
                break;
            }
            const u64 rem_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
            poll_timeout = (rem_ms > 0x7FFFFFFFULL) ? 0x7FFFFFFF : as<int>(rem_ms);
        }

        struct pollfd pfds[3]{};
        int map_idx[3] = {-1, -1, -1}; // 0 = out, 1 = err, 2 = in
        nfds_t nfds = 0;
        for (int i = 0; i < 2; ++i) {
            if (read_fds[i] >= 0) {
                pfds[nfds].fd = read_fds[i];
                pfds[nfds].events = POLLIN | POLLHUP | POLLERR;
                map_idx[nfds] = i;
                ++nfds;
            }
        }
        if (in_fd >= 0) {
            pfds[nfds].fd = in_fd;
            pfds[nfds].events = POLLOUT;
            map_idx[nfds] = 2;
            ++nfds;
        }
        const int pr = ::poll(pfds, nfds, poll_timeout);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            timed_out = true;
            break;
        }
        for (nfds_t k = 0; k < nfds; ++k) {
            if (pfds[k].revents == 0) continue;
            const int slot = map_idx[k];
            if (slot == 2) {
                if ((pfds[k].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
                    ::close(in_fd);
                    in_fd = -1;
                    continue;
                }
                // Temporarily block SIGPIPE on this thread while writing to child stdin
                sigset_t pipe_mask{};
                sigset_t old_mask{};
                sigemptyset(&pipe_mask);
                sigaddset(&pipe_mask, SIGPIPE);
                const bool masked = (::pthread_sigmask(SIG_BLOCK, &pipe_mask, &old_mask) == 0);
                const ssize_t wn = ::write(in_fd, opts.stdin_data.data() + stdin_off,
                                           opts.stdin_data.size() - stdin_off);
                const int werr = (wn < 0) ? errno : 0;
                if (masked) {
                    if (werr == EPIPE) {
                        sigset_t pend{};
                        if (sigpending(&pend) == 0 && sigismember(&pend, SIGPIPE)) {
                            int sig = 0;
#if defined(__APPLE__)
                            sigwait(&pipe_mask, &sig);
#else
                            struct timespec zero_ts{};
                            (void)::sigtimedwait(&pipe_mask, nullptr, &zero_ts);
                            (void)sig;
#endif
                        }
                    }
                    (void)::pthread_sigmask(SIG_SETMASK, &old_mask, nullptr);
                }
                if (wn > 0) {
                    stdin_off += as<usize>(wn);
                    if (stdin_off >= opts.stdin_data.size()) {
                        ::close(in_fd);
                        in_fd = -1;
                    }
                } else if (wn < 0 && werr != EINTR && werr != EAGAIN && werr != EWOULDBLOCK) {
                    ::close(in_fd);
                    in_fd = -1;
                }
                continue;
            }
            const ssize_t n = ::read(read_fds[slot], buf, sizeof(buf));
            if (n > 0) {
                String& dst = *dsts[slot];
                if (opts.max_output_bytes == 0 || dst.size() < opts.max_output_bytes) {
                    usize to_add = as<usize>(n);
                    if (opts.max_output_bytes != 0 && dst.size() + to_add > opts.max_output_bytes) {
                        to_add = opts.max_output_bytes - dst.size();
                    }
                    dst.append(StringRef(buf, to_add));
                }
            } else if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN)) {
                ::close(read_fds[slot]);
                read_fds[slot] = -1;
            }
        }
    }
    if (in_fd >= 0) ::close(in_fd);
    if (read_fds[0] >= 0) ::close(read_fds[0]);
    if (read_fds[1] >= 0) ::close(read_fds[1]);

    int status = 0;
    if (timed_out) {
        (void)::kill(pid, SIGKILL);
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        return Error{ErrorCode::TimedOut, 0};
    }

    if (opts.timeout_ms > 0) {
        for (;;) {
            const pid_t w = ::waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            if (w < 0) {
                if (errno == EINTR) continue;
                return detail::errno_to_keel(errno);
            }
            if (monotonic_ns() >= deadline_ns) {
                (void)::kill(pid, SIGKILL);
                while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
                return Error{ErrorCode::TimedOut, 0};
            }
            sleep_ms(1);
        }
    } else {
        while (::waitpid(pid, &status, 0) < 0) {
            if (errno == EINTR) continue;
            return detail::errno_to_keel(errno);
        }
    }

    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.exit_code = 128 + WTERMSIG(status);
    } else {
        result.exit_code = -1;
    }
    return result;
}

Result<ProcessOutput> process_run_shell(StringRef command, const ProcessOptions& opts, Allocator* alloc) {
    if (command.empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    const StringRef argv[3] = {"/bin/sh", "-c", command};
    return process_run(ArrayRef<StringRef>(argv, 3), opts, alloc);
}

Optional<String> process_which(StringRef program, Allocator* alloc) {
    if (program.empty() || program[0] == '-') return kNullOpt;
    for (usize i = 0; i < program.size(); ++i) {
        const auto ch = as<u8>(program[i]);
        if (ch < 0x20u || ch == 0x7Fu) return kNullOpt;
    }
    Allocator* a = alloc ? alloc : default_allocator();

    if (program.contains('/')) {
        SmallString<256> p(program);
        if (detail::is_executable_file_posix(p.c_str())) {
            return String::from(program, a);
        }
        return kNullOpt;
    }

    Optional<String> path_env = env_get("PATH");
    if (!path_env.has_value() || path_env->empty()) return kNullOpt;

    const StringRef path_ref = path_env->as_ref();
    usize pos = 0;
    while (pos <= path_ref.size()) {
        const usize sep = path_ref.find(':', pos);
        const StringRef dir = (sep == kInvalidIndex) ? path_ref.substr(pos) : path_ref.substr(pos, sep - pos);
        const StringRef effective_dir = dir.empty() ? StringRef(".") : dir;
        String cand = path_join(effective_dir, program, a);
        if (detail::is_executable_file_posix(cand.c_str())) {
            return cand;
        }
        if (sep == kInvalidIndex) break;
        pos = sep + 1;
    }
    return kNullOpt;
}

u64 process_id() noexcept { return as<u64>(::getpid()); }

ProcessMemoryInfo process_memory_info() noexcept {
#if defined(__APPLE__)
    task_vm_info_data_t vm{};
    mach_msg_type_number_t vm_count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO,
                  reinterpret_cast<task_info_t>(&vm), &vm_count) == KERN_SUCCESS) {
        return ProcessMemoryInfo{
            as<u64>(vm.resident_size),
            as<u64>(vm.phys_footprint),
            as<u64>(vm.internal)
        };
    }
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        const u64 rss = as<u64>(info.resident_size);
        return ProcessMemoryInfo{rss, rss, as<u64>(info.virtual_size)};
    }
    return ProcessMemoryInfo{};
#elif defined(__linux__)
    const int fd = ::open("/proc/self/statm", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return ProcessMemoryInfo{};
    char buf[256];
    ssize_t n = 0;
    do {
        n = ::read(fd, buf, sizeof(buf));
    } while (n < 0 && errno == EINTR);
    ::close(fd);
    if (n <= 0) return ProcessMemoryInfo{};

    const long page_size = ::sysconf(_SC_PAGESIZE);
    if (page_size <= 0) return ProcessMemoryInfo{};
    const u64 ps = as<u64>(page_size);

    // /proc/self/statm: size resident shared text lib data dt (in pages)
    const StringRef view(buf, as<usize>(n));
    usize pos = 0;
    auto next_field = [&]() noexcept -> Optional<u64> {
        while (pos < view.size() && (view[pos] == ' ' || view[pos] == '\t')) ++pos;
        const usize start = pos;
        while (pos < view.size() && view[pos] >= '0' && view[pos] <= '9') ++pos;
        if (pos <= start) return kNullOpt;
        const auto parsed = parse_u64(view.substr(start, pos - start));
        return parsed.is_ok() ? Optional<u64>(*parsed) : kNullOpt;
    };

    const auto f_size     = next_field();
    const auto f_resident = next_field();
    const auto f_shared   = next_field();
    const auto f_text     = next_field();
    const auto f_lib      = next_field();
    const auto f_data     = next_field();
    (void)f_size;
    (void)f_text;
    (void)f_lib;
    if (!f_resident.has_value()) return ProcessMemoryInfo{};

    const u64 rss_pages = *f_resident;
    const u64 shared_pages = f_shared.value_or(0u);
    const u64 priv_pages = (rss_pages > shared_pages) ? (rss_pages - shared_pages) : 0u;
    const u64 data_pages = f_data.value_or(priv_pages);
    return ProcessMemoryInfo{rss_pages * ps, priv_pages * ps, data_pages * ps};
#else
    return ProcessMemoryInfo{};
#endif
}

u64 process_cpu_time_ns() noexcept {
    struct timespec ts {};
    if (::clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) {
        return 0;
    }
    if (ts.tv_sec < 0 || ts.tv_nsec < 0) {
        return 0;
    }
    return as<u64>(ts.tv_sec) * 1000000000ULL + as<u64>(ts.tv_nsec);
}

Result<ProcessLock> ProcessLock::try_acquire(StringRef app_id, LockScope scope) noexcept {
    if (app_id.empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }

    ArenaTemp scratch = get_scratch();
    String base_dir(scratch.allocator());
    if (scope == LockScope::User) {
        if (auto rt = env_get("XDG_RUNTIME_DIR", scratch.allocator());
            rt.has_value() && !rt->empty() && fs_is_dir(rt->as_ref())) {
            base_dir = keel::move(*rt);
        }
    }
    if (base_dir.empty()) {
        auto tmp = fs_temp_dir(scratch.allocator());
        if (tmp.is_err()) {
            return tmp.error();
        }
        base_dir = keel::move(*tmp);
    }

    const SmallString<96> key = detail::build_process_lock_key(app_id);
    SmallString<144> filename;
    if (scope == LockScope::User) {
        filename.append("keel_lock_u");
        char uid_buf[24];
        const usize uid_len = format_u64(as<u64>(::getuid()), uid_buf, sizeof(uid_buf));
        filename.append(StringRef(uid_buf, uid_len));
        filename.push_back('_');
    } else {
        filename.append("keel_lock_sys_");
    }
    filename.append(key.as_ref());
    filename.append(".lock");

    const String full_path = path_join(base_dir.as_ref(), filename.as_ref(), scratch.allocator());
    const mode_t mode = (scope == LockScope::System) ? static_cast<mode_t>(0666) : static_cast<mode_t>(0600);
    const int fd = ::open(full_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, mode);
    if (fd < 0) {
        return detail::errno_to_keel(errno);
    }

    int rc = 0;
    do {
        rc = ::flock(fd, LOCK_EX | LOCK_NB);
    } while (rc != 0 && errno == EINTR);
    if (rc != 0) {
        const int err = errno;
        ::close(fd);
        if (err == EWOULDBLOCK || err == EAGAIN) {
            return Error{ErrorCode::AlreadyExists, err};
        }
        return detail::errno_to_keel(err);
    }

    // Best-effort diagnostic PID stamp inside the lock file (never unlink on release to avoid inode races).
    char pid_buf[32];
    const usize pid_len = format_u64(process_id(), pid_buf, sizeof(pid_buf) - 1);
    pid_buf[pid_len] = '\n';
    if (::ftruncate(fd, 0) == 0) {
        (void)::lseek(fd, 0, SEEK_SET);
        const ssize_t ignored = ::write(fd, pid_buf, pid_len + 1);
        (void)ignored;
    }

    return ProcessLock(as<usize>(fd) + 1u);
}

void ProcessLock::release() noexcept {
    if (m_handle != 0) {
        ::close(as<int>(m_handle - 1u));
        m_handle = 0;
    }
}

Optional<usize> thread_stack_remaining_bytes() noexcept {
#if defined(__APPLE__)
    const pthread_t self = ::pthread_self();
    void* stack_addr = ::pthread_get_stackaddr_np(self);
    const usize stack_size = as<usize>(::pthread_get_stacksize_np(self));
    if (!stack_addr || stack_size == 0) return kNullOpt;
    const usize high_limit = reinterpret_cast<usize>(stack_addr);
    if (high_limit <= stack_size) return kNullOpt;
    const usize low_limit = high_limit - stack_size;
#if defined(__GNUC__) || defined(__clang__)
    const usize cur = reinterpret_cast<usize>(__builtin_frame_address(0));
#else
    volatile char marker = 0;
    const usize cur = reinterpret_cast<usize>(&marker);
#endif
    return (cur > low_limit) ? (cur - low_limit) : usize{0};
#elif defined(__linux__) || defined(__unix__) || defined(_POSIX_VERSION)
    static thread_local usize s_cached_low = 0;
    static thread_local bool s_resolved = false;
    if (!s_resolved) {
        pthread_attr_t attr;
        if (::pthread_getattr_np(::pthread_self(), &attr) == 0) {
            void* stack_addr = nullptr;
            size_t stack_size = 0;
            if (::pthread_attr_getstack(&attr, &stack_addr, &stack_size) == 0 && stack_addr != nullptr) {
                s_cached_low = reinterpret_cast<usize>(stack_addr);
            }
            ::pthread_attr_destroy(&attr);
        }
        s_resolved = true;
    }
    if (s_cached_low == 0) return kNullOpt;
#if defined(__GNUC__) || defined(__clang__)
    const usize cur = reinterpret_cast<usize>(__builtin_frame_address(0));
#else
    volatile char marker = 0;
    const usize cur = reinterpret_cast<usize>(&marker);
#endif
    return (cur > s_cached_low) ? (cur - s_cached_low) : usize{0};
#else
    return kNullOpt;
#endif
}

namespace detail::posix_child_impl {
static i32 decode_wait_status(int status) noexcept {
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}
} // namespace detail::posix_child_impl

ChildProcess::~ChildProcess() noexcept { close_handle(); }

void ChildProcess::close_handle() noexcept {
    if (m_handle != 0 && !m_exited) {
        int status = 0;
        (void)::waitpid(static_cast<pid_t>(m_handle), &status, WNOHANG);
    }
    m_handle = 0;
}

Result<ChildProcess> ChildProcess::spawn(ArrayRef<StringRef> argv, const ProcessOptions& opts) {
    if (argv.empty() || argv[0].empty()) {
        return Error{ErrorCode::InvalidArgument, 0};
    }

    Array<String> arg_storage;
    arg_storage.reserve(argv.size());
    Array<char*> c_argv;
    c_argv.reserve(argv.size() + 1);
    for (usize i = 0; i < argv.size(); ++i) {
        arg_storage.push_back(String::from(argv[i]));
    }
    for (usize i = 0; i < arg_storage.size(); ++i) {
        c_argv.push_back(const_cast<char*>(arg_storage[i].c_str()));
    }
    c_argv.push_back(nullptr);

    String cwd_storage;
    const char* c_cwd = nullptr;
    if (!opts.cwd.empty()) {
        cwd_storage = String::from(opts.cwd);
        c_cwd = cwd_storage.c_str();
    }

    Array<String> env_names;
    Array<String> env_vals;
    if (!opts.env.empty()) {
        env_names.reserve(opts.env.size());
        env_vals.reserve(opts.env.size());
        for (usize i = 0; i < opts.env.size(); ++i) {
            if (opts.env[i].name.empty()) return Error{ErrorCode::InvalidArgument, 0};
            env_names.push_back(String::from(opts.env[i].name));
            env_vals.push_back(String::from(opts.env[i].value));
        }
    }

    int exec_pipe[2] = {-1, -1};
    if (!detail::create_cloexec_pipe(exec_pipe)) {
        return detail::errno_to_keel(errno);
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        const int err = errno;
        ::close(exec_pipe[0]);
        ::close(exec_pipe[1]);
        return detail::errno_to_keel(err);
    }

    if (pid == 0) {
        ::close(exec_pipe[0]);
        if (c_cwd && ::chdir(c_cwd) != 0) {
            int child_err = errno;
            const ssize_t ignored = ::write(exec_pipe[1], &child_err, sizeof(child_err));
            (void)ignored;
            ::_exit(127);
        }
        for (usize i = 0; i < env_names.size(); ++i) {
            ::setenv(env_names[i].c_str(), env_vals[i].c_str(), 1);
        }
        ::execvp(c_argv[0], c_argv.data());
        int child_err = errno;
        const ssize_t ignored = ::write(exec_pipe[1], &child_err, sizeof(child_err));
        (void)ignored;
        ::_exit(child_err == ENOENT ? 127 : 126);
    }

    ::close(exec_pipe[1]);
    int child_exec_errno = 0;
    ssize_t er = 0;
    do {
        er = ::read(exec_pipe[0], &child_exec_errno, sizeof(child_exec_errno));
    } while (er < 0 && errno == EINTR);
    ::close(exec_pipe[0]);

    if (er == static_cast<ssize_t>(sizeof(child_exec_errno))) {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        return detail::errno_to_keel(child_exec_errno);
    }

    ChildProcess out;
    out.m_handle = static_cast<usize>(pid);
    out.m_pid = as<u64>(pid);
    out.m_exited = false;
    return out;
}

Result<Optional<i32>> ChildProcess::try_wait() noexcept {
    if (m_exited) return Optional<i32>(m_exit_code);
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    int status = 0;
    const pid_t w = ::waitpid(static_cast<pid_t>(m_handle), &status, WNOHANG);
    if (w == 0) return Optional<i32>(kNullOpt);
    if (w < 0) return detail::errno_to_keel(errno);
    m_exit_code = detail::posix_child_impl::decode_wait_status(status);
    m_exited = true;
    m_handle = 0;
    return Optional<i32>(m_exit_code);
}

Result<i32> ChildProcess::wait() noexcept {
    if (m_exited) return m_exit_code;
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    int status = 0;
    while (::waitpid(static_cast<pid_t>(m_handle), &status, 0) < 0) {
        if (errno == EINTR) continue;
        return detail::errno_to_keel(errno);
    }
    m_exit_code = detail::posix_child_impl::decode_wait_status(status);
    m_exited = true;
    m_handle = 0;
    return m_exit_code;
}

Result<i32> ChildProcess::wait_for_ms(u64 timeout_ms) noexcept {
    if (m_exited) return m_exit_code;
    if (m_handle == 0) return Error{ErrorCode::InvalidArgument, 0};
    const u64 start = monotonic_ns();
    const u64 max_add_ms = (Limits<u64>::kMax - start) / 1000000ULL;
    const u64 deadline = (timeout_ms >= max_add_ms) ? Limits<u64>::kMax : (start + timeout_ms * 1000000ULL);
    for (;;) {
        int status = 0;
        const pid_t w = ::waitpid(static_cast<pid_t>(m_handle), &status, WNOHANG);
        if (w > 0) {
            m_exit_code = detail::posix_child_impl::decode_wait_status(status);
            m_exited = true;
            m_handle = 0;
            return m_exit_code;
        }
        if (w < 0 && errno != EINTR) {
            return detail::errno_to_keel(errno);
        }
        if (monotonic_ns() >= deadline) {
            return Error{ErrorCode::TimedOut, 0};
        }
        sleep_ms(1);
    }
}

Error ChildProcess::kill() noexcept {
    if (m_exited || m_handle == 0) return Error::ok();
    if (::kill(static_cast<pid_t>(m_handle), SIGKILL) != 0 && errno != ESRCH) {
        return detail::errno_to_keel(errno);
    }
    return Error::ok();
}

Result<Array<String>> process_args(Allocator* alloc) {
    Allocator* a = alloc ? alloc : default_allocator();
    Array<String> out(a);
#if defined(__APPLE__)
    int* argc_ptr = _NSGetArgc();
    char*** argv_ptr = _NSGetArgv();
    if (argc_ptr && argv_ptr && *argv_ptr) {
        const int argc = *argc_ptr;
        char** argv = *argv_ptr;
        out.reserve(as<usize>(argc > 0 ? argc : 0));
        for (int i = 0; i < argc; ++i) {
            out.push_back(String::from(argv[i] ? StringRef(argv[i]) : StringRef{}, a));
        }
    }
    return out;
#elif defined(__linux__)
    const int fd = ::open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return detail::errno_to_keel(errno);
    Array<char> raw(a);
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            ::close(fd);
            return detail::errno_to_keel(e);
        }
        if (n == 0) break;
        const usize prev = raw.size();
        raw.resize(prev + as<usize>(n));
        mem_copy(raw.data() + prev, buf, as<usize>(n));
    }
    ::close(fd);
    usize start = 0;
    for (usize i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\0') {
            out.push_back(String::from(StringRef(raw.data() + start, i - start), a));
            start = i + 1u;
        }
    }
    if (start < raw.size()) {
        out.push_back(String::from(StringRef(raw.data() + start, raw.size() - start), a));
    }
    return out;
#else
    return out;
#endif
}

} // namespace keel

#endif
