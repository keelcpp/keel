# Changelog

All notable changes to `keelcpp/keel` are documented in this file.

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
