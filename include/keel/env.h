#pragma once

#include "keel/arena.h"
#include "keel/error.h"
#include "keel/number.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace keel {

// Reads environment variable `name`. Returns kNullOpt if unset (or invalid name).
// Distinguishes an unset variable (kNullOpt) from an explicitly empty value (String("")).
[[nodiscard]] Optional<String> env_get(StringRef name, Allocator* alloc = nullptr);

// Reads environment variable `name`, returning an empty String if unset.
[[nodiscard]] String env_get_or_empty(StringRef name, Allocator* alloc = nullptr);

// Returns true iff environment variable `name` is currently set (even if empty).
[[nodiscard]] bool env_has(StringRef name) noexcept;

// Sets environment variable `name` to `value` (overwriting any existing value).
// Rejects empty names or names containing '=' or '\0' with ErrorCode::InvalidArgument.
[[nodiscard]] Error env_set(StringRef name, StringRef value) noexcept;

// Removes environment variable `name` (returns Ok if already unset).
// Rejects empty names or names containing '=' or '\0' with ErrorCode::InvalidArgument.
[[nodiscard]] Error env_unset(StringRef name) noexcept;

// Reads environment variable `name` using scratch memory (0 heap allocations for scalar T) and parses it as `T`.
// Returns `kNullOpt` if unset, or `Result<T, ParseError>` if set.
template <Parsable T>
[[nodiscard]] Optional<Result<T, ParseError>> env_parse(StringRef name) {
    ArenaTemp scratch = get_scratch();
    Optional<String> raw = env_get(name, scratch.allocator());
    if (!raw.has_value()) return kNullOpt;
    return Result<T, ParseError>(parse<T>(raw->as_ref()));
}

// Reads and parses environment variable `name` as `T`, returning `fallback` if unset or malformed.
template <Parsable T>
[[nodiscard]] T env_get_or(StringRef name, T fallback) {
    ArenaTemp scratch = get_scratch();
    Optional<String> raw = env_get(name, scratch.allocator());
    if (!raw.has_value()) return fallback;
    return parse_or<T>(raw->as_ref(), keel::move(fallback));
}

} // namespace keel
