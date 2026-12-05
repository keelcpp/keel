# keel

**keel** is a lightweight, zero-dependency C++20 foundation library licensed under **0BSD**.

It complements the C++ standard library where `std` is heavy in compile time, Debug runtime overhead, or hidden allocations, while transparently accepting `std` types at API boundaries via non-owning `Ref` views.

## SAST Tools

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

## Design Principles

1. **Featherweight Headers**: Every public header (`include/keel/*.h`) is ~100–250 lines and transitively includes **only** `<cstddef>`, `<cstdint>`, and `<new>` (enforced in CI via `/showIncludes` and `-H`).
2. **Exception & RTTI Neutral**: Compiles cleanly with `-fno-exceptions -fno-rtti` (`/EHs-c- /GR-`), while remaining RAII-safe if user callbacks throw.
3. **Explicit Ownership & Allocation**: Move-only containers with explicit `.clone()`. Runtime `Allocator*` pointer stored in containers (no template bloat). First-class virtual-memory `Arena` and thread-local `get_scratch()` arenas.
4. **Debug Performance**: Flat data structures, shallow templates, no base-class chains, compiler builtin traits instead of `<type_traits>`.
5. **UTF-8 Everywhere**: All strings and filesystem paths are UTF-8 with `/` separators; UTF-16 conversion and `\\?\` long-path prefixes are hidden inside the Windows platform layer.

## Modules

| Header | Contents |
| :--- | :--- |
| `keel/core.h` | `i8`..`u64`, `f32`/`f64`, `isize`, `usize`, `KEEL_ASSERT`, builtin type traits, `as`/`narrow`/`saturate`/`to_underlying`/`from_underlying`, `move`/`forward` |
| `keel/math.h` | `kPi`/`kTau`, `deg_to_rad`, `Limits<T>`, `constexpr abs`/`sqr`/`sign`, `is_nan`/`is_finite`, `round_i32`/`round_i64`/`round_sat`, `floor_i32`/`ceil_i32`, `lerp`/`remap` |
| `keel/complex.h` | Flat `Complex<T>`, `c32`/`c64` aliases, `constexpr` arithmetic & Smith division, `conj`, `norm_sq`, `abs`, `arg`, `polar` |
| `keel/bits.h` | Bit ops (`countl_zero`, `popcount`, `bit_ceil`, `byteswap`), `checked_add`/`sub`/`mul`, `sat_add`/`sub`/`mul`/`sat_cast`, endian `read_le/be*` & `write_le/be*` |
| `keel/hash.h` | Fast 64-bit `hash_bytes`, `hash_u64`, `hash_combine`, `constexpr` `Fnv1aHasher` / `hash_args` / `hash_append`, `keel_hash` / `HashAppend<T>`, `Hash<T>`, `Equal<T>` |
| `keel/memory.h` | `Allocator` (`alloc_bytes`, `try_alloc_bytes`, `kSimdAlign`), `default_allocator`, `set_oom_handler`, raw memory primitives |
| `keel/arena.h` | Virtual-memory `Arena` (with overflow block spillover & in-place top `realloc`), `ArenaTemp`, `alloc_slice`/`zero_slice`, `ArenaArray<T>`, thread-local `get_scratch` |
| `keel/pool.h` | Generational slot `Pool<T>` and 64-bit `Handle<T>` |
| `keel/ref.h` | Non-owning `StringRef`, `ArrayRef<T>`, `MutArrayRef<T>`, `FunctionRef<Sig>` (accept `std` ranges without `#include`s) |
| `keel/error.h` | Value-type `Error`, `ErrorCode`, `ParseError`, `error_message` |
| `keel/exception.h` | Zero-heap `Exception : std::exception` (`Exception::format`, `Exception::with_error`) when exceptions are enabled |
| `keel/result.h` | `Result<T, E>`, `KEEL_TRY`, `KEEL_TRY_ASSIGN` |
| `keel/optional.h` | Trivially-copyable `Optional<T>`, `SentinelOptional<T, Sentinel>`, `try_narrow<To>`, and `try_enum<E>` |
| `keel/function_ref.h` | Standalone 2-pointer non-owning `FunctionRef<R(Args...)>` |
| `keel/function.h` | Move-only `FixedFunction<Sig, N>`, `SmallFunction<Sig, N>`, and `Allocator*`-backed `Function<Sig>` |
| `keel/array.h` | `FixedArray<T, N>`, `SmallArray<T, N>`, and dynamic `Array<T>` (`push_back`, `remove_at`, `swap_remove`, `clone`) |
| `keel/small_array.h` | Standalone `FixedArray<T, N>` and small-buffer optimized `SmallArray<T, N>` |
| `keel/ring.h` | `FixedRing<T, N>`, `SmallRing<T, N>`, and power-of-two circular `Ring<T>` (`Deque<T>`) |
| `keel/hash_map.h` | Flat open-addressed `HashMap<K, V>` with 1-byte metadata tags & heterogeneous lookup |
| `keel/hash_set.h` | Flat open-addressed `HashSet<K>` |
| `keel/lru_cache.h` | Fixed-capacity intrusive-index `LruCache<K, V, Capacity>` with heterogeneous lookup |
| `keel/rtree.h` | Flat STR-packed 2D/3D spatial `RTree<Id, Coord, Dim, NodeCap>` |
| `keel/algo.h` | Move-only hybrid introsort (`sort`), `binary_search`, `lower_bound`, `upper_bound` |
| `keel/string.h` | `FixedString<N>`, `SmallString<N>`, and move-only UTF-8 `String` (`from`, `assign`, `c_str()`) |
| `keel/utf8.h` | `utf8_validate`, `utf8_decode_next`, `utf8_encode`, `utf8_codepoint_count` |
| `keel/number.h` | Locale-independent integer & shortest round-trip IEEE-754 float/double parsing & formatting |
| `keel/format.h` | Type-safe `format`, `format_small`, `format_fixed`, `format_into`, `format_arena`, `format_buf`, `print` |
| `keel/fs.h` | UTF-8 path manipulation (`PathBuf`, `path_append`, `path_join`, `path_normalize`) and OS filesystem operations (`fs_home_dir`, `fs_config/data/cache_dir`, `fs_exe_path/dir`, `fs_walk_dir`, `fs_remove_all`, `fs_realpath`) |
| `keel/io.h` | Move-only `File` with sticky write errors and console I/O |
| `keel/process.h` | Subprocess execution (`process_run`, `process_run_shell`, `process_which`), `process_id`, `process_rss_bytes`, `process_cpu_time_ns`, and single-instance `ProcessLock` |
| `keel/thread_pool.h` | Zero-allocation persistent worker pool (`ThreadPool`, `parallel_for`, `hardware_concurrency`) |
| `keel/interop_std.h` | Opt-in conversions to `std::string`, `std::string_view`, `std::vector`, `std::span`, `std::optional`, `std::complex`, and PMR bridges (`PmrAllocatorBridge`, `AllocatorMemoryResource`) |

## Opt-In CMake Guidelines Enforcement

Downstream targets can voluntarily enforce `keel` coding guidelines (`keel::*` fixed/pointer-sized integers instead of `<cstdint>` / raw `int`, zero-STL header/source discipline, C++ `<exception>` support, and optional standalone header compilation checks):

```cmake
find_package(keel REQUIRED) # or add_subdirectory(keel)

keel_enforce_guidelines(my_target
    SCOPE ALL                        # ALL | HEADERS_ONLY
    BAN_RAW_INTS ALL                 # ALL (ON) | HEADERS_ONLY | OFF
    HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
    ALLOWED_ANGLE_PREFIXES "myproj/" # `keel/` is always allowed
    STANDALONE_HEADERS ON
)
```

Violations are collected across all files and reported with exact `file:line:` diagnostics; clean files are cached by `(mtime, size)` per file for fast incremental rebuilds. Annotate unavoidable C/OS ABI boundary lines with `// keel-lint: ignore`.

## Building & Running Tests

```bash
cmake -B build
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

## License

Zero-Clause BSD ([0BSD](LICENSE)).
