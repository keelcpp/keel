#pragma once

#include "keel/bits.h"
#include "keel/iter.h"
#include "keel/memory.h"
#include "keel/ref.h"

namespace keel {

// Open-addressed hash set with flat control-byte metadata and flat key array.
template <typename K, typename HashFn = Hash<K>, typename EqualFn = Equal<K>> class HashSet {
    static_assert(IsNothrowMoveConstructible<K> && IsNothrowDestructible<K>,
                  "HashSet key type K requires noexcept move and destructor");

    static constexpr u8 kCtrlEmpty = 0x00;
    static constexpr u8 kCtrlDeleted = 0x01;

    [[nodiscard]] static constexpr u8 make_tag(u64 h) noexcept { return as<u8>(0x80u | (h >> 57)); }
    [[nodiscard]] static constexpr bool is_occupied(u8 ctrl) noexcept { return (ctrl & 0x80u) != 0; }

public:
    class ConstIterator {
        friend class HashSet;

    public:
        using value_type = K;
        using difference_type = isize;
        using reference = const K&;
        using pointer = const K*;

        constexpr ConstIterator() noexcept = default;
        constexpr ConstIterator(const u8* ctrl, const K* keys, usize idx, usize cap) noexcept
            : m_ctrl(ctrl), m_keys(keys), m_idx(idx), m_cap(cap) {
            advance_to_occupied();
        }

        [[nodiscard]] constexpr const K& operator*() const noexcept { return m_keys[m_idx]; }
        [[nodiscard]] constexpr const K* operator->() const noexcept { return &m_keys[m_idx]; }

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

    private:
        constexpr void advance_to_occupied() noexcept {
            while (m_idx < m_cap && !is_occupied(m_ctrl[m_idx])) {
                ++m_idx;
            }
        }

        const u8* m_ctrl = nullptr;
        const K* m_keys = nullptr;
        usize m_idx = 0;
        usize m_cap = 0;
    };

    using Iterator = ConstIterator;
    using value_type = K;
    using iterator = ConstIterator;
    using const_iterator = ConstIterator;
    using size_type = usize;
    using difference_type = isize;

    HashSet() noexcept : m_alloc(default_allocator()) {}
    explicit HashSet(Allocator* alloc) noexcept : m_alloc(alloc ? alloc : default_allocator()) {}

    ~HashSet() noexcept {
        destroy_elements();
        free_tables();
    }

    HashSet(const HashSet&) = delete;
    HashSet& operator=(const HashSet&) = delete;

    HashSet(HashSet&& other) noexcept
        : m_ctrl(other.m_ctrl), m_keys(other.m_keys), m_size(other.m_size), m_cap(other.m_cap),
          m_tombstones(other.m_tombstones), m_alloc(other.m_alloc) {
        other.m_ctrl = nullptr;
        other.m_keys = nullptr;
        other.m_size = 0;
        other.m_cap = 0;
        other.m_tombstones = 0;
    }

    HashSet& operator=(HashSet&& other) noexcept {
        if (this != &other) {
            destroy_elements();
            free_tables();
            m_ctrl = other.m_ctrl;
            m_keys = other.m_keys;
            m_size = other.m_size;
            m_cap = other.m_cap;
            m_tombstones = other.m_tombstones;
            m_alloc = other.m_alloc;
            other.m_ctrl = nullptr;
            other.m_keys = nullptr;
            other.m_size = 0;
            other.m_cap = 0;
            other.m_tombstones = 0;
        }
        return *this;
    }

    [[nodiscard]] HashSet clone(Allocator* alloc = nullptr) const {
        Allocator* dst_alloc = alloc ? alloc : m_alloc;
        HashSet copy(dst_alloc);
        copy.reserve(m_size);
        for (usize i = 0; i < m_cap; ++i) {
            if (is_occupied(m_ctrl[i])) {
                if constexpr (requires { m_keys[i].clone(dst_alloc); }) {
                    copy.insert(m_keys[i].clone(dst_alloc));
                } else if constexpr (requires { m_keys[i].clone(); }) {
                    copy.insert(m_keys[i].clone());
                } else {
                    copy.insert(m_keys[i]);
                }
            }
        }
        return copy;
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize capacity() const noexcept { return m_cap; }
    [[nodiscard]] bool empty() const noexcept { return m_size == 0; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_alloc; }

    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(m_ctrl, m_keys, 0, m_cap); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(m_ctrl, m_keys, m_cap, m_cap); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] ConstIterator cend() const noexcept { return end(); }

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

    template <typename KeyLike> [[nodiscard]] const K* get(const KeyLike& key) const noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex) ? &m_keys[idx] : nullptr;
    }

    template <typename KeyLike> [[nodiscard]] ConstIterator find(const KeyLike& key) const noexcept {
        const usize idx = find_slot(key);
        return (idx != kInvalidIndex) ? ConstIterator(m_ctrl, m_keys, idx, m_cap) : end();
    }

    template <typename KeyLike> [[nodiscard]] bool contains(const KeyLike& key) const noexcept {
        return find_slot(key) != kInvalidIndex;
    }

    // Inserts `key`. Returns true if newly inserted, false if already present.
    bool insert(K key) {
        ensure_for_insert();
        const u64 h = HashFn{}(key);
        const u8 tag = make_tag(h);
        const usize mask = m_cap - 1;
        usize idx = as<usize>(h) & mask;
        usize first_tombstone = kInvalidIndex;
        for (;;) {
            const u8 c = m_ctrl[idx];
            if (c == kCtrlEmpty) {
                if (first_tombstone != kInvalidIndex) idx = first_tombstone;
                break;
            }
            if (c == kCtrlDeleted) {
                if (first_tombstone == kInvalidIndex) first_tombstone = idx;
            } else if (c == tag && EqualFn{}(m_keys[idx], key)) {
                return false;
            }
            idx = (idx + 1) & mask;
        }
        if (m_ctrl[idx] == kCtrlDeleted) --m_tombstones;
        m_ctrl[idx] = tag;
        ::new (m_keys + idx) K(keel::move(key));
        ++m_size;
        return true;
    }

    template <typename KeyLike> bool remove(const KeyLike& key) noexcept {
        const usize idx = find_slot(key);
        if (idx == kInvalidIndex) return false;
        erase_slot(idx);
        return true;
    }

    ConstIterator erase(ConstIterator it) noexcept {
        KEEL_BOUNDS_ASSERT(it.m_ctrl == m_ctrl && it.m_idx < m_cap && is_occupied(m_ctrl[it.m_idx]));
        const usize idx = it.m_idx;
        erase_slot(idx);
        return ConstIterator(m_ctrl, m_keys, idx + 1, m_cap);
    }

    template <typename Pred> usize retain(Pred&& pred) {
        if (m_size == 0) return 0;
        usize removed = 0;
        for (usize i = 0; i < m_cap; ++i) {
            if (is_occupied(m_ctrl[i])) {
                const K& key_ref = m_keys[i];
                if (!pred(key_ref)) {
                    erase_slot(i);
                    ++removed;
                }
            }
        }
        return removed;
    }

    template <typename Pred> usize erase_if(Pred&& pred) {
        return retain([&](const K& k) { return pred(k) ? false : true; });
    }

private:
    void erase_slot(usize idx) noexcept {
        m_keys[idx].~K();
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
            if (c == tag && EqualFn{}(m_keys[idx], key)) return idx;
            idx = (idx + 1) & mask;
        }
        return kInvalidIndex;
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
                m_keys[i].~K();
            }
        }

        free_tables();
        m_ctrl = new_ctrl;
        m_keys = new_keys;
        m_cap = new_cap;
        m_tombstones = 0;
    }

    void destroy_elements() noexcept {
        if (!m_ctrl) return;
        if constexpr (!IsTriviallyDestructible<K>) {
            for (usize i = 0; i < m_cap; ++i) {
                if (is_occupied(m_ctrl[i])) {
                    m_keys[i].~K();
                }
            }
        }
    }

    void free_tables() noexcept {
        if (m_ctrl) {
            m_alloc->free_array(m_ctrl, m_cap);
            m_alloc->free_array(m_keys, m_cap);
            m_ctrl = nullptr;
            m_keys = nullptr;
        }
    }

    u8* m_ctrl = nullptr;
    K* m_keys = nullptr;
    usize m_size = 0;
    usize m_cap = 0;
    usize m_tombstones = 0;
    Allocator* m_alloc = nullptr;
};

} // namespace keel
