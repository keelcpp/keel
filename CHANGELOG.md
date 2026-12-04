# Changelog

All notable changes to `keelcpp/keel` are documented in this file.

## [1.5.2] - 2026-12-04

### Added
- **`KEEL_TRY_SET(lhs, ...)` & parenthesized LHS support in `KEEL_TRY_ASSIGN` (`keel/result.h`)**:
  - `KEEL_TRY_SET` single-statement macro (`do { ... } while (0)`) for assigning into an existing variable with immediate temporary `Result` destruction and safe use inside unbraced `if`/`else` branches.
  - Parenthesized LHS unwrapping (`KEEL_UNPAREN_`) in `KEEL_TRY_ASSIGN` / `KEEL_TRY_SET` supporting multi-parameter template declarations and structured bindings containing commas (e.g., `KEEL_TRY_ASSIGN((Pair<u64, u16> p), ...)` and `KEEL_TRY_ASSIGN((auto [a, b]), ...)`).
- **`ParseError::ok()` & `error()` propagation (`keel/error.h`)**:
  - `ParseError` now works directly with `KEEL_TRY(...)` alongside `Error` and `Result`.

### Changed
- **Zero-copy `auto&&` binding & ref-qualified `error()` across `Result`, `Error`, and `ParseError` (`keel/result.h`, `keel/error.h`)**:
  - Added full `&`, `const&`, `&&`, and `const&&` ref-qualified `error()` overloads on `Result<T, E>`, `Result<void, E>` (plus `Result<void, E>(E&&)` move constructor), `Error`, and `ParseError`, enabling move-only error types `E` without copying.
  - Converted `KEEL_TRY`, `KEEL_TRY_ASSIGN`, and `KEEL_TRY_SET` right-hand expressions to variadic `__VA_ARGS__` (accepting template arguments with commas) and `auto&&` + `keel::forward` binding (zero extra copies when inspecting lvalue `Result`s).

## [1.5.1] - 2026-12-03

### Added
- **File resize & filesystem block preallocation (`keel/io.h`, `src/io.cpp`)**:
  - `File::resize(u64 new_size)` (`SetFileInformationByHandle(FileEndOfFileInfo)` on Windows, `ftruncate` on POSIX) for `O(1)` sparse growth and exact EOF truncation without disturbing the seek cursor.
  - `File::preallocate(u64 total_bytes)` (`SetFileInformationByHandle(FileAllocationInfo)` on Windows, `fallocate(FALLOC_FL_KEEP_SIZE)` on Linux) for reserving contiguous filesystem extents ahead of high-rate sequential writes without advancing logical EOF.
- **Locale queries & localized number formatting (`keel/sysinfo.h`, `keel/number.h`, `src/sysinfo.cpp`, `src/number.cpp`)**:
  - BCP-47 locale detection/canonicalization and grouped localized number formatting/parsing.

## [1.5.0] - 2026-12-02

### Added
- **SIMD/SWAR + Crochemore–Perrin Two-Way `O(N + M)` search engine (`keel/memory.h`, `src/memory.cpp`, `keel/core.h`)**:
  - `mem_chr`, `mem_rchr`, `mem_find`, and `mem_rfind` with x86-64 128-byte `AVX2` rare-byte highway + `SSE2`, ARM64 `NEON`, 64-bit `SWAR` fallback, and automatic `O(N + M)` time / `O(1)` space Crochemore–Perrin Two-Way fallback on periodic inputs.
  - `IsBytewiseEqualityComparable<T>` trait safely gating bytewise SIMD acceleration without false matches on padded structs, `-0.0`/`NaN` floats, or `StringRef`.
- **Zero-header iterator protocol, concepts & views (`keel/iter.h`, `keel/keel.h`)**:
  - `ArrowProxy<T>`, `ContiguousRange<R>`, `MutContiguousRange<R>`, `IterableRange<R>`, `ReverseIterator<Iter>`, and lifetime-safe `keel::reversed(range)` and `keel::enumerate(range, start)` adapters.
- **String search, zero-allocation splitters, CRTP symmetry & UTF-8 views (`keel/ref.h`, `keel/string.h`, `keel/utf8.h`, `src/utf8.cpp`)**:
  - Hybrid `constexpr` + SIMD `StringRef::find` / `rfind(..., from)`, `ByteSet256`-backed `O(N + |set|)` `find_first_of` / `find_first_not_of` / `find_last_of` / `find_last_not_of`, `find_if` / `rfind_if`, `consume_prefix` / `consume_suffix`, `trim_chars` / `trim_if`, `rsplit_once`, `rfind_ignore_ascii_case`, and lazy `split`, `split_any`, and `lines` views.
  - Unified zero-overhead `detail::StringReadMixin` across `String`, `SmallString<N>`, and `FixedString<N>` (preserving `FixedString` trivial copyability and exact layout).
  - Lazy `utf8_codepoints(str)`, `utf8_codepoint_spans(str)`, and `from` byte offset parameter on `utf8_find_case_insensitive(_range)`.
- **Array search, `SpanReadMixin` & contiguous-range `algo.h` ergonomics (`keel/ref.h`, `keel/array.h`, `keel/small_array.h`, `keel/static_array.h`, `keel/arena.h`, `keel/algo.h`)**:
  - `find`, `rfind`, `find_if`, `rfind_if`, `find_ptr`, `find_if_ptr`, `contains`, `starts_with`, `ends_with`, `find_slice`, `rfind_slice`, and reverse iterators across `ArrayRef`, `MutArrayRef`, `Array`, `SmallArray`, `FixedArray`, `ArenaArray`, and aggregate `StaticArray`, plus `retain` / `erase_if`.
  - Direct `ContiguousRange` / `MutContiguousRange` overloads across `keel/algo.h` (without `.as_ref()`), plus `find_last`, `find_last_if`, `contains`, `search`, `equal_range`, `is_sorted`, `is_sorted_until`, `min_element`, `max_element`, `minmax_element`, `min_index`, `max_index`, `partition`, `stable_partition`, `next_permutation`, `prev_permutation`, `accumulate`, `erase_if`, and `erase_value`.
- **Container iterators & tombstone-reclaiming erasure (`keel/ring.h`, `keel/hash_map.h`, `keel/hash_set.h`, `keel/lru_cache.h`)**:
  - Full random-access `RingIterator` + reverse iterators and `find` / `rfind` / `contains` on `Ring`, `SmallRing`, and `FixedRing`.
  - `HashMap` / `HashSet` `find(key) -> Iterator`, `erase(Iterator)`, backwards tombstone chain reclamation on deletion before `kCtrlEmpty`, `retain` / `erase_if`, and `HashMap::keys()` / `values()` views.
  - Bidirectional MRU/LRU iterators (`begin`/`end`, `rbegin`/`rend`), `remove(key)` with freelist slot reuse, and `retain` / `erase_if` on `LruCache`.

### Fixed & Hardened
- **Sanitizer compatibility in `thread_stack_remaining_bytes()` (`src/process.cpp`)**:
  - Used `__builtin_frame_address(0)` on Clang/GCC so stack-remaining queries read the real OS stack frame even when Clang AddressSanitizer `detect_stack_use_after_return=1` allocates locals on the FakeStack.

## [1.4.0] - 2026-12-02

### Added
- **Hardware CPU topology, cache hierarchy, container quotas & brand query (`keel/sysinfo.h`, `src/sysinfo.cpp`)**:
  - `CpuTopology` and `sys_cpu_topology()` reporting `logical_cores`, `physical_cores`, hybrid `performance_cores` / `efficiency_cores` (Apple Silicon `perflevel`, Windows `EfficiencyClass`, Linux `cpu_capacity`/`acpi_cppc`/Intel hybrid CPUID), `available_cores` (respecting `sched_getaffinity`, Windows/FreeBSD process affinity, and Linux cgroup v1/v2 container CPU quotas), `packages`, `numa_nodes`, `cache_line_bytes`, and `l1d_bytes` / `l2_bytes` / `l3_bytes`.
  - Convenience shortcuts `sys_physical_cpu_count()`, `sys_available_cpu_count()`, and cached `sys_cpu_brand(Allocator*)`.
- **Runtime SIMD / ISA capability detection (`keel/sysinfo.h`, `src/sysinfo.cpp`)**:
  - `CpuFeatures` and `sys_cpu_features()` detecting x86/x86_64 (`sse2`..`sse4_2`, `popcnt`, `bmi1`/`bmi2`, `lzcnt`, `avx`, `avx2`, `fma`, `f16c`, `avx512f`/`bw`/`dq`/`vl`/`vnni` gated by OS `XGETBV`), ARM64 (`neon`, `fp16`, `dotprod`, `sve`, `sve2` + runtime SVE vector length), RISC-V (`rvv`), WebAssembly (`wasm_simd128`), and `max_simd_bytes`.
- **Spin-wait & cache-line isolation primitives (`keel/atomic.h`, `src/atomic.cpp`)**:
  - `keel::cpu_pause()` (`pause` on x86, `yield` on ARM, `pause` hint on RISC-V, out-of-line on MSVC without `<intrin.h>` header pollution) and `keel::kCacheLineSize` (`128` on Apple Silicon, `64` elsewhere).
- **Collaborative SPMD team execution & barrier (`keel/thread_pool.h`, `src/thread_pool.cpp`)**:
  - Cache-line isolated user-space sense-reversing `TeamBarrier`, `parallel_team(num_threads, fn(tid, nt, barrier))` with lazy worker spawning and selective slot wakeup, and unified `in_parallel_region()` preventing nested oversubscription across `ThreadPool::run`, `parallel_for`, and `parallel_team`.

### Fixed & Hardened
- **Process-exit safety for global thread pools (`src/thread_pool.cpp`)**:
  - Placed `ThreadPool::global()` and the `parallel_team` pool in immortal static storage with explicit process-exit hooks (loader-lock-safe handle close without `WaitForSingleObject` on Windows, clean worker `join` on POSIX, and 1-thread inline fallback for late static destructors), and sized default `ThreadPool` worker count to `sys_available_cpu_count()`.

## [1.3.0] - 2026-11-30

### Added
- **2D matrix slicing ergonomics (`keel/md_ref.h`)**:
  - `row(i) -> StridedVecRef<T>` / `MutStridedVecRef<T>` on column-major `MatRef<T>` / `MutMatRef<T>` and `col(j) -> StridedVecRef<T>` / `MutStridedVecRef<T>` on row-major `RowMatRef<T>` / `MutRowMatRef<T>`, plus `row(i)` / `col(j)` on 2D `StridedMdRef` / `MutStridedMdRef`.
  - `submatrix(row_offset, col_offset, row_count, col_count)` on 2D `MdRef`, `MutMdRef`, `StridedMdRef`, and `MutStridedMdRef`.
  - `diag(isize offset = 0)` on all 2D matrix views, returning a zero-copy `StridedVecRef<T>` / `MutStridedVecRef<T>` over the main, super-, or sub-diagonal.
  - 1D indexing and slicing (`operator[](i)` and `slice(offset, count, step)`) on `StridedVecRef<T>` / `MutStridedVecRef<T>` (plus `operator[](i)` on 1D `MdRef` / `MutMdRef`) for symmetry with `ArrayRef` / `MutArrayRef`.
  - Implicit 1-step contiguous-to-strided conversions (`MutMdRef -> StridedMdRef`, `ArrayRef` / `MutArrayRef -> StridedVecRef`, `MutArrayRef -> MutStridedVecRef`).

### Fixed & Improved
- **Strided view conversion safety (`keel/ref.h`, `keel/md_ref.h`)**:
  - Prevented `StridedMdRef` and `MutStridedMdRef` from implicitly converting to contiguous `ArrayRef<T>`, `MutArrayRef<T>`, or `StringRef` via range constructors (`!detail::kIsStridedMdRef`), eliminating silent stride loss.

## [1.2.0] - 2026-11-30

### Added
- **Stack-first path builders (`keel/fs.h`, `src/fs.cpp`)**:
  - `path_join_buf(a, b)`, `path_join_buf(a, b, c)`, `path_join_buf(a, b, c, d)`, `path_join_parts_buf(parts)`, and `path_normalize_buf(path)` returning `PathBuf` (`SmallString<256>`) by value with NRVO and zero heap allocations for paths up to 255 bytes.
  - `path_normalize_into(StringRef, PathBuf&)` and `path_normalize_into(StringRef, SmallString<N>&)` overloads.

### Fixed & Improved
- **Overwriting & self-aliasing safety in `path_join_into` / `path_normalize_into` (`keel/fs.h`, `src/fs.cpp`)**:
  - `path_join_into` and `path_normalize_into` now cleanly overwrite `out` (preventing stale concatenation when reusing a `PathBuf` or `String` across loop iterations) and safely handle self-aliasing (`a` or `b` overlapping `out`).
- **Header identifier hygiene (`keel/md_ref.h`)**:
  - Standardized all remaining internal/local `camelCase` identifiers in `keel/md_ref.h` to `snake_case`.
- **Purely real / imaginary divisor fast paths in `Complex::operator/=` (`keel/complex.h`)**:
  - Added exact fast paths when `rhs.im == 0` or `rhs.re == 0`, avoiding spurious MSVC `/O2 /W4` `C4723` divide-by-zero warnings when dividing by `Complex(x, 0)`.
- **Non-interactive assertion failure on Windows Debug CRT (`src/core.cpp`)**:
  - `detail::assert_fail` now suppresses modal Windows Debug CRT `abort()` dialogs (`_set_abort_behavior`) so `KEEL_ASSERT` / `KEEL_DEBUG_ASSERT` failures terminate cleanly in headless test runners.

## [1.1.0] - 2026-11-30

### Added
- **`MdRef` / `MutMdRef` / `StridedMdRef` / `MutStridedMdRef` fallible factories (`keel/md_ref.h`)**:
  - `try_from(...)` static factories returning `Optional<...>` (`kNullOpt` on `nullptr`, zero/negative extents, extent product overflow, undersized buffer, or out-of-bounds strides) without ever triggering `KEEL_BOUNDS_ASSERT`, usable in `constexpr` contexts and on 32-bit `usize` (WASM).
  - Public layout validation helpers `keel::is_valid_md_shape`, `keel::is_valid_md_buffer`, and `keel::is_valid_strided_layout`.
- **Debug assertions & version macros (`keel/core.h`)**:
  - `KEEL_DEBUG_ASSERT(cond)` (compiles to a no-op under `NDEBUG` or `KEEL_DISABLE_ASSERTS`).
  - `KEEL_VERSION_MAJOR`, `KEEL_VERSION_MINOR`, `KEEL_VERSION_PATCH`, and `KEEL_VERSION_CODE` (`10100`).
- **Expanded Unicode case mapping (`keel/utf8.h`)**:
  - Extended `constexpr` `utf8_to_lower` / `utf8_to_upper` and `utf8_find_case_insensitive_range` to cover Latin Extended-A/B (`U+0100..U+024F`, including Polish, Czech, Hungarian, Romanian, and Turkish), Greek (`U+0370..U+03FF`, including final sigma folding `ς`/`σ`), and Extended Cyrillic (`U+0400..U+04FF`).

### Performance
- **Zero-scratch / zero-allocation fixed & inline formatting (`keel/format.h`, `src/format.cpp`)**:
  - `vformat_buf` / `format_buf` and `FixedString<N>` now format directly into the caller-provided `char*` buffer without touching TLS `get_scratch()` or allocating a temporary `String`, while preserving UTF-8 codepoint-boundary truncation.
  - `vformat_into(SmallString<N>&)` / `format_into(SmallString<N>&)` / `format_small` write directly into `SmallString<N>` without intermediate `ArenaTemp` scratch buffers.
- **Vectorized MSVC runtime `StringRef` length & comparison (`keel/ref.h`, `src/memory.cpp`)**:
  - `detail::cstr_len` and `detail::char_cmp` dispatch to CRT `strlen` / `memcmp` at runtime under MSVC via `__builtin_is_constant_evaluated()` while keeping scalar `constexpr` evaluation and zero STL headers in `include/`.

### CMake
- Switched `keelConfigVersion.cmake` compatibility policy from `SameMinorVersion` to `SameMajorVersion` for SemVer `1.x` compatibility.

---

## [1.0.0] - 2026-11-30

### Breaking Changes & Migration Notes (from `0.x`)
- **Parameter order standardization (`keel/algo.h`)**:
  - `copy_n(ArrayRef<T> src, usize count, MutArrayRef<T> dst)` now places outputs after inputs/parameters.
- **Checked arithmetic (`keel/core.h`, `keel/math.h`)**:
  - `checked_add`, `checked_sub`, `checked_mul` return `Optional<T>` instead of taking out-parameters.
- **UTF-8 word boundaries (`keel/utf8.h`)**:
  - `utf8_word_bounds_at` returns `Utf8ByteRange{start, end}` instead of taking out-references.
- **Error codes (`keel/error.h`)**:
  - Consolidated `ErrorCode::NotConverged` (replacing `NoConvergence`).
- **Multidimensional views (`keel/md_ref.h`, `keel/ref.h`)**:
  - Constructors of `MdRef`, `MutMdRef`, `StridedMdRef`, and `MutStridedMdRef` enforce `KEEL_BOUNDS_ASSERT` when a non-empty shape (`total > 0`) is paired with `nullptr`, an undersized buffer, or out-of-bounds strides.
  - Added 3D aliases `VolRef<T>`, `MutVolRef<T>`, `RowVolRef<T>`, `MutRowVolRef<T>`, `StridedVolRef<T>`, `MutStridedVolRef<T>` in `keel/md_ref.h`.
  - Added `.first(n)`, `.last(n)`, `.drop_front(n)`, `.drop_back(n)`, `.size_bytes()`, `.as_bytes()`, `.as_mut_bytes()` to `ArrayRef<T>` and `MutArrayRef<T>`.
- **Lifetime annotations (`keel/core.h`)**:
  - Added `KEEL_LIFETIMEBOUND` across view-returning accessors on owning containers.
