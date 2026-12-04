#pragma once

#include "keel/bits.h"
#include "keel/iter.h"
#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

template <typename V> struct InsertResult {
    V* value = nullptr;
    bool inserted = false;
};

// Open-addressed hash map with flat control-byte metadata and separate flat key/value arrays.
// Pointers to keys/values may be invalidated on insert/rehash.
template <typename K, typename V, typename HashFn = Hash<K>, typename EqualFn = Equal<K>> class HashMap {
    static_assert(IsNothrowMoveConstructible<K> && IsNothrowDestructible<K>,
                  "HashMap key type K requires noexcept move and destructor");
    static_assert(IsNothrowMoveConstructible<V> && IsNothrowDestructible<V>,
                  "HashMap value type V requires noexcept move and destructor");

    static constexpr u8 kCtrlEmpty = 0x00;
    static constexpr u8 kCtrlDeleted = 0x01;

    [[nodiscard]] static constexpr u8 make_tag(u64 h) noexcept { return as<u8>(0x80u | (h >> 57)); }
    [[nodiscard]] static constexpr bool is_occupied(u8 ctrl) noexcept { return (ctrl & 0x80u) != 0; }

public:
    struct Entry {
        const K& key;
        V& value;
    };

    struct ConstEntry {
        const K& key;
        const V& value;
    };

    class ConstIterator;

    class Iterator {
        friend class HashMap;
        friend class ConstIterator;

    public:
        using value_type = Entry;
        using difference_type = isize;
        using reference = Entry;
        using pointer = ArrowProxy<Entry>;

        constexpr Iterator() noexcept = default;
        constexpr Iterator(const u8* ctrl, const K* keys, V* vals, usize idx, usize cap) noexcept
            : m_ctrl(ctrl), m_keys(keys), m_vals(vals), m_idx(idx), m_cap(cap) {
            advance_to_occupied();
        }

        [[nodiscard]] constexpr Entry operator*() const noexcept { return Entry{m_keys[m_idx], m_vals[m_idx]}; }
        [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{**this}; }

        constexpr Iterator& operator++() noexcept {
            ++m_idx;
            advance_to_occupied();
            return *this;
        }

        constexpr Iterator operator++(i32) noexcept {
            Iterator tmp = *this;
            ++(*this);
            return tmp;
        }

        [[nodiscard]] constexpr bool operator==(const Iterator& other) const noexcept { return m_idx == other.m_idx; }
        [[nodiscard]] constexpr bool operator!=(const Iterator& other) const noexcept { return m_idx != other.m_idx; }

    private:
        constexpr void advance_to_occupied() noexcept {
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) {
                ++m_idx;
            }
        }

        const u8* m_ctrl = nullptr;
        const K* m_keys = nullptr;
        V* m_vals = nullptr;
        usize m_idx = 0;
        usize m_cap = 0;
    };

    class ConstIterator {
        friend class HashMap;

    public:
        using value_type = ConstEntry;
        using difference_type = isize;
        using reference = ConstEntry;
        using pointer = ArrowProxy<ConstEntry>;

        constexpr ConstIterator() noexcept = default;
        constexpr ConstIterator(const u8* ctrl, const K* keys, const V* vals, usize idx, usize cap) noexcept
            : m_ctrl(ctrl), m_keys(keys), m_vals(vals), m_idx(idx), m_cap(cap) {
            advance_to_occupied();
        }

        constexpr ConstIterator(const Iterator& it) noexcept
            : m_ctrl(it.m_ctrl), m_keys(it.m_keys), m_vals(it.m_vals), m_idx(it.m_idx), m_cap(it.m_cap) {}

        [[nodiscard]] constexpr ConstEntry operator*() const noexcept {
            return ConstEntry{m_keys[m_idx], m_vals[m_idx]};
        }
        [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{**this}; }

        constexpr ConstIterator& operator++() noexcept {
            ++m_idx;
            advance_to_occupied();
            return *this;
        }

        constexpr ConstIterator operator++(i32) noexcept {
            ConstIterator tmp = *this;
            ++(*this);
            return tmp;
        }

        [[nodiscard]] constexpr bool operator==(const ConstIterator& other) const noexcept {
            return m_idx == other.m_idx;
        }
        [[nodiscard]] constexpr bool operator!=(const ConstIterator& other) const noexcept {
            return m_idx != other.m_idx;
        }
        [[nodiscard]] friend constexpr bool operator==(const Iterator& a, const ConstIterator& b) noexcept {
            return a.m_idx == b.m_idx;
        }
        [[nodiscard]] friend constexpr bool operator!=(const Iterator& a, const ConstIterator& b) noexcept {
            return a.m_idx != b.m_idx;
        }

    private:
        constexpr void advance_to_occupied() noexcept {
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) {
                ++m_idx;
            }
        }

        const u8* m_ctrl = nullptr;
        const K* m_keys = nullptr;
        const V* m_vals = nullptr;
        usize m_idx = 0;
        usize m_cap = 0;
    };

    class KeyIterator {
    public:
        using value_type = K;
        using difference_type = isize;
        using reference = const K&;
        using pointer = const K*;

        constexpr KeyIterator() noexcept = default;
        constexpr KeyIterator(const u8* ctrl, const K* keys, usize idx, usize cap) noexcept
            : m_ctrl(ctrl), m_keys(keys), m_idx(idx), m_cap(cap) {
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) ++m_idx;
        }

        [[nodiscard]] constexpr const K& operator*() const noexcept { return m_keys[m_idx]; }
        [[nodiscard]] constexpr const K* operator->() const noexcept { return &m_keys[m_idx]; }

        constexpr KeyIterator& operator++() noexcept {
            ++m_idx;
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) ++m_idx;
            return *this;
        }

        constexpr KeyIterator operator++(i32) noexcept {
            KeyIterator tmp = *this;
            ++(*this);
            return tmp;
        }

        [[nodiscard]] constexpr bool operator==(const KeyIterator& other) const noexcept {
            return m_idx == other.m_idx;
        }
        [[nodiscard]] constexpr bool operator!=(const KeyIterator& other) const noexcept {
            return m_idx != other.m_idx;
        }

    private:
        const u8* m_ctrl = nullptr;
        const K* m_keys = nullptr;
        usize m_idx = 0;
        usize m_cap = 0;
    };

    template <bool IsConstVal> class ValueIterator {
    public:
        using ValPtr = Conditional<IsConstVal, const V*, V*>;
        using value_type = V;
        using difference_type = isize;
        using reference = Conditional<IsConstVal, const V&, V&>;
        using pointer = ValPtr;

        constexpr ValueIterator() noexcept = default;
        constexpr ValueIterator(const u8* ctrl, ValPtr vals, usize idx, usize cap) noexcept
            : m_ctrl(ctrl), m_vals(vals), m_idx(idx), m_cap(cap) {
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) ++m_idx;
        }

        template <bool OtherConst>
            requires(IsConstVal && !OtherConst)
        constexpr ValueIterator(const ValueIterator<OtherConst>& other) noexcept
            : m_ctrl(other.ctrl_ptr()), m_vals(other.vals_ptr()), m_idx(other.slot_index()), m_cap(other.cap()) {}

        [[nodiscard]] constexpr const u8* ctrl_ptr() const noexcept { return m_ctrl; }
        [[nodiscard]] constexpr ValPtr vals_ptr() const noexcept { return m_vals; }
        [[nodiscard]] constexpr usize slot_index() const noexcept { return m_idx; }
        [[nodiscard]] constexpr usize cap() const noexcept { return m_cap; }

        [[nodiscard]] constexpr reference operator*() const noexcept { return m_vals[m_idx]; }
        [[nodiscard]] constexpr pointer operator->() const noexcept { return &m_vals[m_idx]; }

        constexpr ValueIterator& operator++() noexcept {
            ++m_idx;
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) ++m_idx;
            return *this;
        }

        constexpr ValueIterator operator++(i32) noexcept {
            ValueIterator tmp = *this;
            ++(*this);
            return tmp;
        }

        template <bool OtherConst>
        [[nodiscard]] friend constexpr bool operator==(const ValueIterator& a,
                                                       const ValueIterator<OtherConst>& b) noexcept {
            return a.m_idx == b.slot_index();
        }
        template <bool OtherConst>
        [[nodiscard]] friend constexpr bool operator!=(const ValueIterator& a,
                                                       const ValueIterator<OtherConst>& b) noexcept {
            return a.m_idx != b.slot_index();
        }

    private:
        const u8* m_ctrl = nullptr;
        ValPtr m_vals = nullptr;
        usize m_idx = 0;
        usize m_cap = 0;
    };

    class KeyView {
    public:
        using value_type = K;
        using iterator = KeyIterator;
        using const_iterator = KeyIterator;

        constexpr KeyView(const u8* ctrl, const K* keys, usize cap) noexcept
            : m_ctrl(ctrl), m_keys(keys), m_cap(cap) {}

        [[nodiscard]] constexpr KeyIterator begin() const noexcept { return KeyIterator(m_ctrl, m_keys, 0, m_cap); }
        [[nodiscard]] constexpr KeyIterator end() const noexcept { return KeyIterator(m_ctrl, m_keys, m_cap, m_cap); }
        [[nodiscard]] constexpr KeyIterator cbegin() const noexcept { return begin(); }
        [[nodiscard]] constexpr KeyIterator cend() const noexcept { return end(); }

    private:
        const u8* m_ctrl = nullptr;
        const K* m_keys = nullptr;
        usize m_cap = 0;
    };

    template <bool IsConstVal> class ValueView {
    public:
        using ValPtr = Conditional<IsConstVal, const V*, V*>;
        using value_type = V;
        using iterator = ValueIterator<IsConstVal>;
        using const_iterator = ValueIterator<true>;

        constexpr ValueView(const u8* ctrl, ValPtr vals, usize cap) noexcept
            : m_ctrl(ctrl), m_vals(vals), m_cap(cap) {}

        [[nodiscard]] constexpr iterator begin() const noexcept { return iterator(m_ctrl, m_vals, 0, m_cap); }
        [[nodiscard]] constexpr iterator end() const noexcept { return iterator(m_ctrl, m_vals, m_cap, m_cap); }
        [[nodiscard]] constexpr const_iterator cbegin() const noexcept {
            return const_iterator(m_ctrl, m_vals, 0, m_cap);
        }
        [[nodiscard]] constexpr const_iterator cend() const noexcept {
            return const_iterator(m_ctrl, m_vals, m_cap, m_cap);
        }

    private:
        const u8* m_ctrl = nullptr;
        ValPtr m_vals = nullptr;
        usize m_cap = 0;
    };

    using value_type = Entry;
    using iterator = Iterator;
    using const_iterator = ConstIterator;
    using size_type = usize;
    using difference_type = isize;

    HashMap() noexcept : m_alloc(default_allocator()) {}
    explicit HashMap(Allocator* alloc) noexcept : m_alloc(alloc ? alloc : default_allocator()) {}

    ~HashMap() noexcept {
        destroy_elements();
        free_tables();
    }

    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    HashMap(HashMap&& other) noexcept
        : m_ctrl(other.m_ctrl), m_keys(other.m_keys), m_vals(other.m_vals), m_size(other.m_size), m_cap(other.m_cap),
          m_tombstones(other.m_tombstones), m_alloc(other.m_alloc) {
        other.m_ctrl = nullptr;
        other.m_keys = nullptr;
        other.m_vals = nullptr;
        other.m_size = 0;
        other.m_cap = 0;
        other.m_tombstones = 0;
    }

    HashMap& operator=(HashMap&& other) noexcept {
        if (this != &other) {
            destroy_elements();
            free_tables();
            m_ctrl = other.m_ctrl;
            m_keys = other.m_keys;
            m_vals = other.m_vals;
            m_size = other.m_size;
            m_cap = other.m_cap;
            m_tombstones = other.m_tombstones;
            m_alloc = other.m_alloc;
            other.m_ctrl = nullptr;
            other.m_keys = nullptr;
            other.m_vals = nullptr;
            other.m_size = 0;
            other.m_cap = 0;
            other.m_tombstones = 0;
        }
        return *this;
    }

    [[nodiscard]] HashMap clone(Allocator* alloc = nullptr) const {
        Allocator* dst_alloc = alloc ? alloc : m_alloc;
        auto clone_item = [dst_alloc]<typename T>(const T& item) {
            if constexpr (requires { item.clone(dst_alloc); }) {
                return item.clone(dst_alloc);
            } else if constexpr (requires { item.clone(); }) {
                return item.clone();
            } else {
                return item;
            }
        };
        HashMap copy(dst_alloc);
        copy.reserve(m_size);
        for (usize i = 0; i < m_cap; ++i) {
            if (is_occupied(m_ctrl[i])) {
                copy.put(clone_item(m_keys[i]), clone_item(m_vals[i]));
            }
        }
        return copy;
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] Iterator begin() noexcept { return Iterator(m_ctrl, m_keys, m_vals, 0, m_cap); }
    [[nodiscard]] Iterator end() noexcept { return Iterator(m_ctrl, m_keys, m_vals, m_cap, m_cap); }
    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(m_ctrl, m_keys, m_vals, 0, m_cap); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(m_ctrl, m_keys, m_vals, m_cap, m_cap); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return ConstIterator(m_ctrl, m_keys, m_vals, 0, m_cap); }
    [[nodiscard]] ConstIterator cend() const noexcept { return ConstIterator(m_ctrl, m_keys, m_vals, m_cap, m_cap); }

    [[nodiscard]] KeyView keys() const noexcept KEEL_LIFETIMEBOUND { return KeyView(m_ctrl, m_keys, m_cap); }
    [[nodiscard]] ValueView<false> values() noexcept KEEL_LIFETIMEBOUND { return ValueView<false>(m_ctrl, m_vals, m_cap); }
    [[nodiscard]] ValueView<true> values() const noexcept KEEL_LIFETIMEBOUND {
        return ValueView<true>(m_ctrl, m_vals, m_cap);
    }

    void clear() noexcept {
        destroy_elements();
        if (m_ctrl) {
            mem_zero(m_ctrl, m_cap);
        }
        m_size = 0;
        m_tombstones = 0;
    }

    void reserve(usize min_items) {
        if (min_items == 0) return;
        const u64 min_u64 = as<u64>(min_items);
        const u64 raw_cap = (min_u64 > (Limits<u64>::kMax - 6u) / 8u) ? (u64{1} << 62) : ((min_u64 * 8u + 6u) / 7u);
        const usize needed_cap = as<usize>(bit_ceil(raw_cap));
        if (needed_cap > m_cap) {
            rehash(keel::max<usize>(needed_cap, 8));
        }
    }

    template <typename KeyLike> [[nodiscard]] V* get(const KeyLike& key) noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex) ? &m_vals[idx] : nullptr;
    }

    template <typename KeyLike> [[nodiscard]] const V* get(const KeyLike& key) const noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex) ? &m_vals[idx] : nullptr;
    }

    template <typename KeyLike> [[nodiscard]] Iterator find(const KeyLike& key) noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex)
            ? Iterator(m_ctrl, m_keys, m_vals, idx, m_cap)
            : end();
    }

    template <typename KeyLike> [[nodiscard]] ConstIterator find(const KeyLike& key) const noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex)
            ? ConstIterator(m_ctrl, m_keys, m_vals, idx, m_cap)
            : end();
    }

    template <typename KeyLike> [[nodiscard]] bool contains(const KeyLike& key) const noexcept {
        return find_slot(key) != kInvalidIndex;
    }

    // Inserts or overwrites `key` with `val`. Returns true if newly inserted, false if overwritten.
    bool put(K key, V val) {
        ensure_for_insert();
        const u64 h = HashFn{}(key);
        const u8 tag = make_tag(h);
        const usize idx = find_or_prepare_insert(key, h, tag);
        if (is_occupied(m_ctrl[idx])) {
            m_vals[idx] = keel::move(val);
            return false;
        }
        if (m_ctrl[idx] == kCtrlDeleted) --m_tombstones;
        m_ctrl[idx] = tag;
        ::new (m_keys + idx) K(keel::move(key));
        ::new (m_vals + idx) V(keel::move(val));
        ++m_size;
        return true;
    }

    // Inserts `key`/`val` only if `key` is not already present.
    InsertResult<V> try_insert(K key, V val) {
        ensure_for_insert();
        const u64 h = HashFn{}(key);
        const u8 tag = make_tag(h);
        const usize idx = find_or_prepare_insert(key, h, tag);
        if (is_occupied(m_ctrl[idx])) {
            return {&m_vals[idx], false};
        }
        if (m_ctrl[idx] == kCtrlDeleted) --m_tombstones;
        m_ctrl[idx] = tag;
        ::new (m_keys + idx) K(keel::move(key));
        ::new (m_vals + idx) V(keel::move(val));
        ++m_size;
        return {&m_vals[idx], true};
    }

    // Returns reference to existing value or inserts `default_val` and returns reference to it.
    V& get_or_insert(const K& key, V default_val = V{}) {
        if (m_size > 0) {
            const usize existing = find_slot(key);
            if (existing != kInvalidIndex) {
                return m_vals[existing];
            }
        }
        K owned_key = [&]() {
            if constexpr (requires { key.clone(m_alloc); }) {
                return key.clone(m_alloc);
            } else if constexpr (requires { key.clone(); }) {
                return key.clone();
            } else {
                return K(key);
            }
        }();
        ensure_for_insert();
        const u64 h = HashFn{}(owned_key);
        const u8 tag = make_tag(h);
        const usize idx = find_or_prepare_insert(owned_key, h, tag);
        if (!is_occupied(m_ctrl[idx])) {
            if (m_ctrl[idx] == kCtrlDeleted) --m_tombstones;
            m_ctrl[idx] = tag;
            ::new (m_keys + idx) K(keel::move(owned_key));
            ::new (m_vals + idx) V(keel::move(default_val));
            ++m_size;
        }
        return m_vals[idx];
    }

    template <typename KeyLike> bool remove(const KeyLike& key) noexcept {
        const usize idx = find_slot(key);
        if (idx == kInvalidIndex) return false;
        erase_slot(idx);
        return true;
    }

    // O(1) iterator erasure without rehashing; returns iterator to the next occupied entry.
    Iterator erase(Iterator it) noexcept {
        KEEL_BOUNDS_ASSERT(it.m_ctrl == m_ctrl && it.m_idx < m_cap && is_occupied(m_ctrl[it.m_idx]));
        const usize idx = it.m_idx;
        erase_slot(idx);
        return Iterator(m_ctrl, m_keys, m_vals, idx + 1, m_cap);
    }

    // Keeps entries where `pred(key, value)` or `pred(Entry{key, value})` returns true; returns number removed.
    template <typename Pred> usize retain(Pred&& pred) {
        if (m_size == 0) return 0;
        usize removed = 0;
        for (usize i = 0; i < m_cap; ++i) {
            if (is_occupied(m_ctrl[i])) {
                bool keep = false;
                if constexpr (requires { pred(m_keys[i], m_vals[i]); }) {
                    keep = pred(as_const_ref(m_keys[i]), m_vals[i]) ? true : false;
                } else {
                    keep = pred(Entry{m_keys[i], m_vals[i]}) ? true : false;
                }
                if (!keep) {
                    erase_slot(i);
                    ++removed;
                }
            }
        }
        return removed;
    }

    template <typename Pred> usize erase_if(Pred&& pred) {
        return retain([&](const K& k, V& v) {
            if constexpr (requires { pred(k, v); }) {
                return pred(k, v) ? false : true;
            } else {
                return pred(Entry{k, v}) ? false : true;
            }
        });
    }

private:
    static constexpr const K& as_const_ref(const K& k) noexcept { return k; }

    void erase_slot(usize idx) noexcept {
        m_keys[idx].~K();
        m_vals[idx].~V();
        --m_size;
        const usize mask = m_cap - 1;
        if (m_ctrl[(idx + 1) & mask] == kCtrlEmpty) {
            m_ctrl[idx] = kCtrlEmpty;
            usize cur = idx;
            while (m_tombstones > 0) {
                const usize prev = (cur - 1) & mask;
                if (m_ctrl[prev] != kCtrlDeleted) break;
                m_ctrl[prev] = kCtrlEmpty;
                --m_tombstones;
                cur = prev;
            }
        } else {
            m_ctrl[idx] = kCtrlDeleted;
            ++m_tombstones;
        }
    }

    template <typename KeyLike> [[nodiscard]] usize find_slot(const KeyLike& key) const noexcept {
        if (m_size == 0) return kInvalidIndex;
        const u64 h = HashFn{}(key);
        const u8 tag = make_tag(h);
        const usize mask = m_cap - 1;
        usize idx = as<usize>(h) & mask;
        for (usize step = 0; step < m_cap; ++step) {
            const u8 c = m_ctrl[idx];
            if (c == kCtrlEmpty) return kInvalidIndex;
            if (c == tag && EqualFn{}(m_keys[idx], key)) {
                return idx;
            }
            idx = (idx + 1) & mask;
        }
        return kInvalidIndex;
    }

    [[nodiscard]] usize find_or_prepare_insert(const K& key, u64 h, u8 tag) const noexcept {
        const usize mask = m_cap - 1;
        usize idx = as<usize>(h) & mask;
        usize first_tombstone = kInvalidIndex;
        for (;;) {
            const u8 c = m_ctrl[idx];
            if (c == kCtrlEmpty) {
                return (first_tombstone != kInvalidIndex) ? first_tombstone : idx;
            }
            if (c == kCtrlDeleted) {
                if (first_tombstone == kInvalidIndex) first_tombstone = idx;
            } else if (c == tag && EqualFn{}(m_keys[idx], key)) {
                return idx;
            }
            idx = (idx + 1) & mask;
        }
    }

    void ensure_for_insert() {
        if (m_cap == 0) {
            rehash(8);
        } else if ((m_size + m_tombstones + 1) > m_cap - (m_cap >> 3)) {
            const usize next_cap = (m_size >= (m_cap >> 1)) ? (m_cap * 2) : m_cap;
            rehash(next_cap);
        }
    }

    void rehash(usize new_cap) {
        u8* new_ctrl = m_alloc->alloc_array<u8>(new_cap);
        mem_zero(new_ctrl, new_cap);
        K* new_keys = m_alloc->alloc_array<K>(new_cap);
        V* new_vals = m_alloc->alloc_array<V>(new_cap);

        const usize mask = new_cap - 1;
        for (usize i = 0; i < m_cap; ++i) {
            if (is_occupied(m_ctrl[i])) {
                const u64 h = HashFn{}(m_keys[i]);
                const u8 tag = make_tag(h);
                usize idx = as<usize>(h) & mask;
                while (new_ctrl[idx] != kCtrlEmpty) {
                    idx = (idx + 1) & mask;
                }
                new_ctrl[idx] = tag;
                ::new (new_keys + idx) K(keel::move(m_keys[i]));
                ::new (new_vals + idx) V(keel::move(m_vals[i]));
                m_keys[i].~K();
                m_vals[i].~V();
            }
        }

        free_tables();
        m_ctrl = new_ctrl;
        m_keys = new_keys;
        m_vals = new_vals;
        m_cap = new_cap;
        m_tombstones = 0;
    }

    void destroy_elements() noexcept {
        if (!m_ctrl) return;
        if constexpr (!IsTriviallyDestructible<K> || !IsTriviallyDestructible<V>) {
            for (usize i = 0; i < m_cap; ++i) {
                if (is_occupied(m_ctrl[i])) {
                    m_keys[i].~K();
                    m_vals[i].~V();
                }
            }
        }
    }

    void free_tables() noexcept {
        if (m_ctrl) {
            m_alloc->free_array(m_ctrl, m_cap);
            m_alloc->free_array(m_keys, m_cap);
            m_alloc->free_array(m_vals, m_cap);
            m_ctrl = nullptr;
            m_keys = nullptr;
            m_vals = nullptr;
        }
    }

    u8* m_ctrl = nullptr;
    K* m_keys = nullptr;
    V* m_vals = nullptr;
    usize m_size = 0;
    usize m_cap = 0;
    usize m_tombstones = 0;
    Allocator* m_alloc = nullptr;
};

} // namespace keel
