#pragma once

#include "keel/array.h"
#include "keel/hash_map.h"
#include "keel/iter.h"

namespace keel {

// Flat O(1) Least-Recently-Used (LRU) cache with bounded capacity.
// Backed by a contiguous `Array` with intrusive index doubly-linked list and `HashMap` (zero node heap allocations).
template <typename K, typename V, usize Capacity = 64, typename HashFn = Hash<K>, typename EqualFn = Equal<K>>
class LruCache {
    static_assert(Capacity > 0, "LruCache Capacity must be positive");
    static constexpr u32 kNil = 0xFFFFFFFFu;

    struct Node {
        K key{};
        V value{};
        u32 prev = kNil;
        u32 next = kNil;
        bool alive = false;
    };

public:
    struct Entry {
        const K& key;
        V& value;
    };

    struct ConstEntry {
        const K& key;
        const V& value;
    };

    template <bool IsConst> class ListIterator {
    public:
        using CachePtr = Conditional<IsConst, const LruCache*, LruCache*>;
        using value_type = Conditional<IsConst, ConstEntry, Entry>;
        using difference_type = isize;
        using reference = value_type;
        using pointer = ArrowProxy<value_type>;

        constexpr ListIterator() noexcept = default;
        constexpr ListIterator(const ListIterator&) noexcept = default;
        constexpr ListIterator& operator=(const ListIterator&) noexcept = default;
        constexpr ListIterator(CachePtr cache, u32 idx) noexcept : m_cache(cache), m_idx(idx) {}

        template <bool OtherConst>
            requires(IsConst && !OtherConst)
        constexpr ListIterator(const ListIterator<OtherConst>& other) noexcept
            : m_cache(other.cache_ptr()), m_idx(other.node_index()) {}

        [[nodiscard]] constexpr CachePtr cache_ptr() const noexcept { return m_cache; }
        [[nodiscard]] constexpr u32 node_index() const noexcept { return m_idx; }

        [[nodiscard]] constexpr value_type operator*() const noexcept {
            auto& n = m_cache->m_entries[m_idx];
            return value_type{n.key, n.value};
        }

        [[nodiscard]] constexpr pointer operator->() const noexcept { return pointer{**this}; }

        constexpr ListIterator& operator++() noexcept {
            m_idx = m_cache->m_entries[m_idx].next;
            return *this;
        }

        constexpr ListIterator operator++(i32) noexcept {
            ListIterator tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr ListIterator& operator--() noexcept {
            if (m_idx == kNil) {
                m_idx = m_cache->m_tail;
            } else {
                m_idx = m_cache->m_entries[m_idx].prev;
            }
            return *this;
        }

        constexpr ListIterator operator--(i32) noexcept {
            ListIterator tmp = *this;
            --(*this);
            return tmp;
        }

        template <bool OtherConst>
        [[nodiscard]] friend constexpr bool operator==(const ListIterator& a,
                                                       const ListIterator<OtherConst>& b) noexcept {
            return a.m_idx == b.node_index() && a.m_cache == b.cache_ptr();
        }

        template <bool OtherConst>
        [[nodiscard]] friend constexpr bool operator!=(const ListIterator& a,
                                                       const ListIterator<OtherConst>& b) noexcept {
            return !(a == b);
        }

    private:
        CachePtr m_cache = nullptr;
        u32 m_idx = kNil;
    };

    using Iterator = ListIterator<false>;
    using ConstIterator = ListIterator<true>;
    using value_type = Entry;
    using iterator = Iterator;
    using const_iterator = ConstIterator;
    using reverse_iterator = ReverseIterator<Iterator>;
    using const_reverse_iterator = ReverseIterator<ConstIterator>;
    using size_type = usize;
    using difference_type = isize;

    LruCache() noexcept = default;
    explicit LruCache(Allocator* alloc) noexcept : m_entries(alloc), m_free_slots(alloc), m_map(alloc) {}

    // Non-mutating iteration in MRU -> LRU order (`rbegin()` / `keel::reversed(cache)` iterates LRU -> MRU).
    [[nodiscard]] Iterator begin() noexcept { return Iterator(this, m_head); }
    [[nodiscard]] Iterator end() noexcept { return Iterator(this, kNil); }
    [[nodiscard]] ConstIterator begin() const noexcept { return ConstIterator(this, m_head); }
    [[nodiscard]] ConstIterator end() const noexcept { return ConstIterator(this, kNil); }
    [[nodiscard]] ConstIterator cbegin() const noexcept { return ConstIterator(this, m_head); }
    [[nodiscard]] ConstIterator cend() const noexcept { return ConstIterator(this, kNil); }
    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }
    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(end()); }
    [[nodiscard]] const_reverse_iterator crend() const noexcept { return const_reverse_iterator(begin()); }

    template <typename KeyLike> [[nodiscard]] V* get(const KeyLike& key) noexcept {
        const u32* idx_ptr = m_map.get(key);
        if (!idx_ptr) return nullptr;
        const u32 idx = *idx_ptr;
        move_to_front(idx);
        return &m_entries[idx].value;
    }

    template <typename KeyLike> [[nodiscard]] const V* find(const KeyLike& key) noexcept { return get(key); }

    template <typename KeyLike> [[nodiscard]] const V* peek(const KeyLike& key) const noexcept {
        const u32* idx_ptr = m_map.get(key);
        return idx_ptr ? &m_entries[*idx_ptr].value : nullptr;
    }

    template <typename KeyLike> [[nodiscard]] bool contains(const KeyLike& key) const noexcept {
        return m_map.contains(key);
    }

    V& put(K key, V value) {
        if (u32* idx_ptr = m_map.get(key)) {
            const u32 idx = *idx_ptr;
            m_entries[idx].value = keel::move(value);
            move_to_front(idx);
            return m_entries[idx].value;
        }

        Allocator* alloc = m_map.allocator();
        K entry_key = [&]() {
            if constexpr (requires { key.clone(alloc); }) {
                return key.clone(alloc);
            } else if constexpr (requires { key.clone(); }) {
                return key.clone();
            } else {
                return K(key);
            }
        }();

        u32 slot = kNil;
        if (!m_free_slots.empty()) {
            slot = m_free_slots.back();
            m_free_slots.pop_back();
            Node& n = m_entries[slot];
            n.key = keel::move(entry_key);
            n.value = keel::move(value);
            n.prev = kNil;
            n.next = kNil;
            n.alive = true;
        } else if (m_entries.size() < Capacity) {
            if (m_entries.capacity() == 0) {
                m_entries.reserve(Capacity);
            }
            slot = as<u32>(m_entries.size());
            m_entries.push_back(Node{
                .key = keel::move(entry_key),
                .value = keel::move(value),
                .prev = kNil,
                .next = kNil,
                .alive = true,
            });
        } else {
            slot = m_tail;
            Node& victim = m_entries[slot];
            keel::discard(m_map.remove(victim.key));
            detach(slot);
            victim.key = keel::move(entry_key);
            victim.value = keel::move(value);
            victim.alive = true;
        }

        attach_front(slot);
        m_map.put(keel::move(key), slot);
        return m_entries[slot].value;
    }

    template <typename KeyLike> bool remove(const KeyLike& key) noexcept {
        const u32* idx_ptr = m_map.get(key);
        if (!idx_ptr) return false;
        const u32 idx = *idx_ptr;
        keel::discard(m_map.remove(key));
        evict_slot(idx);
        return true;
    }

    template <typename Pred> usize retain(Pred&& pred) {
        usize removed = 0;
        u32 cur = m_head;
        while (cur != kNil) {
            const u32 next = m_entries[cur].next;
            Node& n = m_entries[cur];
            bool keep = false;
            if constexpr (requires { pred(n.key, n.value); }) {
                keep = pred(as_const_ref(n.key), n.value) ? true : false;
            } else {
                keep = pred(Entry{n.key, n.value}) ? true : false;
            }
            if (!keep) {
                keel::discard(m_map.remove(n.key));
                evict_slot(cur);
                ++removed;
            }
            cur = next;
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

    void clear() noexcept {
        m_map.clear();
        m_entries.clear();
        m_free_slots.clear();
        m_head = kNil;
        m_tail = kNil;
    }

    [[nodiscard]] usize size() const noexcept { return m_map.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_map.empty(); }
    [[nodiscard]] static constexpr usize capacity() noexcept { return Capacity; }
    [[nodiscard]] Allocator* allocator() const noexcept { return m_map.allocator(); }

private:
    static constexpr const K& as_const_ref(const K& k) noexcept { return k; }

    void evict_slot(u32 idx) noexcept {
        detach(idx);
        Node& n = m_entries[idx];
        n.key = K{};
        n.value = V{};
        n.alive = false;
        m_free_slots.push_back(idx);
    }

    void detach(u32 idx) noexcept {
        Node& e = m_entries[idx];
        if (e.prev != kNil) {
            m_entries[e.prev].next = e.next;
        } else {
            m_head = e.next;
        }
        if (e.next != kNil) {
            m_entries[e.next].prev = e.prev;
        } else {
            m_tail = e.prev;
        }
        e.prev = kNil;
        e.next = kNil;
    }

    void attach_front(u32 idx) noexcept {
        Node& e = m_entries[idx];
        e.prev = kNil;
        e.next = m_head;
        if (m_head != kNil) {
            m_entries[m_head].prev = idx;
        } else {
            m_tail = idx;
        }
        m_head = idx;
    }

    void move_to_front(u32 idx) noexcept {
        if (m_head == idx) return;
        detach(idx);
        attach_front(idx);
    }

    Array<Node> m_entries;
    Array<u32> m_free_slots;
    HashMap<K, u32, HashFn, EqualFn> m_map;
    u32 m_head = kNil;
    u32 m_tail = kNil;
};

} // namespace keel
