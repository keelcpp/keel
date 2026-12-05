#pragma once

#include "keel/core.h"

namespace keel {

// High-quality 64-bit avalanche mixer (SplitMix64 / Murmur3 finalizer)
[[nodiscard]] constexpr u64 hash_u64(u64 x) noexcept {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

[[nodiscard]] constexpr u64 hash_combine(u64 seed, u64 val) noexcept {
    return hash_u64(seed ^ (val + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2)));
}

template <typename... Args>
[[nodiscard]] constexpr u64 hash_combine_all(u64 seed, const Args&... vals) noexcept {
    ((seed = hash_combine(seed, as<u64>(vals))), ...);
    return seed;
}

inline constexpr u64 kFnv1aOffsetBasis = 14695981039346656037ULL;
inline constexpr u64 kFnv1aPrime = 1099511628211ULL;

[[nodiscard]] constexpr u64 fnv1a64_u8(u8 byte, u64 hash = kFnv1aOffsetBasis) noexcept {
    hash ^= as<u64>(byte);
    hash *= kFnv1aPrime;
    return hash;
}

template <typename T>
    requires IsIntegral<T>
[[nodiscard]] constexpr u64 fnv1a64_int(T val, u64 hash = kFnv1aOffsetBasis) noexcept {
    using CleanT = RemoveCv<T>;
    if constexpr (IsSame<CleanT, bool>) {
        return fnv1a64_u8(val ? u8{1} : u8{0}, hash);
    } else if constexpr (sizeof(CleanT) == 1) {
        return fnv1a64_u8(bit_cast<u8>(val), hash);
    } else if constexpr (sizeof(CleanT) == 2) {
        const u16 u = bit_cast<u16>(val);
        hash = fnv1a64_u8(as<u8>(u & 0xFFu), hash);
        return fnv1a64_u8(as<u8>((u >> 8) & 0xFFu), hash);
    } else if constexpr (sizeof(CleanT) == 4) {
        const u32 u = bit_cast<u32>(val);
        for (usize i = 0; i < 4; ++i) {
            hash = fnv1a64_u8(as<u8>((u >> (i * 8)) & 0xFFu), hash);
        }
        return hash;
    } else {
        const u64 u = as<u64>(val);
        for (usize i = 0; i < sizeof(CleanT); ++i) {
            hash = fnv1a64_u8(as<u8>((u >> (i * 8)) & 0xFFu), hash);
        }
        return hash;
    }
}

[[nodiscard]] constexpr u64 fnv1a64_f32(f32 val, u64 hash = kFnv1aOffsetBasis) noexcept {
    const u32 bits = (val == 0.0f) ? 0u : ((val != val) ? 0x7FC00000u : bit_cast<u32>(val)); //-V501
    return fnv1a64_int(bits, hash);
}

[[nodiscard]] constexpr u64 fnv1a64_f64(f64 val, u64 hash = kFnv1aOffsetBasis) noexcept {
    const u64 bits = (val == 0.0) ? 0ULL : ((val != val) ? 0x7FF8000000000000ULL : bit_cast<u64>(val)); //-V501
    return fnv1a64_int(bits, hash);
}

[[nodiscard]] inline u64 fnv1a64_bytes(const void* data, usize len, u64 hash = kFnv1aOffsetBasis) noexcept {
    const auto* bytes = static_cast<const u8*>(data);
    for (usize i = 0; i < len; ++i) {
        hash ^= as<u64>(bytes[i]);
        hash *= kFnv1aPrime;
    }
    return hash;
}

[[nodiscard]] constexpr u64 fnv1a64_chars(const char* str, usize len, u64 hash = kFnv1aOffsetBasis) noexcept {
    for (usize i = 0; i < len; ++i) {
        hash ^= as<u64>(as<u8>(str[i]));
        hash *= kFnv1aPrime;
    }
    return hash;
}

[[nodiscard]] u64 hash_bytes(const void* data, usize len, u64 seed = 0x9e3779b97f4a7c15ULL) noexcept;

// ============================================================================
// Algorithm-agnostic value-hashing protocol (`keel_hash` / `HashAppend<T>`)
// ============================================================================

template <typename T> struct HashAppend;

namespace detail {

template <typename T> inline constexpr bool IsCharArray = false;
template <usize N> inline constexpr bool IsCharArray<char[N]> = true;
template <usize N> inline constexpr bool IsCharArray<const char[N]> = true;

[[nodiscard]] constexpr usize hash_cstr_len(const char* s) noexcept {
    if (!s) return 0;
#if defined(__clang__) || defined(__GNUC__)
    return __builtin_strlen(s);
#else
    usize n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    return n;
#endif
}

template <typename T, typename H>
concept HasAdlKeelHash = requires(H& h, const T& v) {
    keel_hash(h, v);
};

template <typename T, typename H>
concept HasMemberKeelHash = requires(H& h, const T& v) {
    v.keel_hash(h);
};

template <typename T>
concept IsCharRange =
    (!IsPointer<T>) && (!IsCharArray<T>) &&
    requires(const T& r) {
        r.data();
        r.size();
        requires IsConvertible<decltype(r.data()), const char*>;
        requires IsIntegral<RemoveCvRef<decltype(r.size())>>;
    };

template <typename T, typename H>
concept DefaultHashAppendable =
    IsIntegral<T> || IsEnum<T> || IsSame<T, f32> || IsSame<T, f64> ||
    IsSame<T, decltype(nullptr)> || IsCharArray<T> ||
    IsSame<T, const char*> || IsSame<T, char*> || IsPointer<T> ||
    HasAdlKeelHash<T, H> || HasMemberKeelHash<T, H> || IsCharRange<T>;

} // namespace detail

struct Fnv1aHasher {
    u64 state = kFnv1aOffsetBasis;

    constexpr Fnv1aHasher() noexcept = default;
    constexpr explicit Fnv1aHasher(u64 seed) noexcept : state(seed) {}

    constexpr Fnv1aHasher& add_u8(u8 byte) noexcept {
        state = fnv1a64_u8(byte, state);
        return *this;
    }

    template <typename T>
        requires IsIntegral<T>
    constexpr Fnv1aHasher& add_int(T val) noexcept {
        state = fnv1a64_int(val, state);
        return *this;
    }

    constexpr Fnv1aHasher& add_f32(f32 val) noexcept {
        state = fnv1a64_f32(val, state);
        return *this;
    }

    constexpr Fnv1aHasher& add_f64(f64 val) noexcept {
        state = fnv1a64_f64(val, state);
        return *this;
    }

    constexpr Fnv1aHasher& add_chars(const char* str, usize len) noexcept {
        if (len > 0 && str != nullptr) {
            state = fnv1a64_chars(str, len, state);
        }
        return *this;
    }

    Fnv1aHasher& add_bytes(const void* data, usize len) noexcept {
        if (len > 0 && data != nullptr) {
            state = fnv1a64_bytes(data, len, state);
        }
        return *this;
    }

    template <typename... Args>
        requires(requires(Fnv1aHasher& h, const RemoveCvRef<Args>& a) {
            HashAppend<RemoveCvRef<Args>>::append(h, a);
        } && ...)
    constexpr Fnv1aHasher& add(const Args&... args) noexcept {
        (HashAppend<RemoveCvRef<Args>>::append(*this, args), ...);
        return *this;
    }

    [[nodiscard]] constexpr u64 finish() const noexcept { return state; }
};

using Hasher = Fnv1aHasher;

template <typename T, typename H = Hasher>
concept Hashable = requires(H& h, const RemoveCvRef<T>& val) {
    HashAppend<RemoveCvRef<T>>::append(h, val);
};

template <typename T> struct HashAppend {
    template <typename H>
        requires detail::DefaultHashAppendable<T, H>
    static constexpr void append(H& h, const T& val) noexcept {
        if constexpr (IsIntegral<T>) {
            h.add_int(val);
        } else if constexpr (IsEnum<T>) {
            h.add_int(to_underlying(val));
        } else if constexpr (IsSame<T, f32>) {
            h.add_f32(val);
        } else if constexpr (IsSame<T, f64>) {
            h.add_f64(val);
        } else if constexpr (IsSame<T, decltype(nullptr)>) {
            h.add_int(usize{0});
        } else if constexpr (detail::IsCharArray<T> || IsSame<T, const char*> || IsSame<T, char*>) {
            const char* s = val;
            const usize n = detail::hash_cstr_len(s);
            h.add_int(n);
            h.add_chars(s, n);
        } else if constexpr (IsPointer<T>) {
            h.add_int(reinterpret_cast<usize>(val));
        } else if constexpr (detail::HasAdlKeelHash<T, H>) {
            keel_hash(h, val);
        } else if constexpr (detail::HasMemberKeelHash<T, H>) {
            val.keel_hash(h);
        } else {
            const usize n = as<usize>(val.size());
            h.add_int(n);
            h.add_chars(val.data(), n);
        }
    }
};

template <> struct HashAppend<TypeId> {
    template <typename H>
    static void append(H& h, TypeId id) noexcept {
        h.add_int(id.hash_code());
    }
};

template <typename T, usize N>
    requires(!IsSame<RemoveCv<T>, char>)
struct HashAppend<T[N]> {
    template <typename H>
        requires Hashable<T, H>
    static constexpr void append(H& h, const T (&arr)[N]) noexcept {
        h.add_int(N);
        for (usize i = 0; i < N; ++i) {
            h.add(arr[i]);
        }
    }
};

template <typename... Args>
    requires(Hashable<Args> && ...)
[[nodiscard]] constexpr u64 hash_args(const Args&... args) noexcept {
    Hasher h;
    h.add(args...);
    return h.finish();
}

template <typename... Args>
    requires(Hashable<Args> && ...)
constexpr u64 hash_append(u64& state, const Args&... args) noexcept {
    Hasher h(state);
    h.add(args...);
    state = h.finish();
    return state;
}

template <typename T> struct Hash {
    [[nodiscard]] constexpr u64 operator()(const T& val) const noexcept {
        using CleanT = RemoveCv<T>;
        if constexpr (IsIntegral<CleanT> || IsEnum<CleanT>) {
            return hash_u64(as<u64>(val));
        } else if constexpr (IsSame<CleanT, f32>) {
            return hash_u64(fnv1a64_f32(val));
        } else if constexpr (IsSame<CleanT, f64>) {
            return hash_u64(fnv1a64_f64(val));
        } else if constexpr (Hashable<CleanT>) {
            Hasher h;
            h.add(val);
            return hash_u64(h.finish());
        } else {
            static_assert(sizeof(T) == 0, "No keel::Hash or keel_hash defined for this type");
            return 0;
        }
    }
};

template <typename T> struct Hash<T*> {
    [[nodiscard]] u64 operator()(T* ptr) const noexcept {
        return hash_u64(as<u64>(reinterpret_cast<usize>(ptr)));
    }
};

template <> struct Hash<TypeId> {
    [[nodiscard]] u64 operator()(TypeId id) const noexcept {
        return hash_u64(as<u64>(id.hash_code()));
    }
};

template <typename T> struct Equal {
    [[nodiscard]] constexpr bool operator()(const T& a, const T& b) const noexcept { return a == b; }
};

} // namespace keel
