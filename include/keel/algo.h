#pragma once

#include "keel/arena.h"
#include "keel/core.h"
#include "keel/iter.h"
#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

struct DefaultLess {
    template <typename A, typename B>
    [[nodiscard]] constexpr bool operator()(const A& a, const B& b) const noexcept {
        return a < b;
    }
};

struct DefaultEqual {
    template <typename A, typename B>
    [[nodiscard]] constexpr bool operator()(const A& a, const B& b) const noexcept {
        return a == b;
    }
};

struct IndexRange {
    usize first = 0;
    usize second = 0;

    [[nodiscard]] constexpr usize size() const noexcept { return second - first; }
    [[nodiscard]] constexpr bool empty() const noexcept { return first == second; }
    [[nodiscard]] constexpr bool operator==(const IndexRange&) const noexcept = default;
};

template <typename Ptr> struct PtrRange {
    Ptr first = nullptr;
    Ptr second = nullptr;

    [[nodiscard]] constexpr usize size() const noexcept { return as<usize>(second - first); }
    [[nodiscard]] constexpr bool empty() const noexcept { return first == second; }
    [[nodiscard]] constexpr bool operator==(const PtrRange&) const noexcept = default;
};

template <typename Ptr> struct MinMaxPtr {
    Ptr min = nullptr;
    Ptr max = nullptr;

    [[nodiscard]] constexpr bool operator==(const MinMaxPtr&) const noexcept = default;
};

namespace detail {

template <typename> inline constexpr bool kIsArrayRef = false;
template <typename T> inline constexpr bool kIsArrayRef<ArrayRef<T>> = true;
template <typename T> inline constexpr bool kIsArrayRef<MutArrayRef<T>> = true;

template <typename R>
concept NonSliceContiguousRange = ContiguousRange<const R> && (!kIsArrayRef<RemoveCvRef<R>>);

template <typename R>
concept NonSliceMutContiguousRange = MutContiguousRange<R> && (!kIsArrayRef<RemoveCvRef<R>>);

template <typename R>
[[nodiscard]] constexpr auto to_const_slice(const R& range) noexcept {
    using Elem = keel::RemoveCv<keel::RemovePointer<decltype(range.data())>>;
    return ArrayRef<Elem>(range.data(), as<usize>(range.size()));
}

template <typename T, typename LessFn>
constexpr void insertion_sort_range(T* data, usize count, LessFn& less) noexcept {
    for (usize i = 1; i < count; ++i) {
        T key = keel::move(data[i]);
        usize j = i;
        while (j > 0 && less(key, data[j - 1])) {
            data[j] = keel::move(data[j - 1]);
            --j;
        }
        data[j] = keel::move(key);
    }
}

} // namespace detail

// Non-recursive median-of-three quicksort with insertion-sort threshold and tail-call elimination.
template <typename T, typename LessFn = DefaultLess>
constexpr void sort(T* data, usize count, LessFn less = LessFn{}) noexcept {
    if (count <= 1) return;

    struct Range {
        isize lo;
        isize hi;
    };
    Range stack[64]{};
    usize sp = 0;
    stack[sp++] = Range{0, as<isize>(count - 1)};

    while (sp > 0) {
        const Range cur = stack[--sp];
        isize lo = cur.lo;
        isize hi = cur.hi;

        while (hi - lo >= 16) {
            const isize mid = lo + ((hi - lo) >> 1);
            if (less(data[mid], data[lo])) keel::swap(data[mid], data[lo]);
            if (less(data[hi], data[lo])) keel::swap(data[hi], data[lo]);
            if (less(data[hi], data[mid])) keel::swap(data[hi], data[mid]);

            isize pivot_idx = mid;
            isize i = lo;
            isize j = hi;
            while (true) {
                while (less(data[i], data[pivot_idx])) ++i;
                while (less(data[pivot_idx], data[j])) --j;
                if (i >= j) break;
                keel::swap(data[i], data[j]);
                if (pivot_idx == i) {
                    pivot_idx = j;
                } else if (pivot_idx == j) {
                    pivot_idx = i;
                }
                ++i;
                --j;
            }

            if (j - lo < hi - i) {
                if (i < hi && sp < 64) stack[sp++] = Range{i, hi};
                hi = j;
            } else {
                if (lo < j && sp < 64) stack[sp++] = Range{lo, j};
                lo = i;
            }
        }

        if (hi > lo) {
            detail::insertion_sort_range(data + lo, as<usize>(hi - lo + 1), less);
        }
    }
}

template <typename T, typename LessFn = DefaultLess>
constexpr void sort(MutArrayRef<T> slice, LessFn less = LessFn{}) noexcept {
    keel::sort(slice.data(), slice.size(), keel::move(less));
}

template <detail::NonSliceMutContiguousRange R, typename LessFn = DefaultLess>
constexpr void sort(R& range, LessFn less = LessFn{}) noexcept {
    keel::sort(range.data(), as<usize>(range.size()), keel::move(less));
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize lower_bound(ArrayRef<T> slice, const V& value, LessFn less = LessFn{}) noexcept {
    usize lo = 0;
    usize hi = slice.size();
    while (lo < hi) {
        const usize mid = lo + ((hi - lo) >> 1);
        if (less(slice[mid], value)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

template <detail::NonSliceContiguousRange R, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize lower_bound(const R& range, const V& value, LessFn less = LessFn{}) noexcept {
    return keel::lower_bound(detail::to_const_slice(range), value, keel::move(less));
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize upper_bound(ArrayRef<T> slice, const V& value, LessFn less = LessFn{}) noexcept {
    usize lo = 0;
    usize hi = slice.size();
    while (lo < hi) {
        const usize mid = lo + ((hi - lo) >> 1);
        if (!less(value, slice[mid])) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

template <detail::NonSliceContiguousRange R, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize upper_bound(const R& range, const V& value, LessFn less = LessFn{}) noexcept {
    return keel::upper_bound(detail::to_const_slice(range), value, keel::move(less));
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool binary_search(ArrayRef<T> slice, const V& value, LessFn less = LessFn{}) noexcept {
    const usize idx = keel::lower_bound(slice, value, less);
    return idx < slice.size() && !less(value, slice[idx]);
}

template <detail::NonSliceContiguousRange R, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool binary_search(const R& range, const V& value, LessFn less = LessFn{}) noexcept {
    return keel::binary_search(detail::to_const_slice(range), value, keel::move(less));
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr IndexRange equal_range(ArrayRef<T> slice, const V& value, LessFn less = LessFn{}) noexcept {
    const usize lo = keel::lower_bound(slice, value, less);
    const usize hi = lo + keel::upper_bound(slice.drop_front(lo), value, less);
    return IndexRange{lo, hi};
}

template <detail::NonSliceContiguousRange R, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr IndexRange equal_range(const R& range, const V& value, LessFn less = LessFn{}) noexcept {
    return keel::equal_range(detail::to_const_slice(range), value, keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize is_sorted_until(ArrayRef<T> slice, LessFn less = LessFn{}) noexcept {
    if (slice.size() <= 1) return slice.size();
    for (usize i = 1; i < slice.size(); ++i) {
        if (less(slice[i], slice[i - 1])) return i;
    }
    return slice.size();
}

template <detail::NonSliceContiguousRange R, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize is_sorted_until(const R& range, LessFn less = LessFn{}) noexcept {
    return keel::is_sorted_until(detail::to_const_slice(range), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool is_sorted(ArrayRef<T> slice, LessFn less = LessFn{}) noexcept {
    return keel::is_sorted_until(slice, keel::move(less)) == slice.size();
}

template <detail::NonSliceContiguousRange R, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool is_sorted(const R& range, LessFn less = LessFn{}) noexcept {
    return keel::is_sorted(detail::to_const_slice(range), keel::move(less));
}

template <typename T> constexpr void reverse(MutArrayRef<T> slice) noexcept {
    if (slice.size() <= 1) return;
    usize i = 0;
    usize j = slice.size() - 1;
    while (i < j) {
        keel::swap(slice[i], slice[j]);
        ++i;
        --j;
    }
}

template <typename T> constexpr void fill(MutArrayRef<T> slice, const T& value) {
    for (usize i = 0; i < slice.size(); ++i) {
        slice[i] = value;
    }
}

template <detail::NonSliceMutContiguousRange R, typename T>
constexpr void fill(R& range, const T& value) {
    auto* p = range.data();
    const usize n = as<usize>(range.size());
    for (usize i = 0; i < n; ++i) {
        p[i] = value;
    }
}

template <typename T, typename Fn> constexpr void for_each(T* data, usize count, Fn&& fn) {
    for (usize i = 0; i < count; ++i) {
        fn(data[i]);
    }
}

template <typename T, typename Fn> constexpr void for_each(const T* data, usize count, Fn&& fn) {
    for (usize i = 0; i < count; ++i) {
        fn(data[i]);
    }
}

template <typename T, typename Fn> constexpr void for_each(MutArrayRef<T> slice, Fn&& fn) {
    keel::for_each(slice.data(), slice.size(), keel::forward<Fn>(fn));
}

template <typename T, typename Fn> constexpr void for_each(ArrayRef<T> slice, Fn&& fn) {
    keel::for_each(slice.data(), slice.size(), keel::forward<Fn>(fn));
}

template <detail::NonSliceMutContiguousRange R, typename Fn>
constexpr void for_each(R& range, Fn&& fn) {
    keel::for_each(range.data(), as<usize>(range.size()), keel::forward<Fn>(fn));
}

template <detail::NonSliceContiguousRange R, typename Fn>
constexpr void for_each(const R& range, Fn&& fn) {
    keel::for_each(range.data(), as<usize>(range.size()), keel::forward<Fn>(fn));
}

template <typename In, typename Fn, typename Out>
constexpr void transform(ArrayRef<In> src, Fn&& fn, MutArrayRef<Out> dst) {
    KEEL_BOUNDS_ASSERT(src.size() <= dst.size());
    const usize n = src.size();
    for (usize i = 0; i < n; ++i) {
        dst[i] = fn(src[i]);
    }
}

template <typename InR, typename Fn, typename OutR>
    requires(ContiguousRange<const InR> && MutContiguousRange<OutR> &&
             !(detail::kIsArrayRef<RemoveCvRef<InR>> && detail::kIsArrayRef<RemoveCvRef<OutR>>))
constexpr void transform(const InR& src, Fn&& fn, OutR& dst) {
    KEEL_BOUNDS_ASSERT(as<usize>(src.size()) <= as<usize>(dst.size()));
    const auto* in = src.data();
    auto* out = dst.data();
    const usize n = as<usize>(src.size());
    for (usize i = 0; i < n; ++i) {
        out[i] = fn(in[i]);
    }
}

template <typename T> constexpr void iota(MutArrayRef<T> slice, T start = T{0}) {
    for (usize i = 0; i < slice.size(); ++i) {
        slice[i] = start;
        ++start;
    }
}

template <detail::NonSliceMutContiguousRange R, typename T = RemoveCvRef<decltype(*detail::declval<R&>().data())>>
constexpr void iota(R& range, T start = T{0}) {
    keel::iota(MutArrayRef<RemoveReference<decltype(*range.data())>>(range.data(), as<usize>(range.size())), start);
}

template <typename T, typename Pred>
[[nodiscard]] constexpr bool all_of(ArrayRef<T> slice, Pred&& pred) {
    for (usize i = 0; i < slice.size(); ++i) {
        if (!pred(slice[i])) return false;
    }
    return true;
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr bool all_of(const R& range, Pred&& pred) {
    return keel::all_of(detail::to_const_slice(range), keel::forward<Pred>(pred));
}

template <typename T, typename Pred>
[[nodiscard]] constexpr bool any_of(ArrayRef<T> slice, Pred&& pred) {
    for (usize i = 0; i < slice.size(); ++i) {
        if (pred(slice[i])) return true;
    }
    return false;
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr bool any_of(const R& range, Pred&& pred) {
    return keel::any_of(detail::to_const_slice(range), keel::forward<Pred>(pred));
}

template <typename T, typename Pred>
[[nodiscard]] constexpr bool none_of(ArrayRef<T> slice, Pred&& pred) {
    return !keel::any_of(slice, keel::forward<Pred>(pred));
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr bool none_of(const R& range, Pred&& pred) {
    return !keel::any_of(detail::to_const_slice(range), keel::forward<Pred>(pred));
}

template <typename T, typename V>
[[nodiscard]] constexpr usize find(ArrayRef<T> slice, const V& value, usize from = 0) {
    return slice.find(value, from);
}

template <detail::NonSliceContiguousRange R, typename V>
[[nodiscard]] constexpr usize find(const R& range, const V& value, usize from = 0) {
    return detail::to_const_slice(range).find(value, from);
}

template <typename T, typename V>
[[nodiscard]] constexpr usize find_last(ArrayRef<T> slice, const V& value, usize from = kInvalidIndex) {
    return slice.rfind(value, from);
}

template <detail::NonSliceContiguousRange R, typename V>
[[nodiscard]] constexpr usize find_last(const R& range, const V& value, usize from = kInvalidIndex) {
    return detail::to_const_slice(range).rfind(value, from);
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize find_if(ArrayRef<T> slice, Pred&& pred, usize from = 0) {
    return slice.find_if(keel::forward<Pred>(pred), from);
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr usize find_if(const R& range, Pred&& pred, usize from = 0) {
    return detail::to_const_slice(range).find_if(keel::forward<Pred>(pred), from);
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize find_last_if(ArrayRef<T> slice, Pred&& pred, usize from = kInvalidIndex) {
    return slice.rfind_if(keel::forward<Pred>(pred), from);
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr usize find_last_if(const R& range, Pred&& pred, usize from = kInvalidIndex) {
    return detail::to_const_slice(range).rfind_if(keel::forward<Pred>(pred), from);
}

template <typename T, typename V>
[[nodiscard]] constexpr bool contains(ArrayRef<T> slice, const V& value) {
    return slice.contains(value);
}

template <typename R, typename V>
    requires(!detail::kIsArrayRef<RemoveCvRef<R>>) &&
            (requires(const R& r, const V& v) { r.contains(v); } || ContiguousRange<const R> || IterableRange<const R>)
[[nodiscard]] constexpr bool contains(const R& range, const V& value) {
    if constexpr (requires { range.contains(value); }) {
        return range.contains(value);
    } else if constexpr (ContiguousRange<const R>) {
        return detail::to_const_slice(range).contains(value);
    } else {
        for (const auto& elem : range) {
            if (elem == value) return true;
        }
        return false;
    }
}

template <typename T1, typename T2, typename EqFn = DefaultEqual>
[[nodiscard]] constexpr usize search(ArrayRef<T1> hay, ArrayRef<T2> needle, EqFn eq = EqFn{}) {
    if constexpr (IsSame<RemoveCv<T1>, RemoveCv<T2>> && IsSame<RemoveCvRef<EqFn>, DefaultEqual>) {
        return hay.find_slice(needle);
    } else {
        if (needle.empty()) return 0;
        if (needle.size() > hay.size()) return kInvalidIndex;
        const usize limit = hay.size() - needle.size();
        for (usize i = 0; i <= limit; ++i) {
            bool ok = true;
            for (usize k = 0; k < needle.size(); ++k) {
                if (!eq(hay[i + k], needle[k])) {
                    ok = false;
                    break;
                }
            }
            if (ok) return i;
        }
        return kInvalidIndex;
    }
}

template <typename R1, typename R2, typename EqFn = DefaultEqual>
    requires(ContiguousRange<const R1> && ContiguousRange<const R2> &&
             !(detail::kIsArrayRef<RemoveCvRef<R1>> && detail::kIsArrayRef<RemoveCvRef<R2>>))
[[nodiscard]] constexpr usize search(const R1& hay, const R2& needle, EqFn eq = EqFn{}) {
    return keel::search(detail::to_const_slice(hay), detail::to_const_slice(needle), keel::move(eq));
}

template <typename T, typename V>
[[nodiscard]] constexpr usize count(ArrayRef<T> slice, const V& value) {
    usize n = 0;
    for (usize i = 0; i < slice.size(); ++i) {
        if (slice[i] == value) ++n;
    }
    return n;
}

template <detail::NonSliceContiguousRange R, typename V>
[[nodiscard]] constexpr usize count(const R& range, const V& value) {
    return keel::count(detail::to_const_slice(range), value);
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize count_if(ArrayRef<T> slice, Pred&& pred) {
    usize n = 0;
    for (usize i = 0; i < slice.size(); ++i) {
        if (pred(slice[i])) ++n;
    }
    return n;
}

template <detail::NonSliceContiguousRange R, typename Pred>
[[nodiscard]] constexpr usize count_if(const R& range, Pred&& pred) {
    return keel::count_if(detail::to_const_slice(range), keel::forward<Pred>(pred));
}

// ============================================================================
// Type-Safe Bulk Memory Operations (replaces raw std::memcpy / memmove / memset)
// ============================================================================

template <typename T>
constexpr void copy_n(const T* src, usize count, T* dst) noexcept(IsTriviallyCopyable<T>) {
    if (count == 0) return;
    if constexpr (IsTriviallyCopyable<T>) {
        if (!__builtin_is_constant_evaluated()) {
            mem_copy(dst, src, count * sizeof(T));
            return;
        }
    }
    for (usize i = 0; i < count; ++i) {
        dst[i] = src[i];
    }
}

template <typename T>
constexpr void copy(ArrayRef<T> src, MutArrayRef<T> dst) noexcept(IsTriviallyCopyable<T>) {
    KEEL_BOUNDS_ASSERT(dst.size() >= src.size());
    keel::copy_n(src.data(), src.size(), dst.data());
}

template <typename SrcR, typename DstR>
    requires(ContiguousRange<const SrcR> && MutContiguousRange<DstR> &&
             !(detail::kIsArrayRef<RemoveCvRef<SrcR>> && detail::kIsArrayRef<RemoveCvRef<DstR>>))
constexpr void copy(const SrcR& src, DstR& dst) {
    KEEL_BOUNDS_ASSERT(as<usize>(dst.size()) >= as<usize>(src.size()));
    keel::copy_n(src.data(), as<usize>(src.size()), dst.data());
}

template <typename T>
constexpr void move_n(const T* src, usize count, T* dst) noexcept(IsTriviallyCopyable<T>) {
    if (count == 0 || dst == src) return;
    if constexpr (IsTriviallyCopyable<T>) {
        if (!__builtin_is_constant_evaluated()) {
            mem_move(dst, src, count * sizeof(T));
            return;
        }
    }
    if (dst < src) {
        for (usize i = 0; i < count; ++i) {
            dst[i] = keel::move(const_cast<T&>(src[i]));
        }
    } else {
        for (usize i = count; i > 0; --i) {
            dst[i - 1] = keel::move(const_cast<T&>(src[i - 1]));
        }
    }
}

template <typename T>
constexpr void zero_n(T* dst, usize count) noexcept(IsTriviallyCopyable<T>) {
    if (count == 0) return;
    if constexpr (IsTriviallyCopyable<T>) {
        if (!__builtin_is_constant_evaluated()) {
            mem_zero(dst, count * sizeof(T));
            return;
        }
    }
    for (usize i = 0; i < count; ++i) {
        dst[i] = T{};
    }
}

template <typename T>
constexpr void zero(MutArrayRef<T> dst) noexcept(IsTriviallyCopyable<T>) {
    keel::zero_n(dst.data(), dst.size());
}

template <detail::NonSliceMutContiguousRange R>
constexpr void zero(R& range) {
    keel::zero_n(range.data(), as<usize>(range.size()));
}

template <typename T>
[[nodiscard]] constexpr bool equal_n(const T* a, const T* b, usize count) noexcept {
    if (count == 0 || a == b) return true;
    if constexpr (IsBytewiseEqualityComparable<T>) {
        if (!__builtin_is_constant_evaluated()) {
            return mem_eq(a, b, count * sizeof(T));
        }
    }
    for (usize i = 0; i < count; ++i) {
        if (!(a[i] == b[i])) return false;
    }
    return true;
}

// ============================================================================
// Contiguous Pointer-Range Overloads & Extended Algorithms
// (replaces <algorithm> and <numeric>)
// ============================================================================

template <typename T, typename LessFn = DefaultLess>
constexpr void sort(T* first, T* last, LessFn less = LessFn{}) noexcept {
    if (first >= last) return;
    keel::sort(first, as<usize>(last - first), keel::move(less));
}

template <typename T> constexpr void reverse(T* first, T* last) noexcept {
    if (first >= last) return;
    keel::reverse(MutArrayRef<T>(first, as<usize>(last - first)));
}

template <detail::NonSliceMutContiguousRange R>
constexpr void reverse(R& range) noexcept {
    keel::reverse(range.data(), range.data() + as<usize>(range.size()));
}

template <typename T>
constexpr T* swap_ranges(T* first1, T* last1, T* first2) noexcept {
    static_assert(!IsConst<T>, "keel::swap_ranges requires non-const element type");
    if (first1 >= last1) return first2;
    const usize count = as<usize>(last1 - first1);
    if (first1 == first2) return first2 + count;
    if constexpr (IsTriviallyCopyable<T>) {
        if (!__builtin_is_constant_evaluated()) {
            const usize p1 = reinterpret_cast<usize>(first1);
            const usize p2 = reinterpret_cast<usize>(first2);
            const usize total_bytes = count * sizeof(T);
            const bool disjoint = (p1 < p2) ? (p2 - p1 >= total_bytes) : (p1 - p2 >= total_bytes);
            if (disjoint) {
                constexpr usize kBufBytes = 512;
                alignas(64) u8 tmp[kBufBytes];
                u8* b1 = reinterpret_cast<u8*>(first1);
                u8* b2 = reinterpret_cast<u8*>(first2);
                usize rem = total_bytes;
                while (rem > 0) {
                    const usize chunk = (rem < kBufBytes) ? rem : kBufBytes;
                    mem_copy(tmp, b1, chunk);
                    mem_copy(b1, b2, chunk);
                    mem_copy(b2, tmp, chunk);
                    b1 += chunk;
                    b2 += chunk;
                    rem -= chunk;
                }
                return first2 + count;
            }
        }
    }
    for (usize i = 0; i < count; ++i) {
        keel::swap(first1[i], first2[i]);
    }
    return first2 + count;
}

template <typename T>
constexpr void swap_ranges(MutArrayRef<T> a, MutArrayRef<T> b) noexcept {
    KEEL_BOUNDS_ASSERT(a.size() == b.size());
    keel::discard(keel::swap_ranges(a.data(), a.data() + a.size(), b.data()));
}

template <typename R1, typename R2>
    requires(MutContiguousRange<R1> && MutContiguousRange<R2> &&
             !(detail::kIsArrayRef<RemoveCvRef<R1>> && detail::kIsArrayRef<RemoveCvRef<R2>>))
constexpr void swap_ranges(R1& a, R2& b) noexcept {
    using T1 = RemoveReference<decltype(*a.data())>;
    using T2 = RemoveReference<decltype(*b.data())>;
    static_assert(IsSame<T1, T2> && !IsConst<T1>,
                  "keel::swap_ranges requires mutable ranges with matching element types");
    const usize n = as<usize>(a.size());
    KEEL_BOUNDS_ASSERT(n == as<usize>(b.size()));
    keel::discard(keel::swap_ranges(a.data(), a.data() + n, b.data()));
}

template <typename T, usize N>
constexpr void swap_ranges(T (&a)[N], T (&b)[N]) noexcept {
    static_assert(!IsConst<T>, "keel::swap_ranges requires non-const element type");
    keel::discard(keel::swap_ranges(a, a + N, b));
}

template <typename T>
constexpr T* rotate(T* first, T* middle, T* last) noexcept {
    static_assert(!IsConst<T>, "keel::rotate requires non-const element type");
    KEEL_BOUNDS_ASSERT(first <= middle && middle <= last);
    if (first == middle) return last;
    if (middle == last) return first;

    T* const ret = first + (last - middle);

    while (true) {
        const usize left = as<usize>(middle - first);
        const usize right = as<usize>(last - middle);

        if (left == right) {
            keel::discard(keel::swap_ranges(first, middle, middle));
            break;
        }

        if constexpr (IsTriviallyCopyable<T>) {
            if (!__builtin_is_constant_evaluated()) {
                constexpr usize kBufBytes = 512;
                const usize min_len = (left < right) ? left : right;
                if (min_len <= kBufBytes / sizeof(T)) {
                    alignas(64) u8 buf[kBufBytes];
                    const usize left_bytes = left * sizeof(T);
                    const usize right_bytes = right * sizeof(T);
                    if (left < right) {
                        mem_copy(buf, first, left_bytes);
                        mem_move(first, middle, right_bytes);
                        mem_copy(first + right, buf, left_bytes);
                    } else {
                        mem_copy(buf, middle, right_bytes);
                        mem_move(first + right, first, left_bytes);
                        mem_copy(first, buf, right_bytes);
                    }
                    break;
                }
            }
        }

        if (left == 1) {
            T tmp = keel::move(*first);
            keel::move_n(middle, right, first);
            *(last - 1) = keel::move(tmp);
            break;
        }
        if (right == 1) {
            T tmp = keel::move(*(last - 1));
            keel::move_n(first, left, first + 1);
            *first = keel::move(tmp);
            break;
        }

        if (left < right) {
            keel::discard(keel::swap_ranges(first, middle, middle));
            first = middle;
            middle += left;
        } else {
            keel::discard(keel::swap_ranges(middle - right, middle, middle));
            last = middle;
            middle -= right;
        }
    }

    return ret;
}

template <typename T>
constexpr usize rotate(MutArrayRef<T> slice, usize middle) noexcept {
    KEEL_BOUNDS_ASSERT(middle <= slice.size());
    T* const p = slice.data();
    T* const new_first = keel::rotate(p, p + middle, p + slice.size());
    return as<usize>(new_first - p);
}

template <detail::NonSliceMutContiguousRange R>
constexpr usize rotate(R& range, usize middle) noexcept {
    auto* const p = range.data();
    const usize n = as<usize>(range.size());
    KEEL_BOUNDS_ASSERT(middle <= n);
    auto* const new_first = keel::rotate(p, p + middle, p + n);
    return as<usize>(new_first - p);
}

template <typename T, usize N>
constexpr usize rotate(T (&arr)[N], usize middle) noexcept {
    KEEL_BOUNDS_ASSERT(middle <= N);
    T* const new_first = keel::rotate(arr, arr + middle, arr + N);
    return as<usize>(new_first - arr);
}

template <typename T>
constexpr void rotate_left(MutArrayRef<T> slice, usize count) noexcept {
    KEEL_BOUNDS_ASSERT(count <= slice.size());
    if (slice.size() <= 1 || count == 0 || count == slice.size()) return;
    T* const p = slice.data();
    keel::discard(keel::rotate(p, p + count, p + slice.size()));
}

template <detail::NonSliceMutContiguousRange R>
constexpr void rotate_left(R& range, usize count) noexcept {
    using Elem = RemoveReference<decltype(*range.data())>;
    keel::rotate_left(MutArrayRef<Elem>(range.data(), as<usize>(range.size())), count);
}

template <typename T, usize N>
constexpr void rotate_left(T (&arr)[N], usize count) noexcept {
    keel::rotate_left(MutArrayRef<T>(arr, N), count);
}

template <typename T>
constexpr void rotate_right(MutArrayRef<T> slice, usize count) noexcept {
    KEEL_BOUNDS_ASSERT(count <= slice.size());
    if (slice.size() <= 1 || count == 0 || count == slice.size()) return;
    T* const p = slice.data();
    const usize n = slice.size();
    keel::discard(keel::rotate(p, p + (n - count), p + n));
}

template <detail::NonSliceMutContiguousRange R>
constexpr void rotate_right(R& range, usize count) noexcept {
    using Elem = RemoveReference<decltype(*range.data())>;
    keel::rotate_right(MutArrayRef<Elem>(range.data(), as<usize>(range.size())), count);
}

template <typename T, usize N>
constexpr void rotate_right(T (&arr)[N], usize count) noexcept {
    keel::rotate_right(MutArrayRef<T>(arr, N), count);
}

template <typename T, typename V> constexpr void fill(T* first, T* last, const V& value) {
    for (T* it = first; it < last; ++it) {
        *it = value;
    }
}

template <typename T, typename V> constexpr T* fill_n(T* dst, usize count, const V& value) {
    for (usize i = 0; i < count; ++i) {
        dst[i] = value;
    }
    return dst + count;
}

template <typename T, typename V> constexpr void iota(T* first, T* last, V start) {
    for (T* it = first; it < last; ++it) {
        *it = static_cast<T>(start);
        ++start;
    }
}

template <typename SrcPtr, typename DstPtr>
    requires(IsPointer<SrcPtr> && IsPointer<DstPtr>)
constexpr DstPtr copy(SrcPtr first, SrcPtr last, DstPtr dst) {
    if (first >= last) return dst;
    const usize count = as<usize>(last - first);
    using SrcVal = RemoveCv<RemovePointer<SrcPtr>>;
    using DstVal = RemoveCv<RemovePointer<DstPtr>>;
    if constexpr (IsSame<SrcVal, DstVal> && IsTriviallyCopyable<DstVal>) {
        if (!__builtin_is_constant_evaluated()) {
            mem_copy(dst, first, count * sizeof(DstVal));
            return dst + count;
        }
    }
    for (usize i = 0; i < count; ++i) {
        dst[i] = first[i];
    }
    return dst + count;
}

template <typename SrcPtr, typename DstPtr>
    requires(IsPointer<SrcPtr> && IsPointer<DstPtr>)
constexpr DstPtr rotate_copy(SrcPtr first, SrcPtr middle, SrcPtr last, DstPtr dst) {
    KEEL_BOUNDS_ASSERT(first <= middle && middle <= last);
    dst = keel::copy(middle, last, dst);
    return keel::copy(first, middle, dst);
}

template <typename T>
constexpr void rotate_copy(ArrayRef<T> src, usize middle, MutArrayRef<T> dst) noexcept(IsTriviallyCopyable<T>) {
    const usize n = src.size();
    KEEL_BOUNDS_ASSERT(middle <= n);
    KEEL_BOUNDS_ASSERT(dst.size() >= n);
    if (n == 0) return;
    if (!__builtin_is_constant_evaluated()) {
        const usize ps = reinterpret_cast<usize>(src.data());
        const usize pd = reinterpret_cast<usize>(dst.data());
        const usize total_bytes = n * sizeof(T);
        KEEL_BOUNDS_ASSERT((ps < pd) ? (pd - ps >= total_bytes) : (ps - pd >= total_bytes));
    }
    const T* const p = src.data();
    keel::discard(keel::rotate_copy(p, p + middle, p + n, dst.data()));
}

template <typename SrcR, typename DstR>
    requires(ContiguousRange<const SrcR> && MutContiguousRange<DstR> &&
             !(detail::kIsArrayRef<RemoveCvRef<SrcR>> && detail::kIsArrayRef<RemoveCvRef<DstR>>))
constexpr void rotate_copy(const SrcR& src, usize middle, DstR& dst) {
    using SrcElem = RemoveCv<RemovePointer<decltype(src.data())>>;
    using DstElem = RemoveCv<RemovePointer<decltype(dst.data())>>;
    static_assert(IsSame<SrcElem, DstElem>,
                  "keel::rotate_copy requires source and destination ranges with matching element types");
    keel::rotate_copy(ArrayRef<SrcElem>(src.data(), as<usize>(src.size())),
                      middle,
                      MutArrayRef<DstElem>(dst.data(), as<usize>(dst.size())));
}

template <typename T, usize N1, usize N2>
constexpr void rotate_copy(const T (&src)[N1], usize middle, T (&dst)[N2]) noexcept(IsTriviallyCopyable<T>) {
    static_assert(!IsConst<T>, "keel::rotate_copy destination array must not be const");
    keel::rotate_copy(ArrayRef<T>(src, N1), middle, MutArrayRef<T>(dst, N2));
}

template <typename SrcPtr1, typename SrcPtr2>
    requires(IsPointer<SrcPtr1> && IsPointer<SrcPtr2>)
[[nodiscard]] constexpr bool equal(SrcPtr1 first1, SrcPtr1 last1, SrcPtr2 first2) {
    if (first1 >= last1) return true;
    using V1 = RemoveCv<RemovePointer<SrcPtr1>>;
    using V2 = RemoveCv<RemovePointer<SrcPtr2>>;
    if constexpr (IsSame<V1, V2> && IsBytewiseEqualityComparable<V1>) {
        if (!__builtin_is_constant_evaluated()) {
            return mem_eq(first1, first2, as<usize>(last1 - first1) * sizeof(V1));
        }
    }
    for (; first1 < last1; ++first1, ++first2) {
        if (!(*first1 == *first2)) return false;
    }
    return true;
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr T* lower_bound(T* first, T* last, const V& value, LessFn less = LessFn{}) {
    if (first >= last) return last;
    const usize n = as<usize>(last - first);
    usize lo = 0;
    usize hi = n;
    while (lo < hi) {
        const usize mid = lo + ((hi - lo) >> 1);
        if (less(first[mid], value)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return first + lo;
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr T* upper_bound(T* first, T* last, const V& value, LessFn less = LessFn{}) {
    if (first >= last) return last;
    const usize n = as<usize>(last - first);
    usize lo = 0;
    usize hi = n;
    while (lo < hi) {
        const usize mid = lo + ((hi - lo) >> 1);
        if (!less(value, first[mid])) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return first + lo;
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool binary_search(const T* first, const T* last, const V& value, LessFn less = LessFn{}) {
    const T* it = keel::lower_bound(first, last, value, less);
    return it != last && !less(value, *it);
}

template <typename T, typename V, typename LessFn = DefaultLess>
[[nodiscard]] constexpr PtrRange<T*> equal_range(T* first, T* last, const V& value, LessFn less = LessFn{}) {
    T* lo = keel::lower_bound(first, last, value, less);
    T* hi = keel::upper_bound(lo, last, value, less);
    return PtrRange<T*>{lo, hi};
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr const T* is_sorted_until(const T* first, const T* last, LessFn less = LessFn{}) {
    if (last - first <= 1) return last;
    for (const T* it = first + 1; it < last; ++it) {
        if (less(*it, *(it - 1))) return it;
    }
    return last;
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr bool is_sorted(const T* first, const T* last, LessFn less = LessFn{}) {
    return keel::is_sorted_until(first, last, keel::move(less)) == last;
}

template <typename T, typename V> [[nodiscard]] constexpr T* find(T* first, T* last, const V& value) {
    if (first >= last) return last;
    if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T> && IsSame<RemoveCv<T>, RemoveCvRef<V>>) {
        if (!__builtin_is_constant_evaluated()) {
            u8 target_byte = 0;
            mem_copy(&target_byte, &value, 1);
            const void* p = mem_chr(first, target_byte, as<usize>(last - first));
            return p ? const_cast<T*>(static_cast<const T*>(p)) : last;
        }
    }
    for (T* it = first; it < last; ++it) {
        if (*it == value) return it;
    }
    return last;
}

template <typename T, typename V> [[nodiscard]] constexpr T* find_last(T* first, T* last, const V& value) {
    if (first >= last) return last;
    if constexpr (sizeof(T) == 1 && IsBytewiseEqualityComparable<T> && IsSame<RemoveCv<T>, RemoveCvRef<V>>) {
        if (!__builtin_is_constant_evaluated()) {
            u8 target_byte = 0;
            mem_copy(&target_byte, &value, 1);
            const void* p = mem_rchr(first, target_byte, as<usize>(last - first));
            return p ? const_cast<T*>(static_cast<const T*>(p)) : last;
        }
    }
    for (T* it = last; it > first; --it) {
        if (*(it - 1) == value) return it - 1;
    }
    return last;
}

template <typename T, typename Pred> [[nodiscard]] constexpr T* find_if(T* first, T* last, Pred&& pred) {
    for (T* it = first; it < last; ++it) {
        if (pred(*it)) return it;
    }
    return last;
}

template <typename T, typename Pred> [[nodiscard]] constexpr T* find_last_if(T* first, T* last, Pred&& pred) {
    for (T* it = last; it > first; --it) {
        if (pred(*(it - 1))) return it - 1;
    }
    return last;
}

template <typename T1, typename T2, typename EqFn = DefaultEqual>
[[nodiscard]] constexpr T1* search(T1* first1, T1* last1, const T2* first2, const T2* last2, EqFn eq = EqFn{}) {
    if (first2 >= last2) return first1;
    if (first1 >= last1) return last1;
    const usize len1 = as<usize>(last1 - first1);
    const usize len2 = as<usize>(last2 - first2);
    const usize idx = keel::search(ArrayRef<RemoveCv<T1>>(first1, len1),
                                   ArrayRef<RemoveCv<T2>>(first2, len2),
                                   keel::move(eq));
    return (idx == kInvalidIndex) ? last1 : (first1 + idx);
}

template <typename T, typename V> [[nodiscard]] constexpr usize count(const T* first, const T* last, const V& value) {
    usize n = 0;
    for (const T* it = first; it < last; ++it) {
        if (*it == value) ++n;
    }
    return n;
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize count_if(const T* first, const T* last, Pred&& pred) {
    usize n = 0;
    for (const T* it = first; it < last; ++it) {
        if (pred(*it)) ++n;
    }
    return n;
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr T* min_element(T* first, T* last, LessFn less = LessFn{}) {
    if (first >= last) return last;
    T* best = first;
    for (T* it = first + 1; it < last; ++it) {
        if (less(*it, *best)) best = it;
    }
    return best;
}

template <typename R, typename LessFn = DefaultLess>
    requires ContiguousRange<R>
[[nodiscard]] constexpr auto min_element(R&& range, LessFn less = LessFn{}) {
    auto* p = range.data();
    return keel::min_element(p, p + as<usize>(range.size()), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr T* max_element(T* first, T* last, LessFn less = LessFn{}) {
    if (first >= last) return last;
    T* best = first;
    for (T* it = first + 1; it < last; ++it) {
        if (less(*best, *it)) best = it;
    }
    return best;
}

template <typename R, typename LessFn = DefaultLess>
    requires ContiguousRange<R>
[[nodiscard]] constexpr auto max_element(R&& range, LessFn less = LessFn{}) {
    auto* p = range.data();
    return keel::max_element(p, p + as<usize>(range.size()), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr MinMaxPtr<T*> minmax_element(T* first, T* last, LessFn less = LessFn{}) {
    if (first >= last) return MinMaxPtr<T*>{last, last};
    T* min_p = first;
    T* max_p = first;
    for (T* it = first + 1; it < last; ++it) {
        if (less(*it, *min_p)) {
            min_p = it;
        } else if (!less(*it, *max_p)) {
            max_p = it;
        }
    }
    return MinMaxPtr<T*>{min_p, max_p};
}

template <typename R, typename LessFn = DefaultLess>
    requires ContiguousRange<R>
[[nodiscard]] constexpr auto minmax_element(R&& range, LessFn less = LessFn{}) {
    auto* p = range.data();
    return keel::minmax_element(p, p + as<usize>(range.size()), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize min_index(ArrayRef<T> slice, LessFn less = LessFn{}) {
    if (slice.empty()) return kInvalidIndex;
    const T* it = keel::min_element(slice.data(), slice.data() + slice.size(), keel::move(less));
    return as<usize>(it - slice.data());
}

template <detail::NonSliceContiguousRange R, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize min_index(const R& range, LessFn less = LessFn{}) {
    return keel::min_index(detail::to_const_slice(range), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize max_index(ArrayRef<T> slice, LessFn less = LessFn{}) {
    if (slice.empty()) return kInvalidIndex;
    const T* it = keel::max_element(slice.data(), slice.data() + slice.size(), keel::move(less));
    return as<usize>(it - slice.data());
}

template <detail::NonSliceContiguousRange R, typename LessFn = DefaultLess>
[[nodiscard]] constexpr usize max_index(const R& range, LessFn less = LessFn{}) {
    return keel::max_index(detail::to_const_slice(range), keel::move(less));
}

template <typename T, typename EqFn = DefaultEqual>
[[nodiscard]] constexpr T* unique(T* first, T* last, EqFn eq = EqFn{}) {
    if (first >= last) return last;
    T* dst = first;
    for (T* it = first + 1; it < last; ++it) {
        if (!eq(*dst, *it)) {
            ++dst;
            if (dst != it) *dst = keel::move(*it);
        }
    }
    return dst + 1;
}

template <typename T, typename V> [[nodiscard]] constexpr T* remove(T* first, T* last, const V& value) {
    T* dst = first;
    for (T* it = first; it < last; ++it) {
        if (!(*it == value)) {
            if (dst != it) *dst = keel::move(*it);
            ++dst;
        }
    }
    return dst;
}

template <typename T, typename Pred> [[nodiscard]] constexpr T* remove_if(T* first, T* last, Pred&& pred) {
    T* dst = first;
    for (T* it = first; it < last; ++it) {
        if (!pred(*it)) {
            if (dst != it) *dst = keel::move(*it);
            ++dst;
        }
    }
    return dst;
}

template <typename T, typename V1, typename V2>
constexpr void replace(T* first, T* last, const V1& old_val, const V2& new_val) {
    for (T* it = first; it < last; ++it) {
        if (*it == old_val) *it = new_val;
    }
}

template <typename T, typename Pred>
[[nodiscard]] constexpr T* partition(T* first, T* last, Pred&& pred) {
    while (true) {
        while (first < last && pred(*first)) {
            ++first;
        }
        if (first == last) break;
        --last;
        while (first < last && !pred(*last)) {
            --last;
        }
        if (first == last) break;
        keel::swap(*first, *last);
        ++first;
    }
    return first;
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize partition(MutArrayRef<T> slice, Pred&& pred) {
    T* mid = keel::partition(slice.data(), slice.data() + slice.size(), keel::forward<Pred>(pred));
    return as<usize>(mid - slice.data());
}

template <detail::NonSliceMutContiguousRange R, typename Pred>
[[nodiscard]] constexpr usize partition(R& range, Pred&& pred) {
    auto* p = range.data();
    auto* mid = keel::partition(p, p + as<usize>(range.size()), keel::forward<Pred>(pred));
    return as<usize>(mid - p);
}

namespace detail {

template <typename T, typename Pred>
constexpr T* stable_partition_inplace(T* first, T* last, Pred& pred) {
    const usize len = as<usize>(last - first);
    if (len == 0) return first;
    if (len == 1) return pred(*first) ? last : first;
    T* mid = first + (len >> 1);
    T* left_split = stable_partition_inplace(first, mid, pred);
    T* right_split = stable_partition_inplace(mid, last, pred);
    return keel::rotate(left_split, mid, right_split);
}

template <typename T, typename Pred>
inline T* stable_partition_runtime(T* first, T* last, Pred& pred, Allocator* alloc) {
    const usize count = as<usize>(last - first);
    ArenaTemp scratch = get_scratch(alloc);
    T* false_buf = scratch.arena().try_alloc_array<T>(count);
    if (!false_buf) [[unlikely]] {
        return stable_partition_inplace(first, last, pred);
    }

    struct DestroyGuard {
        T* ptr = nullptr;
        usize constructed = 0;
        ~DestroyGuard() {
            if constexpr (!IsTriviallyDestructible<T>) {
                for (usize k = constructed; k > 0; --k) {
                    ptr[k - 1].~T();
                }
            }
        }
    } guard{false_buf, 0};

    T* true_dst = first;
    for (T* it = first; it < last; ++it) {
        if (pred(*it)) {
            if (true_dst != it) {
                *true_dst = keel::move(*it);
            }
            ++true_dst;
        } else {
            ::new (static_cast<void*>(false_buf + guard.constructed)) T(keel::move(*it));
            ++guard.constructed;
        }
    }

    T* out = true_dst;
    for (usize i = 0; i < guard.constructed; ++i) {
        *out = keel::move(false_buf[i]);
        ++out;
    }
    return true_dst;
}

} // namespace detail

template <typename T, typename Pred>
constexpr T* stable_partition(T* first, T* last, Pred pred, Allocator* alloc = nullptr) {
    if (first >= last) return first;
    if (!__builtin_is_constant_evaluated()) {
        return detail::stable_partition_runtime(first, last, pred, alloc);
    }
    return detail::stable_partition_inplace(first, last, pred);
}

template <typename T, typename Pred>
[[nodiscard]] constexpr usize stable_partition(MutArrayRef<T> slice, Pred pred, Allocator* alloc = nullptr) {
    T* mid = keel::stable_partition(slice.data(), slice.data() + slice.size(), keel::move(pred), alloc);
    return as<usize>(mid - slice.data());
}

template <detail::NonSliceMutContiguousRange R, typename Pred>
[[nodiscard]] constexpr usize stable_partition(R& range, Pred pred, Allocator* alloc = nullptr) {
    auto* p = range.data();
    auto* mid = keel::stable_partition(p, p + as<usize>(range.size()), keel::move(pred), alloc);
    return as<usize>(mid - p);
}

// Single-pass erasure across `Array`, `SmallArray`, `FixedArray`, `ArenaArray`, `String*`, `HashMap`, `HashSet`, `LruCache`.
template <typename Container, typename Pred>
constexpr usize erase_if(Container& c, Pred&& pred) {
    if constexpr (requires { c.erase_if(keel::forward<Pred>(pred)); }) {
        return c.erase_if(keel::forward<Pred>(pred));
    } else {
        static_assert(MutContiguousRange<Container> && requires(Container& x, usize n) { x.resize(n); },
                      "keel::erase_if requires `.erase_if(pred)` or a resizable contiguous container");
        auto* first = c.data();
        const usize old_n = as<usize>(c.size());
        auto* new_end = keel::remove_if(first, first + old_n, keel::forward<Pred>(pred));
        const usize new_n = as<usize>(new_end - first);
        c.resize(new_n);
        return old_n - new_n;
    }
}

template <typename Container, typename V>
constexpr usize erase_value(Container& c, const V& value) {
    return keel::erase_if(c, [&](const auto& elem) { return elem == value; });
}

// ============================================================================
// Heap Operations & Partial Sort / Nth Element
// ============================================================================

namespace detail {

template <typename T, typename LessFn>
constexpr void sift_down(T* first, usize count, usize root, LessFn& less) {
    T val = keel::move(first[root]);
    while (true) {
        usize child = (root << 1) + 1;
        if (child >= count) break;
        if (child + 1 < count && less(first[child], first[child + 1])) {
            ++child;
        }
        if (!less(val, first[child])) break;
        first[root] = keel::move(first[child]);
        root = child;
    }
    first[root] = keel::move(val);
}

} // namespace detail

template <typename T, typename LessFn = DefaultLess>
constexpr void push_heap(T* first, T* last, LessFn less = LessFn{}) {
    if (last - first <= 1) return;
    usize idx = as<usize>(last - first) - 1;
    T val = keel::move(first[idx]);
    while (idx > 0) {
        const usize parent = (idx - 1) >> 1;
        if (!less(first[parent], val)) break;
        first[idx] = keel::move(first[parent]);
        idx = parent;
    }
    first[idx] = keel::move(val);
}

template <typename T, typename LessFn = DefaultLess>
constexpr void pop_heap(T* first, T* last, LessFn less = LessFn{}) {
    const isize diff = last - first;
    if (diff <= 1) return;
    const usize count = as<usize>(diff) - 1;
    keel::swap(first[0], first[count]);
    detail::sift_down(first, count, 0, less);
}

template <typename T, typename LessFn = DefaultLess>
constexpr void make_heap(T* first, T* last, LessFn less = LessFn{}) {
    const isize diff = last - first;
    if (diff <= 1) return;
    const usize count = as<usize>(diff);
    for (usize i = count / 2; i > 0; --i) {
        detail::sift_down(first, count, i - 1, less);
    }
}

template <typename T, typename LessFn = DefaultLess>
constexpr void sort_heap(T* first, T* last, LessFn less = LessFn{}) {
    while (last - first > 1) {
        keel::pop_heap(first, last, less);
        --last;
    }
}

template <typename T, typename LessFn = DefaultLess>
constexpr void partial_sort(T* first, T* middle, T* last, LessFn less = LessFn{}) {
    if (first >= middle || middle > last) return;
    const usize k = as<usize>(middle - first);
    keel::make_heap(first, middle, less);
    for (T* it = middle; it < last; ++it) {
        if (less(*it, *first)) {
            keel::swap(*it, *first);
            detail::sift_down(first, k, 0, less);
        }
    }
    keel::sort_heap(first, middle, less);
}

template <typename T, typename LessFn = DefaultLess>
constexpr void nth_element(T* first, T* nth, T* last, LessFn less = LessFn{}) {
    if (first >= last || nth < first || nth >= last) return;
    T* lo = first;
    T* hi = last - 1;
    while (hi - lo >= 16) {
        T* mid = lo + ((hi - lo) >> 1);
        if (less(*mid, *lo)) keel::swap(*mid, *lo);
        if (less(*hi, *lo)) keel::swap(*hi, *lo);
        if (less(*hi, *mid)) keel::swap(*hi, *mid);

        T* pivot = mid;
        T* i = lo;
        T* j = hi;
        while (true) {
            while (less(*i, *pivot)) ++i;
            while (less(*pivot, *j)) --j;
            if (i >= j) break;
            keel::swap(*i, *j);
            if (pivot == i) {
                pivot = j;
            } else if (pivot == j) {
                pivot = i;
            }
            ++i;
            --j;
        }

        if (nth <= j) {
            hi = j;
        } else if (nth >= i) {
            lo = i;
        } else {
            return;
        }
    }
    if (hi > lo) {
        detail::insertion_sort_range(lo, as<usize>(hi - lo + 1), less);
    }
}

// ============================================================================
// Stable Sort (O(n log n) top-down merge sort with single scratch buffer and
// O(n log^2 n) in-place rotation fallback for constexpr / OOM)
// ============================================================================

namespace detail {

template <typename T, typename LessFn>
constexpr void inplace_merge_range(T* first, T* mid, T* last, LessFn& less) {
    if (first == mid || mid == last) return;
    if (!less(*mid, *(mid - 1))) return;
    const usize left_len = as<usize>(mid - first);
    const usize right_len = as<usize>(last - mid);
    if (left_len + right_len <= 16) {
        insertion_sort_range(first, left_len + right_len, less);
        return;
    }
    T* first_cut = first;
    T* second_cut = mid;
    if (left_len >= right_len) {
        first_cut = first + (left_len >> 1);
        second_cut = keel::lower_bound(mid, last, *first_cut, less);
    } else {
        second_cut = mid + (right_len >> 1);
        first_cut = keel::upper_bound(first, mid, *second_cut, less);
    }
    T* new_mid = keel::rotate(first_cut, mid, second_cut);
    inplace_merge_range(first, first_cut, new_mid, less);
    inplace_merge_range(new_mid, second_cut, last, less);
}

template <typename T, typename LessFn>
void buffered_merge_range(T* first, T* mid, T* last, T* buf, LessFn& less) {
    if (!less(*mid, *(mid - 1))) return;
    const usize left_len = as<usize>(mid - first);
    struct DestroyGuard {
        T* ptr = nullptr;
        usize constructed = 0;
        ~DestroyGuard() {
            if constexpr (!IsTriviallyDestructible<T>) {
                for (usize k = constructed; k > 0; --k) {
                    ptr[k - 1].~T();
                }
            }
        }
    } guard{buf, 0};

    for (usize i = 0; i < left_len; ++i) {
        ::new (static_cast<void*>(buf + i)) T(keel::move(first[i]));
        guard.constructed = i + 1;
    }

    T* l = buf;
    T* l_end = buf + left_len;
    T* r = mid;
    T* out = first;
    while (l < l_end && r < last) {
        if (less(*r, *l)) {
            *out = keel::move(*r);
            ++r;
        } else {
            *out = keel::move(*l);
            ++l;
        }
        ++out;
    }
    while (l < l_end) {
        *out = keel::move(*l);
        ++l;
        ++out;
    }
}

template <typename T, typename LessFn>
constexpr void stable_sort_impl(T* first, T* last, T* buf, LessFn& less) {
    const usize count = as<usize>(last - first);
    if (count <= 16) {
        if (count > 1) insertion_sort_range(first, count, less);
        return;
    }
    T* mid = first + (count >> 1);
    stable_sort_impl(first, mid, buf, less);
    stable_sort_impl(mid, last, buf, less);
    if (!__builtin_is_constant_evaluated() && buf != nullptr) {
        buffered_merge_range(first, mid, last, buf, less);
    } else {
        inplace_merge_range(first, mid, last, less);
    }
}

template <typename T, typename LessFn>
inline void stable_sort_runtime(T* data, usize count, LessFn& less, Allocator* alloc) {
    const usize half = count >> 1;
    ArenaTemp scratch = get_scratch(alloc);
    T* buf = scratch.arena().try_alloc_array<T>(half);
    stable_sort_impl(data, data + count, buf, less);
}

} // namespace detail

template <typename T, typename LessFn = DefaultLess>
constexpr void stable_sort(T* data, usize count, LessFn less = LessFn{},
                           Allocator* alloc = nullptr) {
    if (count <= 1) return;
    if (count <= 16) {
        detail::insertion_sort_range(data, count, less);
        return;
    }
    if (!__builtin_is_constant_evaluated()) {
        detail::stable_sort_runtime(data, count, less, alloc);
    } else {
        detail::stable_sort_impl(data, data + count, static_cast<T*>(nullptr), less);
    }
}

template <typename T, typename LessFn = DefaultLess>
constexpr void stable_sort(T* first, T* last, LessFn less = LessFn{},
                           Allocator* alloc = nullptr) {
    if (first >= last) return;
    keel::stable_sort(first, as<usize>(last - first), keel::move(less), alloc);
}

template <typename T, typename LessFn = DefaultLess>
constexpr void stable_sort(MutArrayRef<T> slice, LessFn less = LessFn{},
                           Allocator* alloc = nullptr) {
    keel::stable_sort(slice.data(), slice.size(), keel::move(less), alloc);
}

template <detail::NonSliceMutContiguousRange R, typename LessFn = DefaultLess>
constexpr void stable_sort(R& range, LessFn less = LessFn{}, Allocator* alloc = nullptr) {
    keel::stable_sort(range.data(), as<usize>(range.size()), keel::move(less), alloc);
}

// ============================================================================
// Permutations
// ============================================================================

template <typename T, typename LessFn = DefaultLess>
constexpr bool next_permutation(T* first, T* last, LessFn less = LessFn{}) {
    if (last - first <= 1) return false;
    T* i = last - 1;
    while (true) {
        T* ii = i;
        --i;
        if (less(*i, *ii)) {
            T* j = last;
            while (!less(*i, *(--j))) {
            }
            keel::swap(*i, *j);
            keel::reverse(ii, last);
            return true;
        }
        if (i == first) {
            keel::reverse(first, last);
            return false;
        }
    }
}

template <typename R, typename LessFn = DefaultLess>
    requires MutContiguousRange<R>
constexpr bool next_permutation(R& range, LessFn less = LessFn{}) {
    auto* p = range.data();
    return keel::next_permutation(p, p + as<usize>(range.size()), keel::move(less));
}

template <typename T, typename LessFn = DefaultLess>
constexpr bool prev_permutation(T* first, T* last, LessFn less = LessFn{}) {
    if (last - first <= 1) return false;
    T* i = last - 1;
    while (true) {
        T* ii = i;
        --i;
        if (less(*ii, *i)) {
            T* j = last;
            while (!less(*(--j), *i)) {
            }
            keel::swap(*i, *j);
            keel::reverse(ii, last);
            return true;
        }
        if (i == first) {
            keel::reverse(first, last);
            return false;
        }
    }
}

template <typename R, typename LessFn = DefaultLess>
    requires MutContiguousRange<R>
constexpr bool prev_permutation(R& range, LessFn less = LessFn{}) {
    auto* p = range.data();
    return keel::prev_permutation(p, p + as<usize>(range.size()), keel::move(less));
}

// ============================================================================
// Numeric Primitives (replaces <numeric>: accumulate, gcd, lcm)
// ============================================================================

template <typename T, typename Acc>
[[nodiscard]] constexpr Acc accumulate(const T* first, const T* last, Acc init) {
    for (const T* it = first; it < last; ++it) {
        init = keel::move(init) + *it;
    }
    return init;
}

template <typename R, typename Acc>
    requires ContiguousRange<const R>
[[nodiscard]] constexpr Acc accumulate(const R& range, Acc init) {
    const auto* p = range.data();
    return keel::accumulate(p, p + as<usize>(range.size()), keel::move(init));
}

template <typename T, typename Acc, typename BinaryOp>
[[nodiscard]] constexpr Acc accumulate(const T* first, const T* last, Acc init, BinaryOp&& op) {
    for (const T* it = first; it < last; ++it) {
        init = op(keel::move(init), *it);
    }
    return init;
}

template <typename R, typename Acc, typename BinaryOp>
    requires ContiguousRange<const R>
[[nodiscard]] constexpr Acc accumulate(const R& range, Acc init, BinaryOp&& op) {
    const auto* p = range.data();
    return keel::accumulate(p, p + as<usize>(range.size()), keel::move(init), keel::forward<BinaryOp>(op));
}

namespace detail {

template <typename T> [[nodiscard]] constexpr u64 abs_to_u64(T v) noexcept {
    if constexpr (IsSigned<T>) {
        return v < 0 ? (u64{0} - as<u64>(v)) : as<u64>(v);
    } else {
        return as<u64>(v);
    }
}

[[nodiscard]] constexpr u64 gcd_u64(u64 a, u64 b) noexcept {
    while (b != 0) {
        const u64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

} // namespace detail

template <typename A, typename B>
    requires(IsIntegral<A> && IsIntegral<B> && !IsSame<RemoveCv<A>, bool> && !IsSame<RemoveCv<B>, bool>)
[[nodiscard]] constexpr RemoveCv<decltype(A{} + B{})> gcd(A a, B b) noexcept {
    using Common = RemoveCv<decltype(A{} + B{})>;
    return static_cast<Common>(detail::gcd_u64(detail::abs_to_u64(a), detail::abs_to_u64(b)));
}

template <typename A, typename B>
    requires(IsIntegral<A> && IsIntegral<B> && !IsSame<RemoveCv<A>, bool> && !IsSame<RemoveCv<B>, bool>)
[[nodiscard]] constexpr RemoveCv<decltype(A{} + B{})> lcm(A a, B b) noexcept {
    using Common = RemoveCv<decltype(A{} + B{})>;
    const u64 ua = detail::abs_to_u64(a);
    const u64 ub = detail::abs_to_u64(b);
    if (ua == 0 || ub == 0) return Common{0};
    return static_cast<Common>((ua / detail::gcd_u64(ua, ub)) * ub);
}

} // namespace keel
