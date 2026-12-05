#pragma once

#include "keel/bits.h"
#include "keel/iter.h"
#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

namespace detail {

template <typename RingType, typename T, bool IsConst> class RingIterator {
public:
    using RingPtr = keel::Conditional<IsConst, const RingType*, RingType*>;
    using value_type = T;
    using difference_type = isize;
    using reference = keel::Conditional<IsConst, const T&, T&>;
    using pointer = keel::Conditional<IsConst, const T*, T*>;
    using RefType = reference;
    using PtrType = pointer;

    constexpr RingIterator() noexcept = default;
    constexpr RingIterator(const RingIterator&) noexcept = default;
    constexpr RingIterator& operator=(const RingIterator&) noexcept = default;
    constexpr RingIterator(RingPtr ring, usize index) noexcept : m_ring(ring), m_index(index) {}

    template <bool OtherConst>
        requires(IsConst && !OtherConst)
    constexpr RingIterator(const RingIterator<RingType, T, OtherConst>& other) noexcept
        : m_ring(other.ring_ptr()), m_index(other.logical_index()) {}

    [[nodiscard]] constexpr RingPtr ring_ptr() const noexcept { return m_ring; }
    [[nodiscard]] constexpr usize logical_index() const noexcept { return m_index; }

    [[nodiscard]] constexpr reference operator*() const noexcept { return (*m_ring)[m_index]; }
    [[nodiscard]] constexpr pointer operator->() const noexcept { return &((*m_ring)[m_index]); }
    [[nodiscard]] constexpr reference operator[](isize n) const noexcept {
        return (*m_ring)[as<usize>(as<isize>(m_index) + n)];
    }

    constexpr RingIterator& operator++() noexcept {
        ++m_index;
        return *this;
    }
    constexpr RingIterator operator++(i32) noexcept {
        RingIterator tmp = *this;
        ++m_index;
        return tmp;
    }
    constexpr RingIterator& operator--() noexcept {
        --m_index;
        return *this;
    }
    constexpr RingIterator operator--(i32) noexcept {
        RingIterator tmp = *this;
        --m_index;
        return tmp;
    }

    constexpr RingIterator& operator+=(isize n) noexcept {
        m_index = as<usize>(as<isize>(m_index) + n);
        return *this;
    }

    constexpr RingIterator& operator-=(isize n) noexcept {
        m_index = as<usize>(as<isize>(m_index) - n);
        return *this;
    }

    [[nodiscard]] constexpr RingIterator operator+(isize n) const noexcept {
        return RingIterator(m_ring, as<usize>(as<isize>(m_index) + n));
    }

    [[nodiscard]] friend constexpr RingIterator operator+(isize n, const RingIterator& it) noexcept {
        return RingIterator(it.m_ring, as<usize>(as<isize>(it.m_index) + n));
    }

    [[nodiscard]] constexpr RingIterator operator-(isize n) const noexcept {
        return RingIterator(m_ring, as<usize>(as<isize>(m_index) - n));
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr isize operator-(const RingIterator& a,
                                                   const RingIterator<RingType, T, OtherConst>& b) noexcept {
        KEEL_ASSERT(a.m_ring == b.ring_ptr());
        return as<isize>(a.m_index) - as<isize>(b.logical_index());
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator==(const RingIterator& a,
                                                   const RingIterator<RingType, T, OtherConst>& b) noexcept {
        return a.m_index == b.logical_index() && a.m_ring == b.ring_ptr();
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator!=(const RingIterator& a,
                                                   const RingIterator<RingType, T, OtherConst>& b) noexcept {
        return !(a == b);
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator<(const RingIterator& a,
                                                  const RingIterator<RingType, T, OtherConst>& b) noexcept {
        KEEL_ASSERT(a.m_ring == b.ring_ptr());
        return a.m_index < b.logical_index();
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator<=(const RingIterator& a,
                                                   const RingIterator<RingType, T, OtherConst>& b) noexcept {
        KEEL_ASSERT(a.m_ring == b.ring_ptr());
        return a.m_index <= b.logical_index();
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator>(const RingIterator& a,
                                                  const RingIterator<RingType, T, OtherConst>& b) noexcept {
        KEEL_ASSERT(a.m_ring == b.ring_ptr());
        return a.m_index > b.logical_index();
    }

    template <bool OtherConst>
    [[nodiscard]] friend constexpr bool operator>=(const RingIterator& a,
                                                   const RingIterator<RingType, T, OtherConst>& b) noexcept {
        KEEL_ASSERT(a.m_ring == b.ring_ptr());
        return a.m_index >= b.logical_index();
    }

private:
    RingPtr m_ring = nullptr;
    usize m_index = 0;
};

} // namespace detail

// Fixed-capacity inline double-ended circular buffer with zero heap allocations.
template <typename T, usize N> class FixedRing {
    static_assert(N > 0, "FixedRing capacity N must be positive");
    static_assert(IsNothrowMoveConstructible<T>, "FixedRing<T, N> requires noexcept move constructor");
    static_assert(IsNothrowDestructible<T>, "FixedRing<T, N> requires noexcept destructor");

public:
    using Iterator = detail::RingIterator<FixedRing, T, false>;
    using ConstIterator = detail::RingIterator<FixedRing, T, true>;
    using value_type = T;
    using iterator = Iterator;
    using const_iterator = ConstIterator;
    using reverse_iterator = ReverseIterator<Iterator>;
    using const_reverse_iterator = ReverseIterator<ConstIterator>;
    using size_type = usize;
    using difference_type = isize;

    FixedRing() noexcept = default;

    explicit FixedRing(ArrayRef<T> items) {
        KEEL_BOUNDS_ASSERT(items.size() <= N);
        for (usize i = 0; i < items.size(); ++i) {
            push_back(items[i]);
        }
    }

    [[nodiscard]] static FixedRing from(ArrayRef<T> items) { return FixedRing(items); }

    ~FixedRing() noexcept { clear(); }

    FixedRing(const FixedRing&) = delete;
    FixedRing& operator=(const FixedRing&) = delete;

    FixedRing(FixedRing&& other) noexcept : m_head(0), m_size(other.m_size) {
        for (usize i = 0; i < m_size; ++i) {
            T& src = other[i];
            ::new (slot_ptr(i)) T(keel::move(src));
            if constexpr (!IsTriviallyDestructible<T>) src.~T();
        }
        other.m_head = 0;
        other.m_size = 0;
    }

    FixedRing& operator=(FixedRing&& other) noexcept {
        if (this != &other) {
            clear();
            m_head = 0;
            m_size = other.m_size;
            for (usize i = 0; i < m_size; ++i) {
                T& src = other[i];
                ::new (slot_ptr(i)) T(keel::move(src));
                if constexpr (!IsTriviallyDestructible<T>) src.~T();
            }
            other.m_head = 0;
            other.m_size = 0;
        }
        return *this;
    }

    [[nodiscard]] FixedRing clone() const {
        FixedRing copy;
        for (usize i = 0; i < m_size; ++i) {
            copy.push_back(detail::clone_value_inline((*this)[i]));
        }
        return copy;
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] static constexpr usize capacity() noexcept { return N; }
    [[nodiscard]] static constexpr usize inline_capacity() noexcept { return N; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] bool full() const noexcept { return m_size == N; }

    [[nodiscard]] Iterator begin() noexcept { return Iterator(this, 0); }
    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] Iterator end() noexcept { return Iterator(this, m_size); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] ConstIterator cend() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    template <typename V> [[nodiscard]] usize find(const V& val, usize from = 0) const {
        for (usize i = from; i < m_size; ++i) {
            if ((*this)[i] == val) return i;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] usize rfind(const V& val, usize from = kInvalidIndex) const {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if ((*this)[i - 1] == val) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] bool contains(const V& val) const { return find(val) != kInvalidIndex; }

    [[nodiscard]] T& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return *slot_ptr(phys_index(i));
    }

    [[nodiscard]] const T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return *slot_ptr(phys_index(i));
    }

    [[nodiscard]] T& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return *slot_ptr(m_head);
    }

    [[nodiscard]] const T& front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return *slot_ptr(m_head);
    }

    [[nodiscard]] T& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return *slot_ptr(phys_index(m_size - 1));
    }

    [[nodiscard]] const T& back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return *slot_ptr(phys_index(m_size - 1));
    }

    void clear() noexcept {
        if constexpr (!IsTriviallyDestructible<T>) {
            for (usize i = 0; i < m_size; ++i) {
                slot_ptr(phys_index(i))->~T();
            }
        }
        m_head = 0;
        m_size = 0;
    }

    template <typename... Args> T& emplace_back(Args&&... args) {
        KEEL_BOUNDS_ASSERT(m_size < N);
        const usize tail = phys_index(m_size);
        T* slot = ::new (slot_ptr(tail)) T(keel::forward<Args>(args)...);
        ++m_size;
        return *slot;
    }

    template <typename... Args> [[nodiscard]] bool try_emplace_back(Args&&... args) {
        if (m_size >= N) return false;
        emplace_back(keel::forward<Args>(args)...);
        return true;
    }

    void push_back(const T& val) { emplace_back(val); }
    void push_back(T&& val) { emplace_back(keel::move(val)); }

    [[nodiscard]] bool try_push_back(const T& val) { return try_emplace_back(val); }
    [[nodiscard]] bool try_push_back(T&& val) { return try_emplace_back(keel::move(val)); }

    // Appends to the back, overwriting the oldest (front) element when full.
    void push_back_overwrite(T val) {
        if (m_size == N) {
            pop_front();
        }
        emplace_back(keel::move(val));
    }

    template <typename... Args> T& emplace_front(Args&&... args) {
        KEEL_BOUNDS_ASSERT(m_size < N);
        const usize new_head = step_back(m_head);
        T* slot = ::new (slot_ptr(new_head)) T(keel::forward<Args>(args)...);
        m_head = new_head;
        ++m_size;
        return *slot;
    }

    template <typename... Args> [[nodiscard]] bool try_emplace_front(Args&&... args) {
        if (m_size >= N) return false;
        emplace_front(keel::forward<Args>(args)...);
        return true;
    }

    void push_front(const T& val) { emplace_front(val); }
    void push_front(T&& val) { emplace_front(keel::move(val)); }

    [[nodiscard]] bool try_push_front(const T& val) { return try_emplace_front(val); }
    [[nodiscard]] bool try_push_front(T&& val) { return try_emplace_front(keel::move(val)); }

    // Prepends to the front, overwriting the oldest (back) element when full.
    void push_front_overwrite(T val) {
        if (m_size == N) {
            pop_back();
        }
        emplace_front(keel::move(val));
    }

    void pop_front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        if constexpr (!IsTriviallyDestructible<T>) {
            slot_ptr(m_head)->~T();
        }
        m_head = step_forward(m_head);
        --m_size;
        if (m_size == 0) m_head = 0;
    }

    void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        if constexpr (!IsTriviallyDestructible<T>) {
            slot_ptr(phys_index(m_size))->~T();
        }
        if (m_size == 0) m_head = 0;
    }

    [[nodiscard]] bool try_pop_front(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(*slot_ptr(m_head));
        pop_front();
        return true;
    }

    [[nodiscard]] bool try_pop_back(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(*slot_ptr(phys_index(m_size - 1)));
        pop_back();
        return true;
    }

private:
    static constexpr bool kPow2 = is_power_of_two(as<u64>(N));

    [[nodiscard]] constexpr usize phys_index(usize logical) const noexcept {
        if constexpr (kPow2) {
            return (m_head + logical) & (N - 1);
        } else {
            const usize idx = m_head + logical;
            return (idx >= N) ? (idx - N) : idx;
        }
    }

    [[nodiscard]] static constexpr usize step_forward(usize idx) noexcept {
        if constexpr (kPow2) {
            return (idx + 1) & (N - 1);
        } else {
            return (idx + 1 == N) ? 0 : (idx + 1);
        }
    }

    [[nodiscard]] static constexpr usize step_back(usize idx) noexcept {
        if constexpr (kPow2) {
            return (idx - 1) & (N - 1);
        } else {
            return (idx == 0) ? (N - 1) : (idx - 1);
        }
    }

    [[nodiscard]] T* slot_ptr(usize phys) noexcept { return reinterpret_cast<T*>(m_storage) + phys; }
    [[nodiscard]] const T* slot_ptr(usize phys) const noexcept { return reinterpret_cast<const T*>(m_storage) + phys; }

    usize m_head = 0;
    usize m_size = 0;
    alignas(T) u8 m_storage[N * sizeof(T)];
};

// Small-buffer optimized double-ended circular buffer: stores up to N elements inline,
// and spills to Allocator when size > N. Never stores a self-referential pointer (`m_heap == nullptr` when inline).
template <typename T, usize N> class SmallRing {
    static_assert(N > 0, "SmallRing inline capacity N must be positive");
    static_assert(IsNothrowMoveConstructible<T>, "SmallRing<T, N> requires noexcept move constructor");
    static_assert(IsNothrowDestructible<T>, "SmallRing<T, N> requires noexcept destructor");

public:
    using Iterator = detail::RingIterator<SmallRing, T, false>;
    using ConstIterator = detail::RingIterator<SmallRing, T, true>;
    using value_type = T;
    using iterator = Iterator;
    using const_iterator = ConstIterator;
    using reverse_iterator = ReverseIterator<Iterator>;
    using const_reverse_iterator = ReverseIterator<ConstIterator>;
    using size_type = usize;
    using difference_type = isize;

    SmallRing() noexcept : m_heap(nullptr), m_head(0), m_size(0), m_cap(N), m_alloc(default_allocator()) {} //-V730

    explicit SmallRing(Allocator* alloc) noexcept //-V730
        : m_heap(nullptr), m_head(0), m_size(0), m_cap(N), m_alloc(alloc ? alloc : default_allocator()) {}

    explicit SmallRing(ArrayRef<T> items, Allocator* alloc = nullptr) : SmallRing(alloc) {
        reserve(items.size());
        for (usize i = 0; i < items.size(); ++i) {
            push_back(items[i]);
        }
    }

    [[nodiscard]] static SmallRing with_capacity(usize cap, Allocator* alloc = nullptr) {
        SmallRing rb(alloc);
        rb.reserve(cap);
        return rb;
    }

    [[nodiscard]] static SmallRing from(ArrayRef<T> items, Allocator* alloc = nullptr) {
        return SmallRing(items, alloc);
    }

    ~SmallRing() noexcept {
        clear();
        if (m_heap) {
            m_alloc->free_array(m_heap, m_cap);
        }
    }

    SmallRing(const SmallRing&) = delete;
    SmallRing& operator=(const SmallRing&) = delete;

    SmallRing(SmallRing&& other) noexcept //-V730
        : m_heap(nullptr), m_head(0), m_size(0), m_cap(N), m_alloc(other.m_alloc) {
        move_from(other);
    }

    SmallRing& operator=(SmallRing&& other) noexcept {
        if (this != &other) {
            clear();
            if (m_heap) {
                m_alloc->free_array(m_heap, m_cap);
                m_heap = nullptr;
                m_cap = N;
            }
            m_alloc = other.m_alloc;
            move_from(other);
        }
        return *this;
    }

    [[nodiscard]] SmallRing clone(Allocator* alloc = nullptr) const {
        Allocator* dst_alloc = alloc ? alloc : m_alloc;
        SmallRing copy(dst_alloc);
        copy.reserve(m_size);
        for (usize i = 0; i < m_size; ++i) {
            copy.push_back(detail::clone_value((*this)[i], dst_alloc));
        }
        return copy;
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] static constexpr usize inline_capacity() noexcept { return N; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] bool is_inline() const noexcept { return m_heap == nullptr; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] Iterator begin() noexcept { return Iterator(this, 0); }
    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] Iterator end() noexcept { return Iterator(this, m_size); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] ConstIterator cend() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    template <typename V> [[nodiscard]] usize find(const V& val, usize from = 0) const {
        for (usize i = from; i < m_size; ++i) {
            if ((*this)[i] == val) return i;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] usize rfind(const V& val, usize from = kInvalidIndex) const {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if ((*this)[i - 1] == val) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] bool contains(const V& val) const { return find(val) != kInvalidIndex; }

    [[nodiscard]] T& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return buf_ptr()[phys_index(i)];
    }

    [[nodiscard]] const T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return buf_ptr()[phys_index(i)];
    }

    [[nodiscard]] T& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return buf_ptr()[m_head];
    }

    [[nodiscard]] const T& front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return buf_ptr()[m_head];
    }

    [[nodiscard]] T& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return buf_ptr()[phys_index(m_size - 1)];
    }

    [[nodiscard]] const T& back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return buf_ptr()[phys_index(m_size - 1)];
    }

    void clear() noexcept {
        if constexpr (!IsTriviallyDestructible<T>) {
            T* cur = buf_ptr();
            for (usize i = 0; i < m_size; ++i) {
                cur[phys_index(i)].~T();
            }
        }
        m_head = 0;
        m_size = 0;
    }

    void reserve(usize min_cap) {
        if (min_cap <= m_cap) return;
        const usize pow2 = as<usize>(bit_ceil(as<u64>(min_cap < 8 ? 8 : min_cap)));
        reallocate(pow2);
    }

    void shrink_to_fit() {
        if (is_inline()) return;
        if (m_size <= N) {
            T* dst = inline_ptr();
            for (usize i = 0; i < m_size; ++i) {
                const usize old_idx = phys_index(i);
                ::new (dst + i) T(keel::move(m_heap[old_idx]));
                if constexpr (!IsTriviallyDestructible<T>) {
                    m_heap[old_idx].~T();
                }
            }
            m_alloc->free_array(m_heap, m_cap);
            m_heap = nullptr;
            m_head = 0;
            m_cap = N;
        } else {
            const usize target_cap = as<usize>(bit_ceil(as<u64>(m_size < 8 ? 8 : m_size)));
            if (target_cap < m_cap) {
                reallocate(target_cap);
            }
        }
    }

    template <typename... Args> T& emplace_back(Args&&... args) {
        if (m_size < m_cap) [[likely]] {
            const usize tail = phys_index(m_size);
            T* slot = ::new (buf_ptr() + tail) T(keel::forward<Args>(args)...);
            ++m_size;
            return *slot;
        }
        return emplace_back_slow(keel::forward<Args>(args)...);
    }

    void push_back(const T& val) { emplace_back(val); }
    void push_back(T&& val) { emplace_back(keel::move(val)); }

    template <typename... Args> T& emplace_front(Args&&... args) {
        if (m_size < m_cap) [[likely]] {
            const usize new_head = (m_head == 0) ? (m_cap - 1) : (m_head - 1);
            T* slot = ::new (buf_ptr() + new_head) T(keel::forward<Args>(args)...);
            m_head = new_head;
            ++m_size;
            return *slot;
        }
        return emplace_front_slow(keel::forward<Args>(args)...);
    }

    void push_front(const T& val) { emplace_front(val); }
    void push_front(T&& val) { emplace_front(keel::move(val)); }

    void pop_front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        if constexpr (!IsTriviallyDestructible<T>) {
            buf_ptr()[m_head].~T();
        }
        m_head = (m_head + 1 == m_cap) ? 0 : (m_head + 1);
        --m_size;
        if (m_size == 0) m_head = 0;
    }

    void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        if constexpr (!IsTriviallyDestructible<T>) {
            buf_ptr()[phys_index(m_size)].~T();
        }
        if (m_size == 0) m_head = 0;
    }

    [[nodiscard]] bool try_pop_front(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(buf_ptr()[m_head]);
        pop_front();
        return true;
    }

    [[nodiscard]] bool try_pop_back(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(buf_ptr()[phys_index(m_size - 1)]);
        pop_back();
        return true;
    }

private:
    [[nodiscard]] T* inline_ptr() noexcept { return reinterpret_cast<T*>(m_inline_storage); }
    [[nodiscard]] const T* inline_ptr() const noexcept { return reinterpret_cast<const T*>(m_inline_storage); }
    [[nodiscard]] T* buf_ptr() noexcept { return m_heap ? m_heap : inline_ptr(); }
    [[nodiscard]] const T* buf_ptr() const noexcept { return m_heap ? m_heap : inline_ptr(); }

    [[nodiscard]] constexpr usize phys_index(usize logical) const noexcept {
        const usize idx = m_head + logical;
        return (idx >= m_cap) ? (idx - m_cap) : idx;
    }

    void move_from(SmallRing& other) noexcept {
        if (other.is_inline()) {
            m_heap = nullptr;
            m_cap = N;
            m_head = 0;
            m_size = other.m_size;
            T* dst = inline_ptr();
            for (usize i = 0; i < m_size; ++i) {
                T& src = other[i];
                ::new (dst + i) T(keel::move(src));
                if constexpr (!IsTriviallyDestructible<T>) src.~T();
            }
            other.m_head = 0;
            other.m_size = 0;
        } else {
            m_heap = other.m_heap;
            m_head = other.m_head;
            m_size = other.m_size;
            m_cap = other.m_cap;
            other.m_heap = nullptr;
            other.m_head = 0;
            other.m_size = 0;
            other.m_cap = N;
        }
    }

    template <typename... Args> T& emplace_back_slow(Args&&... args) {
        const usize min_next = keel::max<usize>(m_cap * 2, 8);
        const usize new_cap = as<usize>(bit_ceil(as<u64>(min_next)));
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        T* slot = ::new (new_data + m_size) T(keel::forward<Args>(args)...);
        T* cur = buf_ptr();
        for (usize i = 0; i < m_size; ++i) {
            const usize old_idx = phys_index(i);
            ::new (new_data + i) T(keel::move(cur[old_idx]));
            if constexpr (!IsTriviallyDestructible<T>) {
                cur[old_idx].~T();
            }
        }
        if (m_heap) {
            m_alloc->free_array(m_heap, m_cap);
        }
        m_heap = new_data;
        m_head = 0;
        m_cap = new_cap;
        ++m_size;
        return *slot;
    }

    template <typename... Args> T& emplace_front_slow(Args&&... args) {
        const usize min_next = keel::max<usize>(m_cap * 2, 8);
        const usize new_cap = as<usize>(bit_ceil(as<u64>(min_next)));
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        T* slot = ::new (new_data) T(keel::forward<Args>(args)...);
        T* cur = buf_ptr();
        for (usize i = 0; i < m_size; ++i) {
            const usize old_idx = phys_index(i);
            ::new (new_data + i + 1) T(keel::move(cur[old_idx]));
            if constexpr (!IsTriviallyDestructible<T>) {
                cur[old_idx].~T();
            }
        }
        if (m_heap) {
            m_alloc->free_array(m_heap, m_cap);
        }
        m_heap = new_data;
        m_head = 0;
        m_cap = new_cap;
        ++m_size;
        return *slot;
    }

    void reallocate(usize new_cap) {
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        T* cur = buf_ptr();
        for (usize i = 0; i < m_size; ++i) {
            const usize old_idx = phys_index(i);
            ::new (new_data + i) T(keel::move(cur[old_idx]));
            if constexpr (!IsTriviallyDestructible<T>) {
                cur[old_idx].~T();
            }
        }
        if (m_heap) {
            m_alloc->free_array(m_heap, m_cap);
        }
        m_heap = new_data;
        m_head = 0;
        m_cap = new_cap;
    }

    T* m_heap = nullptr;
    usize m_head = 0;
    usize m_size = 0;
    usize m_cap = N;
    Allocator* m_alloc = nullptr;
    alignas(T) u8 m_inline_storage[N * sizeof(T)];
};

// Move-only double-ended circular buffer (Deque / FIFO queue) backed by a power-of-two allocation.
// Provides O(1) amortized push_front, push_back, pop_front, pop_back, and O(1) indexed access.
template <typename T> class Ring {
    static_assert(IsNothrowMoveConstructible<T>, "Ring<T> requires noexcept move constructor");
    static_assert(IsNothrowDestructible<T>, "Ring<T> requires noexcept destructor");

public:
    using Iterator = detail::RingIterator<Ring, T, false>;
    using ConstIterator = detail::RingIterator<Ring, T, true>;
    using value_type = T;
    using iterator = Iterator;
    using const_iterator = ConstIterator;
    using reverse_iterator = ReverseIterator<Iterator>;
    using const_reverse_iterator = ReverseIterator<ConstIterator>;
    using size_type = usize;
    using difference_type = isize;

    Ring() noexcept : m_alloc(default_allocator()) {}

    explicit Ring(Allocator* alloc) noexcept : m_alloc(alloc ? alloc : default_allocator()) {}

    explicit Ring(ArrayRef<T> items, Allocator* alloc = nullptr) : Ring(alloc) {
        reserve(items.size());
        for (usize i = 0; i < items.size(); ++i) {
            push_back(items[i]);
        }
    }

    [[nodiscard]] static Ring with_capacity(usize cap, Allocator* alloc = nullptr) {
        Ring rb(alloc);
        rb.reserve(cap);
        return rb;
    }

    [[nodiscard]] static Ring from(ArrayRef<T> items, Allocator* alloc = nullptr) { return Ring(items, alloc); }

    ~Ring() noexcept { reset(); }

    Ring(const Ring&) = delete;
    Ring& operator=(const Ring&) = delete;

    Ring(Ring&& other) noexcept
        : m_data(other.m_data),
          m_head(other.m_head),
          m_size(other.m_size),
          m_cap(other.m_cap),
          m_alloc(other.m_alloc) {
        other.m_data = nullptr;
        other.m_head = 0;
        other.m_size = 0;
        other.m_cap = 0;
    }

    Ring& operator=(Ring&& other) noexcept {
        if (this != &other) {
            reset();
            m_data = other.m_data;
            m_head = other.m_head;
            m_size = other.m_size;
            m_cap = other.m_cap;
            m_alloc = other.m_alloc;
            other.m_data = nullptr;
            other.m_head = 0;
            other.m_size = 0;
            other.m_cap = 0;
        }
        return *this;
    }

    [[nodiscard]] Ring clone(Allocator* alloc = nullptr) const {
        Allocator* dst_alloc = alloc ? alloc : m_alloc;
        Ring copy(dst_alloc);
        if (m_size > 0) {
            copy.reserve(m_size);
            for (usize i = 0; i < m_size; ++i) {
                copy.push_back(detail::clone_value((*this)[i], dst_alloc));
            }
        }
        return copy;
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] Iterator begin() noexcept { return Iterator(this, 0); }
    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return ConstIterator(this, 0); }
    [[nodiscard]] Iterator end() noexcept { return Iterator(this, m_size); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] ConstIterator cend() const noexcept { return ConstIterator(this, m_size); }
    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    template <typename V> [[nodiscard]] usize find(const V& val, usize from = 0) const {
        for (usize i = from; i < m_size; ++i) {
            if ((*this)[i] == val) return i;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] usize rfind(const V& val, usize from = kInvalidIndex) const {
        if (m_size == 0) return kInvalidIndex;
        const usize search_len = (from >= m_size - 1) ? m_size : (from + 1);
        for (usize i = search_len; i > 0; --i) {
            if ((*this)[i - 1] == val) return i - 1;
        }
        return kInvalidIndex;
    }

    template <typename V> [[nodiscard]] bool contains(const V& val) const { return find(val) != kInvalidIndex; }

    [[nodiscard]] T& operator[](usize i) noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[phys_index(i)];
    }

    [[nodiscard]] const T& operator[](usize i) const noexcept {
        KEEL_BOUNDS_ASSERT(i < m_size);
        return m_data[phys_index(i)];
    }

    [[nodiscard]] T& front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_head];
    }

    [[nodiscard]] const T& front() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[m_head];
    }

    [[nodiscard]] T& back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[phys_index(m_size - 1)];
    }

    [[nodiscard]] const T& back() const noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        return m_data[phys_index(m_size - 1)];
    }

    void clear() noexcept {
        if constexpr (!IsTriviallyDestructible<T>) {
            for (usize i = 0; i < m_size; ++i) {
                m_data[phys_index(i)].~T();
            }
        }
        m_head = 0;
        m_size = 0;
    }

    void reset() noexcept {
        clear();
        if (m_data) {
            m_alloc->free_array(m_data, m_cap);
            m_data = nullptr;
            m_cap = 0;
        }
    }

    void reserve(usize min_cap) {
        if (min_cap <= m_cap) return;
        const usize pow2 = as<usize>(bit_ceil(as<u64>(min_cap < 8 ? 8 : min_cap)));
        reallocate(pow2);
    }

    void shrink_to_fit() {
        if (!m_data) return;
        if (m_size == 0) {
            m_alloc->free_array(m_data, m_cap);
            m_data = nullptr;
            m_head = 0;
            m_cap = 0;
            return;
        }
        const usize target_cap = as<usize>(bit_ceil(as<u64>(m_size < 8 ? 8 : m_size)));
        if (target_cap < m_cap) {
            reallocate(target_cap);
        }
    }

    template <typename... Args> T& emplace_back(Args&&... args) {
        if (m_size < m_cap) [[likely]] {
            const usize tail = phys_index(m_size);
            T* slot = ::new (m_data + tail) T(keel::forward<Args>(args)...);
            ++m_size;
            return *slot;
        }
        return emplace_back_slow(keel::forward<Args>(args)...);
    }

    void push_back(const T& val) { emplace_back(val); }
    void push_back(T&& val) { emplace_back(keel::move(val)); }

    template <typename... Args> T& emplace_front(Args&&... args) {
        if (m_size < m_cap) [[likely]] {
            const usize new_head = (m_head - 1) & (m_cap - 1);
            T* slot = ::new (m_data + new_head) T(keel::forward<Args>(args)...);
            m_head = new_head;
            ++m_size;
            return *slot;
        }
        return emplace_front_slow(keel::forward<Args>(args)...);
    }

    void push_front(const T& val) { emplace_front(val); }
    void push_front(T&& val) { emplace_front(keel::move(val)); }

    void pop_front() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        if constexpr (!IsTriviallyDestructible<T>) {
            m_data[m_head].~T();
        }
        m_head = (m_head + 1) & (m_cap - 1);
        --m_size;
        if (m_size == 0) {
            m_head = 0;
        }
    }

    void pop_back() noexcept {
        KEEL_BOUNDS_ASSERT(m_size > 0);
        --m_size;
        if constexpr (!IsTriviallyDestructible<T>) {
            m_data[phys_index(m_size)].~T();
        }
        if (m_size == 0) {
            m_head = 0;
        }
    }

    [[nodiscard]] bool try_pop_front(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(m_data[m_head]);
        pop_front();
        return true;
    }

    [[nodiscard]] bool try_pop_back(T& out) noexcept {
        if (m_size == 0) return false;
        out = keel::move(m_data[phys_index(m_size - 1)]);
        pop_back();
        return true;
    }

private:
    [[nodiscard]] constexpr usize phys_index(usize logical) const noexcept {
        return (m_head + logical) & (m_cap - 1);
    }

    template <typename... Args> T& emplace_back_slow(Args&&... args) {
        const usize new_cap = (m_cap == 0) ? 8 : (m_cap * 2);
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        T* slot = ::new (new_data + m_size) T(keel::forward<Args>(args)...);
        if (m_data) {
            for (usize i = 0; i < m_size; ++i) {
                const usize old_idx = phys_index(i);
                ::new (new_data + i) T(keel::move(m_data[old_idx]));
                if constexpr (!IsTriviallyDestructible<T>) {
                    m_data[old_idx].~T();
                }
            }
            m_alloc->free_array(m_data, m_cap);
        }
        m_data = new_data;
        m_head = 0;
        m_cap = new_cap;
        ++m_size;
        return *slot;
    }

    template <typename... Args> T& emplace_front_slow(Args&&... args) {
        const usize new_cap = (m_cap == 0) ? 8 : (m_cap * 2);
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        T* slot = ::new (new_data) T(keel::forward<Args>(args)...);
        if (m_data) {
            for (usize i = 0; i < m_size; ++i) {
                const usize old_idx = phys_index(i);
                ::new (new_data + i + 1) T(keel::move(m_data[old_idx]));
                if constexpr (!IsTriviallyDestructible<T>) {
                    m_data[old_idx].~T();
                }
            }
            m_alloc->free_array(m_data, m_cap);
        }
        m_data = new_data;
        m_head = 0;
        m_cap = new_cap;
        ++m_size;
        return *slot;
    }

    void reallocate(usize new_cap) {
        T* new_data = m_alloc->alloc_array<T>(new_cap);
        if (m_data) {
            for (usize i = 0; i < m_size; ++i) {
                const usize old_idx = phys_index(i);
                ::new (new_data + i) T(keel::move(m_data[old_idx]));
                if constexpr (!IsTriviallyDestructible<T>) {
                    m_data[old_idx].~T();
                }
            }
            m_alloc->free_array(m_data, m_cap);
        }
        m_data = new_data;
        m_head = 0;
        m_cap = new_cap;
    }

    T* m_data = nullptr;
    usize m_head = 0;
    usize m_size = 0;
    usize m_cap = 0;
    Allocator* m_alloc = nullptr;
};

template <typename T> using Deque = Ring<T>;

template <typename H, typename T, usize N>
    requires Hashable<T, H>
constexpr void keel_hash(H& h, const FixedRing<T, N>& r) noexcept {
    h.add_int(r.size());
    for (usize i = 0; i < r.size(); ++i) {
        h.add(r[i]);
    }
}

template <typename H, typename T, usize N>
    requires Hashable<T, H>
void keel_hash(H& h, const SmallRing<T, N>& r) noexcept {
    h.add_int(r.size());
    for (usize i = 0; i < r.size(); ++i) {
        h.add(r[i]);
    }
}

template <typename H, typename T>
    requires Hashable<T, H>
void keel_hash(H& h, const Ring<T>& r) noexcept {
    h.add_int(r.size());
    for (usize i = 0; i < r.size(); ++i) {
        h.add(r[i]);
    }
}

} // namespace keel
