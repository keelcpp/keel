#pragma once

#include "keel/algo.h"
#include "keel/arena.h"
#include "keel/atomic.h"
#include "keel/core.h"
#include "keel/math.h"
#include "keel/memory.h"
#include "keel/ref.h"
#include "keel/thread_pool.h"

namespace keel {

enum class RadixNanOrder : u8 {
    Auto = 0,  // Last for ascending, First for descending
    First = 1, // NaNs placed at the beginning regardless of direction
    Last = 2,  // NaNs placed at the end regardless of direction
};

template <typename T>
concept RadixSortable =
    (IsIntegral<RemoveCv<T>> || IsFloatingPoint<RemoveCv<T>>) &&
    !IsSame<RemoveCv<T>, bool> &&
    (sizeof(T) == 1u || sizeof(T) == 2u || sizeof(T) == 4u || sizeof(T) == 8u);

namespace detail {

template <usize Bytes> struct RadixUintBySize;
template <> struct RadixUintBySize<1> { using Type = u8; };
template <> struct RadixUintBySize<2> { using Type = u16; };
template <> struct RadixUintBySize<4> { using Type = u32; };
template <> struct RadixUintBySize<8> { using Type = u64; };

template <typename T> struct RadixKeyTraits {
    using CleanT = keel::RemoveCv<T>;
    using Key = typename RadixUintBySize<sizeof(CleanT)>::Type;
    static constexpr usize kPasses = sizeof(Key);
    static constexpr bool kIsFloat = IsFloatingPoint<CleanT>;
    static constexpr bool kIsSignedInt = IsIntegral<CleanT> && IsSigned<CleanT>;

    [[nodiscard]] static constexpr bool resolve_nan_first(bool descend, RadixNanOrder order) noexcept {
        if (order == RadixNanOrder::First) return true;
        if (order == RadixNanOrder::Last) return false;
        return descend;
    }

    [[nodiscard]] static constexpr bool is_special_float(CleanT v) noexcept {
        if constexpr (IsSame<CleanT, f32>) {
            const u32 u = bit_cast<u32>(v);
            return u == 0x80000000u || (u << 1u) > 0xFF000000u;
        } else if constexpr (IsSame<CleanT, f64>) {
            const u64 u = bit_cast<u64>(v);
            return u == 0x8000000000000000ULL || (u << 1u) > 0xFFE0000000000000ULL;
        } else {
            keel::unused(v);
            return false;
        }
    }

    [[nodiscard]] static constexpr Key encode_fast(CleanT v, bool descend) noexcept {
        if constexpr (IsSame<CleanT, f32>) {
            const u32 u = bit_cast<u32>(v);
            const u32 mask = ((u >> 31u) != 0u) ? 0xFFFFFFFFu : 0x80000000u;
            const u32 k = u ^ mask;
            return descend ? ~k : k;
        } else if constexpr (IsSame<CleanT, f64>) {
            const u64 u = bit_cast<u64>(v);
            const u64 mask = ((u >> 63u) != 0ULL) ? 0xFFFFFFFFFFFFFFFFULL : 0x8000000000000000ULL;
            const u64 k = u ^ mask;
            return descend ? ~k : k;
        } else if constexpr (kIsSignedInt) {
            constexpr Key kSignBit = as<Key>(Key{1u} << (sizeof(Key) * 8u - 1u));
            const Key k = as<Key>(bit_cast<Key>(v) ^ kSignBit);
            return descend ? as<Key>(~k) : k;
        } else {
            const Key k = bit_cast<Key>(v);
            return descend ? as<Key>(~k) : k;
        }
    }

    [[nodiscard]] static constexpr CleanT decode_fast(Key k, bool descend) noexcept {
        if constexpr (IsSame<CleanT, f32>) {
            const u32 c = descend ? ~k : k;
            const u32 mask = ((c >> 31u) != 0u) ? 0x80000000u : 0xFFFFFFFFu;
            return bit_cast<f32>(c ^ mask);
        } else if constexpr (IsSame<CleanT, f64>) {
            const u64 c = descend ? ~k : k;
            const u64 mask = ((c >> 63u) != 0ULL) ? 0x8000000000000000ULL : 0xFFFFFFFFFFFFFFFFULL;
            return bit_cast<f64>(c ^ mask);
        } else if constexpr (kIsSignedInt) {
            constexpr Key kSignBit = as<Key>(Key{1u} << (sizeof(Key) * 8u - 1u));
            const Key u = as<Key>((descend ? as<Key>(~k) : k) ^ kSignBit);
            return bit_cast<CleanT>(u);
        } else {
            const Key u = descend ? as<Key>(~k) : k;
            return bit_cast<CleanT>(u);
        }
    }

    // Order key that treats -0.0 and +0.0 as equal and groups all NaNs at the requested end.
    // Finite and +-Inf keys lie strictly within [0x007FFFFF..0xFF800000] (f32) or
    // [0x000FFFFFFFFFFFFF..0xFFF0000000000000] (f64), which is closed under bitwise NOT,
    // so 0 and Limits<Key>::kMax are disjoint from every non-NaN value in both directions.
    [[nodiscard]] static constexpr Key encode_special_order(CleanT v, bool descend, bool nan_first) noexcept {
        if constexpr (IsSame<CleanT, f32>) {
            const u32 u = bit_cast<u32>(v);
            if ((u << 1u) > 0xFF000000u) return nan_first ? 0u : 0xFFFFFFFFu;
            if ((u << 1u) == 0u) return descend ? ~0x80000000u : 0x80000000u;
            const u32 mask = ((u >> 31u) != 0u) ? 0xFFFFFFFFu : 0x80000000u;
            const u32 k = u ^ mask;
            return descend ? ~k : k;
        } else if constexpr (IsSame<CleanT, f64>) {
            const u64 u = bit_cast<u64>(v);
            if ((u << 1u) > 0xFFE0000000000000ULL) return nan_first ? 0ULL : 0xFFFFFFFFFFFFFFFFULL;
            if ((u << 1u) == 0ULL) return descend ? ~0x8000000000000000ULL : 0x8000000000000000ULL;
            const u64 mask = ((u >> 63u) != 0ULL) ? 0xFFFFFFFFFFFFFFFFULL : 0x8000000000000000ULL;
            const u64 k = u ^ mask;
            return descend ? ~k : k;
        } else {
            keel::unused(nan_first);
            return encode_fast(v, descend);
        }
    }
};

inline constexpr usize kRadixSmallCutoff = 96u;
inline constexpr usize kRadixParallelThreshold = 65536u;
inline constexpr u32 kRadixMaxWorkers = 12u;
inline constexpr usize kRadixWcCap = 16u;

template <typename Key>
struct alignas(kCacheLineSize) RadixThreadWork {
    usize all_hist[sizeof(Key)][256];
    usize pass_hist[256];
    usize pass_off[256];
    Key wc_keys[256][kRadixWcCap];
    u8 wc_cnt[256];
};

template <typename Key, typename Val>
struct alignas(kCacheLineSize) RadixKvThreadWork {
    usize all_hist[sizeof(Key)][256];
    usize pass_hist[256];
    usize pass_off[256];
    Key wc_keys[256][kRadixWcCap];
    Val wc_vals[256][kRadixWcCap];
    u8 wc_cnt[256];
};

template <typename Key>
constexpr void radix_accum_passes(Key k, usize (&hist)[sizeof(Key)][256]) noexcept {
    hist[0][as<usize>(k & Key{0xFFu})] += 1u;
    if constexpr (sizeof(Key) >= 2u) {
        hist[1][as<usize>((k >> 8u) & Key{0xFFu})] += 1u;
    }
    if constexpr (sizeof(Key) >= 4u) {
        hist[2][as<usize>((k >> 16u) & Key{0xFFu})] += 1u;
        hist[3][as<usize>((k >> 24u) & Key{0xFFu})] += 1u;
    }
    if constexpr (sizeof(Key) >= 8u) {
        hist[4][as<usize>((k >> 32u) & Key{0xFFu})] += 1u;
        hist[5][as<usize>((k >> 40u) & Key{0xFFu})] += 1u;
        hist[6][as<usize>((k >> 48u) & Key{0xFFu})] += 1u;
        hist[7][as<usize>((k >> 56u) & Key{0xFFu})] += 1u;
    }
}

// Core unsigned-key + value radix engine (both single-threaded and parallel_team).
template <typename Key, typename Val>
void radix_sort_unsigned_kv_core(Key* keys, Val* vals, usize count, Allocator* scratch_hint) noexcept {
    constexpr usize kPasses = sizeof(Key);
    if (count <= 1u) return;

    ArenaTemp scratch = get_scratch(scratch_hint);
    MutArrayRef<Key> tmp_keys_ref = scratch.alloc_slice<Key>(count, kCacheLineSize);
    MutArrayRef<Val> tmp_vals_ref = scratch.alloc_slice<Val>(count, kCacheLineSize);
    Key* tmp_keys = tmp_keys_ref.data();
    Val* tmp_vals = tmp_vals_ref.data();

    const u32 hw = hardware_concurrency();
    const u32 req_threads = (count >= kRadixParallelThreshold && hw > 1u && !in_parallel_region())
                                ? min(hw, kRadixMaxWorkers)
                                : 1u;

    if (req_threads <= 1u) {
        usize hist[kPasses][256]{};
        for (usize i = 0; i < count; ++i) {
            radix_accum_passes<Key>(keys[i], hist);
        }

        u8 active[kPasses]{};
        usize num_active = 0u;
        for (usize p = 0; p < kPasses; ++p) {
            bool trivial = false;
            for (usize b = 0; b < 256u; ++b) {
                if (hist[p][b] == count) {
                    trivial = true;
                    break;
                }
            }
            if (!trivial) {
                active[num_active++] = as<u8>(p);
            }
        }

        Key* cur_k = keys;
        Val* cur_v = vals;
        Key* nxt_k = tmp_keys;
        Val* nxt_v = tmp_vals;

        for (usize ap = 0; ap < num_active; ++ap) {
            const usize p = as<usize>(active[ap]);
            const u32 shift = as<u32>(p * 8u);
            usize off[256];
            usize sum = 0u;
            for (usize b = 0; b < 256u; ++b) {
                off[b] = sum;
                sum += hist[p][b];
            }
            for (usize i = 0; i < count; ++i) {
                const Key k = cur_k[i];
                const usize b = as<usize>((k >> shift) & Key{0xFFu});
                const usize pos = off[b]++;
                nxt_k[pos] = k;
                nxt_v[pos] = cur_v[i];
            }
            keel::swap(cur_k, nxt_k);
            keel::swap(cur_v, nxt_v);
        }

        if (cur_k != keys) {
            mem_copy(keys, cur_k, count * sizeof(Key));
            mem_copy(vals, cur_v, count * sizeof(Val));
        }
        return;
    }

    using Work = RadixKvThreadWork<Key, Val>;
    MutArrayRef<Work> work_slice = scratch.alloc_slice<Work>(as<usize>(req_threads), kCacheLineSize);
    Work* work = work_slice.data();

    u8 active_passes[kPasses]{};
    usize num_active = 0u;

    parallel_team(req_threads, [&](u32 tid, u32 nt, TeamBarrier& barrier) noexcept {
        u32 sense = 0u;
        const usize chunk = (count + as<usize>(nt) - 1u) / as<usize>(nt);
        const usize c0 = min(count, as<usize>(tid) * chunk);
        const usize c1 = min(count, c0 + chunk);

        Work& my = work[tid];
        mem_zero(my.all_hist, sizeof(my.all_hist));
        for (usize i = c0; i < c1; ++i) {
            radix_accum_passes<Key>(keys[i], my.all_hist);
        }

        barrier.wait(sense);

        if (tid == 0u) {
            num_active = 0u;
            for (usize p = 0; p < kPasses; ++p) {
                bool trivial = false;
                for (usize b = 0; b < 256u; ++b) {
                    usize tot = 0u;
                    for (u32 t = 0; t < nt; ++t) {
                        tot += work[t].all_hist[p][b];
                    }
                    if (tot == count) {
                        trivial = true;
                        break;
                    }
                }
                if (!trivial) {
                    active_passes[num_active++] = as<u8>(p);
                }
            }
            if (num_active > 0u) {
                const usize p0 = as<usize>(active_passes[0]);
                usize running = 0u;
                for (usize b = 0; b < 256u; ++b) {
                    for (u32 t = 0; t < nt; ++t) {
                        work[t].pass_off[b] = running;
                        running += work[t].all_hist[p0][b];
                    }
                }
            }
        }

        barrier.wait(sense);

        Key* cur_k = keys;
        Val* cur_v = vals;
        Key* nxt_k = tmp_keys;
        Val* nxt_v = tmp_vals;

        for (usize ap = 0; ap < num_active; ++ap) {
            const usize p = as<usize>(active_passes[ap]);
            const u32 shift = as<u32>(p * 8u);

            if (ap > 0u) {
                mem_zero(my.pass_hist, sizeof(my.pass_hist));
                for (usize i = c0; i < c1; ++i) {
                    my.pass_hist[as<usize>((cur_k[i] >> shift) & Key{0xFFu})] += 1u;
                }
                barrier.wait(sense);
                if (tid == 0u) {
                    usize running = 0u;
                    for (usize b = 0; b < 256u; ++b) {
                        for (u32 t = 0; t < nt; ++t) {
                            work[t].pass_off[b] = running;
                            running += work[t].pass_hist[b];
                        }
                    }
                }
                barrier.wait(sense);
            }

            mem_zero(my.wc_cnt, sizeof(my.wc_cnt));
            for (usize i = c0; i < c1; ++i) {
                const Key k = cur_k[i];
                const Val v = cur_v[i];
                const usize b = as<usize>((k >> shift) & Key{0xFFu});
                const usize c = as<usize>(my.wc_cnt[b]);
                my.wc_keys[b][c] = k;
                my.wc_vals[b][c] = v;
                if (c + 1u == kRadixWcCap) {
                    const usize dst_pos = my.pass_off[b];
                    mem_copy(nxt_k + dst_pos, my.wc_keys[b], kRadixWcCap * sizeof(Key));
                    mem_copy(nxt_v + dst_pos, my.wc_vals[b], kRadixWcCap * sizeof(Val));
                    my.pass_off[b] = dst_pos + kRadixWcCap;
                    my.wc_cnt[b] = 0u;
                } else {
                    my.wc_cnt[b] = as<u8>(c + 1u);
                }
            }
            for (usize b = 0; b < 256u; ++b) {
                const usize rem = as<usize>(my.wc_cnt[b]);
                if (rem > 0u) {
                    const usize dst_pos = my.pass_off[b];
                    mem_copy(nxt_k + dst_pos, my.wc_keys[b], rem * sizeof(Key));
                    mem_copy(nxt_v + dst_pos, my.wc_vals[b], rem * sizeof(Val));
                }
            }

            barrier.wait(sense);
            keel::swap(cur_k, nxt_k);
            keel::swap(cur_v, nxt_v);
        }

        if (cur_k != keys && c1 > c0) {
            mem_copy(keys + c0, cur_k + c0, (c1 - c0) * sizeof(Key));
            mem_copy(vals + c0, cur_v + c0, (c1 - c0) * sizeof(Val));
        }
    });
}

// Special-float fallback when input contains -0.0 or NaN: preserves exact bit patterns
// (sign of -0.0 and NaN payloads) and stable relative order of all equal elements.
template <typename CleanT>
void radix_sort_special_float_values(CleanT* data, usize count, bool descend, bool nan_first,
                                     Allocator* scratch_hint) noexcept {
    using Traits = RadixKeyTraits<CleanT>;
    using Key = typename Traits::Key;

    ArenaTemp scratch = get_scratch(scratch_hint);
    MutArrayRef<CleanT> orig = scratch.copy_slice(ArrayRef<CleanT>(data, count), kCacheLineSize);

    if (count <= 0xFFFFFFFFULL) {
        MutArrayRef<Key> keys = scratch.alloc_slice<Key>(count, kCacheLineSize);
        MutArrayRef<u32> perm = scratch.alloc_slice<u32>(count, kCacheLineSize);
        parallel_for(count, kRadixParallelThreshold, [&](usize s, usize e) {
            for (usize i = s; i < e; ++i) {
                keys[i] = Traits::encode_special_order(orig[i], descend, nan_first);
                perm[i] = as<u32>(i);
            }
        }, kRadixMaxWorkers);
        radix_sort_unsigned_kv_core<Key, u32>(keys.data(), perm.data(), count, scratch_hint);
        parallel_for(count, kRadixParallelThreshold, [&](usize s, usize e) {
            for (usize i = s; i < e; ++i) {
                data[i] = orig[as<usize>(perm[i])];
            }
        }, kRadixMaxWorkers);
    } else {
        MutArrayRef<Key> keys = scratch.alloc_slice<Key>(count, kCacheLineSize);
        MutArrayRef<usize> perm = scratch.alloc_slice<usize>(count, kCacheLineSize);
        parallel_for(count, kRadixParallelThreshold, [&](usize s, usize e) {
            for (usize i = s; i < e; ++i) {
                keys[i] = Traits::encode_special_order(orig[i], descend, nan_first);
                perm[i] = i;
            }
        }, kRadixMaxWorkers);
        radix_sort_unsigned_kv_core<Key, usize>(keys.data(), perm.data(), count, scratch_hint);
        parallel_for(count, kRadixParallelThreshold, [&](usize s, usize e) {
            for (usize i = s; i < e; ++i) {
                data[i] = orig[perm[i]];
            }
        }, kRadixMaxWorkers);
    }
}

} // namespace detail

template <RadixSortable T>
void radix_sort(T* data, usize count, bool descend = false,
                RadixNanOrder nan_order = RadixNanOrder::Auto,
                Allocator* scratch_hint = nullptr) noexcept {
    using CleanT = keel::RemoveCv<T>;
    using Traits = detail::RadixKeyTraits<CleanT>;
    using Key = typename Traits::Key;
    constexpr usize kPasses = Traits::kPasses;

    if (count <= 1u) return;
    const bool nan_first = Traits::resolve_nan_first(descend, nan_order);

    // Tiny slices: avoid histogram/scratch setup overhead completely.
    if (count < detail::kRadixSmallCutoff) {
        if constexpr (Traits::kIsFloat) {
            for (usize i = 1u; i < count; ++i) {
                const CleanT cur = data[i];
                const Key cur_k = Traits::encode_special_order(cur, descend, nan_first);
                usize j = i;
                while (j > 0u && cur_k < Traits::encode_special_order(data[j - 1u], descend, nan_first)) {
                    data[j] = data[j - 1u];
                    --j;
                }
                data[j] = cur;
            }
        } else {
            if (descend) {
                keel::sort(data, count, [](CleanT a, CleanT b) noexcept { return b < a; });
            } else {
                keel::sort(data, count);
            }
        }
        return;
    }

    // 1-byte integer fast path: zero-scratch parallel counting sort!
    if constexpr (kPasses == 1u) {
        const u32 hw = hardware_concurrency();
        const u32 req_threads = (count >= detail::kRadixParallelThreshold && hw > 1u && !in_parallel_region())
                                    ? min(hw, detail::kRadixMaxWorkers)
                                    : 1u;
        if (req_threads <= 1u) {
            usize hist[256]{};
            for (usize i = 0; i < count; ++i) {
                hist[as<usize>(Traits::encode_fast(data[i], descend))] += 1u;
            }
            usize pos = 0u;
            for (usize b = 0; b < 256u; ++b) {
                const usize cnt = hist[b];
                if (cnt > 0u) {
                    const CleanT val = Traits::decode_fast(as<Key>(b), descend);
                    mem_set(data + pos, bit_cast<u8>(val), cnt);
                    pos += cnt;
                }
            }
            return;
        }

        struct alignas(kCacheLineSize) ByteHist {
            usize h[256];
        };
        ByteHist local[detail::kRadixMaxWorkers]{};
        usize global_hist[256]{};
        usize bucket_off[256]{};

        parallel_team(req_threads, [&](u32 tid, u32 nt, TeamBarrier& barrier) noexcept {
            u32 sense = 0u;
            const usize chunk = (count + as<usize>(nt) - 1u) / as<usize>(nt);
            const usize c0 = min(count, as<usize>(tid) * chunk);
            const usize c1 = min(count, c0 + chunk);
            mem_zero(local[tid].h, sizeof(local[tid].h));
            for (usize i = c0; i < c1; ++i) {
                local[tid].h[as<usize>(Traits::encode_fast(data[i], descend))] += 1u;
            }
            barrier.wait(sense);
            if (tid == 0u) {
                usize sum = 0u;
                for (usize b = 0; b < 256u; ++b) {
                    usize tot = 0u;
                    for (u32 t = 0; t < nt; ++t) tot += local[t].h[b];
                    bucket_off[b] = sum;
                    global_hist[b] = tot;
                    sum += tot;
                }
            }
            barrier.wait(sense);
            // Each thread fills its slice [c0, c1) of the final sorted output!
            usize b = 0u;
            while (b < 256u && bucket_off[b] + global_hist[b] <= c0) ++b;
            usize pos = c0;
            while (pos < c1 && b < 256u) {
                const usize b_end = min(c1, bucket_off[b] + global_hist[b]);
                if (b_end > pos) {
                    const CleanT val = Traits::decode_fast(as<Key>(b), descend);
                    mem_set(data + pos, bit_cast<u8>(val), b_end - pos);
                    pos = b_end;
                }
                ++b;
            }
        });
    } else {

        const u32 hw = hardware_concurrency();
        const u32 req_threads = (count >= detail::kRadixParallelThreshold && hw > 1u && !in_parallel_region())
                                    ? min(hw, detail::kRadixMaxWorkers)
                                    : 1u;

        // Single-threaded radix sort for medium arrays (128 .. 65535) or nested parallel calls.
        if (req_threads <= 1u) {
            if constexpr (Traits::kIsFloat) {
                bool special = false;
                for (usize i = 0; i < count; ++i) {
                    if (Traits::is_special_float(data[i])) {
                        special = true;
                        break;
                    }
                }
                if (special) {
                    detail::radix_sort_special_float_values<CleanT>(data, count, descend, nan_first, scratch_hint);
                    return;
                }
            }

            ArenaTemp scratch = get_scratch(scratch_hint);
            MutArrayRef<Key> buf_b_ref = scratch.alloc_slice<Key>(count, kCacheLineSize);
            Key* buf_a = reinterpret_cast<Key*>(data);
            Key* buf_b = buf_b_ref.data();

            usize hist[kPasses][256]{};
            for (usize i = 0; i < count; ++i) {
                const Key k = Traits::encode_fast(data[i], descend);
                buf_a[i] = k;
                detail::radix_accum_passes<Key>(k, hist);
            }

            u8 active[kPasses]{};
            usize num_active = 0u;
            for (usize p = 0; p < kPasses; ++p) {
                bool trivial = false;
                for (usize b = 0; b < 256u; ++b) {
                    if (hist[p][b] == count) {
                        trivial = true;
                        break;
                    }
                }
                if (!trivial) {
                    active[num_active++] = as<u8>(p);
                }
            }

            Key* cur_src = buf_a;
            Key* cur_dst = buf_b;
            for (usize ap = 0; ap < num_active; ++ap) {
                const usize p = as<usize>(active[ap]);
                const u32 shift = as<u32>(p * 8u);
                usize off[256];
                usize sum = 0u;
                for (usize b = 0; b < 256u; ++b) {
                    off[b] = sum;
                    sum += hist[p][b];
                }
                const bool final_into_data = (ap + 1u == num_active) && (cur_dst == buf_a);
                if (final_into_data) {
                    for (usize i = 0; i < count; ++i) {
                        const Key k = cur_src[i];
                        const usize b = as<usize>((k >> shift) & Key{0xFFu});
                        data[off[b]++] = Traits::decode_fast(k, descend);
                    }
                    return;
                }
                for (usize i = 0; i < count; ++i) {
                    const Key k = cur_src[i];
                    const usize b = as<usize>((k >> shift) & Key{0xFFu});
                    cur_dst[off[b]++] = k;
                }
                keel::swap(cur_src, cur_dst);
            }

            for (usize i = 0; i < count; ++i) {
                data[i] = Traits::decode_fast(cur_src[i], descend);
            }
            return;
        }

        // Parallel SPMD team radix sort for large arrays (count >= 65536).
        ArenaTemp scratch = get_scratch(scratch_hint);
        MutArrayRef<Key> buf_b_ref = scratch.alloc_slice<Key>(count, kCacheLineSize);
        using Work = detail::RadixThreadWork<Key>;
        MutArrayRef<Work> work_slice = scratch.alloc_slice<Work>(as<usize>(req_threads), kCacheLineSize);

        Key* buf_a = reinterpret_cast<Key*>(data);
        Key* buf_b = buf_b_ref.data();
        Work* work = work_slice.data();

        Atomic<u32> any_special{0u};
        u8 active_passes[kPasses]{};
        usize num_active = 0u;

        parallel_team(req_threads, [&](u32 tid, u32 nt, TeamBarrier& barrier) noexcept {
            u32 sense = 0u;
            const usize chunk = (count + as<usize>(nt) - 1u) / as<usize>(nt);
            const usize c0 = min(count, as<usize>(tid) * chunk);
            const usize c1 = min(count, c0 + chunk);

            Work& my = work[tid];
            mem_zero(my.all_hist, sizeof(my.all_hist));

            if constexpr (Traits::kIsFloat) {
                bool local_special = false;
                for (usize i = c0; i < c1; ++i) {
                    if (Traits::is_special_float(data[i])) {
                        local_special = true;
                        break;
                    }
                }
                if (local_special) {
                    any_special.store(1u, MemoryOrder::Relaxed);
                }
                barrier.wait(sense);
                if (any_special.load(MemoryOrder::Relaxed) != 0u) {
                    return;
                }
            }

            for (usize i = c0; i < c1; ++i) {
                const Key k = Traits::encode_fast(data[i], descend);
                buf_a[i] = k;
                detail::radix_accum_passes<Key>(k, my.all_hist);
            }

            barrier.wait(sense);

            if (tid == 0u) {
                num_active = 0u;
                for (usize p = 0; p < kPasses; ++p) {
                    bool trivial = false;
                    for (usize b = 0; b < 256u; ++b) {
                        usize tot = 0u;
                        for (u32 t = 0; t < nt; ++t) {
                            tot += work[t].all_hist[p][b];
                        }
                        if (tot == count) {
                            trivial = true;
                            break;
                        }
                    }
                    if (!trivial) {
                        active_passes[num_active++] = as<u8>(p);
                    }
                }
                if (num_active > 0u) {
                    const usize p0 = as<usize>(active_passes[0]);
                    usize running = 0u;
                    for (usize b = 0; b < 256u; ++b) {
                        for (u32 t = 0; t < nt; ++t) {
                            work[t].pass_off[b] = running;
                            running += work[t].all_hist[p0][b];
                        }
                    }
                }
            }

            barrier.wait(sense);

            Key* cur_src = buf_a;
            Key* cur_dst = buf_b;
            bool decoded_in_final_pass = false;

            for (usize ap = 0; ap < num_active; ++ap) {
                const usize p = as<usize>(active_passes[ap]);
                const u32 shift = as<u32>(p * 8u);

                if (ap > 0u) {
                    mem_zero(my.pass_hist, sizeof(my.pass_hist));
                    for (usize i = c0; i < c1; ++i) {
                        my.pass_hist[as<usize>((cur_src[i] >> shift) & Key{0xFFu})] += 1u;
                    }
                    barrier.wait(sense);
                    if (tid == 0u) {
                        usize running = 0u;
                        for (usize b = 0; b < 256u; ++b) {
                            for (u32 t = 0; t < nt; ++t) {
                                work[t].pass_off[b] = running;
                                running += work[t].pass_hist[b];
                            }
                        }
                    }
                    barrier.wait(sense);
                }

                const bool final_into_data = (ap + 1u == num_active) && (cur_dst == buf_a);
                mem_zero(my.wc_cnt, sizeof(my.wc_cnt));

                if (final_into_data) {
                    for (usize i = c0; i < c1; ++i) {
                        const Key k = cur_src[i];
                        const usize b = as<usize>((k >> shift) & Key{0xFFu});
                        const usize c = as<usize>(my.wc_cnt[b]);
                        my.wc_keys[b][c] = k;
                        if (c + 1u == detail::kRadixWcCap) {
                            const usize dst_pos = my.pass_off[b];
                            for (usize j = 0; j < detail::kRadixWcCap; ++j) {
                                data[dst_pos + j] = Traits::decode_fast(my.wc_keys[b][j], descend);
                            }
                            my.pass_off[b] = dst_pos + detail::kRadixWcCap;
                            my.wc_cnt[b] = 0u;
                        } else {
                            my.wc_cnt[b] = as<u8>(c + 1u);
                        }
                    }
                    for (usize b = 0; b < 256u; ++b) {
                        const usize rem = as<usize>(my.wc_cnt[b]);
                        if (rem > 0u) {
                            const usize dst_pos = my.pass_off[b];
                            for (usize j = 0; j < rem; ++j) {
                                data[dst_pos + j] = Traits::decode_fast(my.wc_keys[b][j], descend);
                            }
                        }
                    }
                    decoded_in_final_pass = true;
                } else {
                    for (usize i = c0; i < c1; ++i) {
                        const Key k = cur_src[i];
                        const usize b = as<usize>((k >> shift) & Key{0xFFu});
                        const usize c = as<usize>(my.wc_cnt[b]);
                        my.wc_keys[b][c] = k;
                        if (c + 1u == detail::kRadixWcCap) {
                            const usize dst_pos = my.pass_off[b];
                            mem_copy(cur_dst + dst_pos, my.wc_keys[b], detail::kRadixWcCap * sizeof(Key));
                            my.pass_off[b] = dst_pos + detail::kRadixWcCap;
                            my.wc_cnt[b] = 0u;
                        } else {
                            my.wc_cnt[b] = as<u8>(c + 1u);
                        }
                    }
                    for (usize b = 0; b < 256u; ++b) {
                        const usize rem = as<usize>(my.wc_cnt[b]);
                        if (rem > 0u) {
                            const usize dst_pos = my.pass_off[b];
                            mem_copy(cur_dst + dst_pos, my.wc_keys[b], rem * sizeof(Key));
                        }
                    }
                }

                barrier.wait(sense);
                keel::swap(cur_src, cur_dst);
            }

            if (!decoded_in_final_pass) {
                for (usize i = c0; i < c1; ++i) {
                    data[i] = Traits::decode_fast(cur_src[i], descend);
                }
            }
        });

        if constexpr (Traits::kIsFloat) {
            if (any_special.load(MemoryOrder::Relaxed) != 0u) {
                scratch.release();
                detail::radix_sort_special_float_values<CleanT>(data, count, descend, nan_first, scratch_hint);
            }
        }
    } // kPasses > 1u
}

template <RadixSortable T>
void radix_sort(MutArrayRef<T> slice, bool descend = false,
                RadixNanOrder nan_order = RadixNanOrder::Auto,
                Allocator* scratch_hint = nullptr) noexcept {
    keel::radix_sort(slice.data(), slice.size(), descend, nan_order, scratch_hint);
}

template <detail::NonSliceMutContiguousRange R>
    requires RadixSortable<RemoveCv<RemovePointer<decltype(detail::declval<R&>().data())>>>
void radix_sort(R& range, bool descend = false,
                RadixNanOrder nan_order = RadixNanOrder::Auto,
                Allocator* scratch_hint = nullptr) noexcept {
    keel::radix_sort(range.data(), as<usize>(range.size()), descend, nan_order, scratch_hint);
}

template <RadixSortable K, typename V>
    requires IsTriviallyCopyable<V>
void radix_sort_by_key(K* keys, V* vals, usize count, bool descend = false,
                       RadixNanOrder nan_order = RadixNanOrder::Auto,
                       Allocator* scratch_hint = nullptr) noexcept {
    using CleanK = RemoveCv<K>;
    using Traits = detail::RadixKeyTraits<CleanK>;
    using Key = typename Traits::Key;

    if (count <= 1u) return;
    const bool nan_first = Traits::resolve_nan_first(descend, nan_order);

    if (count < detail::kRadixSmallCutoff) {
        for (usize i = 1u; i < count; ++i) {
            const CleanK ck = keys[i];
            const V cv = vals[i];
            const Key ok = Traits::encode_special_order(ck, descend, nan_first);
            usize j = i;
            while (j > 0u && ok < Traits::encode_special_order(keys[j - 1u], descend, nan_first)) {
                keys[j] = keys[j - 1u];
                vals[j] = vals[j - 1u];
                --j;
            }
            keys[j] = ck;
            vals[j] = cv;
        }
        return;
    }

    if constexpr (Traits::kIsFloat) {
        Atomic<u32> any_special{0u};
        parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
            for (usize i = s; i < e; ++i) {
                if (Traits::is_special_float(keys[i])) {
                    any_special.store(1u, MemoryOrder::Relaxed);
                    break;
                }
            }
        }, detail::kRadixMaxWorkers);

        if (any_special.load(MemoryOrder::Relaxed) != 0u) {
            ArenaTemp scratch = get_scratch(scratch_hint);
            MutArrayRef<CleanK> orig_k = scratch.copy_slice(ArrayRef<CleanK>(keys, count), kCacheLineSize);
            MutArrayRef<V> orig_v = scratch.copy_slice(ArrayRef<V>(vals, count), kCacheLineSize);
            MutArrayRef<Key> ukeys = scratch.alloc_slice<Key>(count, kCacheLineSize);
            if (count <= 0xFFFFFFFFULL) {
                MutArrayRef<u32> perm = scratch.alloc_slice<u32>(count, kCacheLineSize);
                parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
                    for (usize i = s; i < e; ++i) {
                        ukeys[i] = Traits::encode_special_order(orig_k[i], descend, nan_first);
                        perm[i] = as<u32>(i);
                    }
                }, detail::kRadixMaxWorkers);
                detail::radix_sort_unsigned_kv_core<Key, u32>(ukeys.data(), perm.data(), count, scratch_hint);
                parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
                    for (usize i = s; i < e; ++i) {
                        const usize src_i = as<usize>(perm[i]);
                        keys[i] = orig_k[src_i];
                        vals[i] = orig_v[src_i];
                    }
                }, detail::kRadixMaxWorkers);
            } else {
                MutArrayRef<usize> perm = scratch.alloc_slice<usize>(count, kCacheLineSize);
                parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
                    for (usize i = s; i < e; ++i) {
                        ukeys[i] = Traits::encode_special_order(orig_k[i], descend, nan_first);
                        perm[i] = i;
                    }
                }, detail::kRadixMaxWorkers);
                detail::radix_sort_unsigned_kv_core<Key, usize>(ukeys.data(), perm.data(), count, scratch_hint);
                parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
                    for (usize i = s; i < e; ++i) {
                        const usize src_i = perm[i];
                        keys[i] = orig_k[src_i];
                        vals[i] = orig_v[src_i];
                    }
                }, detail::kRadixMaxWorkers);
            }
            return;
        }
    }

    Key* ukeys = reinterpret_cast<Key*>(keys);
    parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
        for (usize i = s; i < e; ++i) {
            ukeys[i] = Traits::encode_fast(keys[i], descend);
        }
    }, detail::kRadixMaxWorkers);

    detail::radix_sort_unsigned_kv_core<Key, V>(ukeys, vals, count, scratch_hint);

    parallel_for(count, detail::kRadixParallelThreshold, [&](usize s, usize e) {
        for (usize i = s; i < e; ++i) {
            keys[i] = Traits::decode_fast(ukeys[i], descend);
        }
    }, detail::kRadixMaxWorkers);
}

template <RadixSortable K, typename V>
    requires IsTriviallyCopyable<V>
void radix_sort_by_key(MutArrayRef<K> keys, MutArrayRef<V> vals, bool descend = false,
                       RadixNanOrder nan_order = RadixNanOrder::Auto,
                       Allocator* scratch_hint = nullptr) noexcept {
    KEEL_ASSERT(keys.size() == vals.size());
    keel::radix_sort_by_key(keys.data(), vals.data(), keys.size(), descend, nan_order, scratch_hint);
}

} // namespace keel
