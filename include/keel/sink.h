#pragma once

#include "keel/core.h"
#include "keel/ref.h"

namespace keel {

namespace detail {
template <typename C> [[nodiscard]] constexpr usize resolve_sink_max_size() noexcept {
    if constexpr (requires {
                      C::buffer_size();
                      C::max_size();
                  }) {
        return C::max_size();
    } else if constexpr (requires { C::capacity_value(); }) {
        return C::capacity_value();
    } else {
        return kInvalidIndex;
    }
}
} // namespace detail

// ============================================================================
// 1. ValueSink<T> — Non-owning optional mutable scalar binding (`T&` or nullptr)
// ============================================================================

template <typename T>
    requires(!IsConst<T> && !IsReference<T>)
class KEEL_LIFETIME_POINTER ValueSink {
public:
    using ValueType = T;
    using value_type = T;

    constexpr ValueSink() noexcept = default;
    constexpr ValueSink(decltype(nullptr)) noexcept {}
    constexpr ValueSink(T& ref KEEL_LIFETIMEBOUND) noexcept : m_ptr(&ref) {}
    ValueSink(T&&) = delete;
    ValueSink(const T&&) = delete;

    constexpr ValueSink(const ValueSink&) noexcept = default;
    constexpr ValueSink& operator=(const ValueSink&) noexcept = default;

    [[nodiscard]] constexpr bool valid() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return m_ptr == nullptr; }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return m_ptr != nullptr; }

    [[nodiscard]] constexpr T& get() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] constexpr T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

    [[nodiscard]] constexpr T* operator->() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return m_ptr;
    }

    [[nodiscard]] constexpr T* ptr() const noexcept { return m_ptr; }

    [[nodiscard]] constexpr T value_or(T fallback) const noexcept {
        return m_ptr ? *m_ptr : fallback;
    }

    constexpr void set(const T& val) const noexcept(IsCopyConstructible<T>)
        requires IsCopyConstructible<T>
    {
        if (m_ptr) *m_ptr = val;
    }

    constexpr void set(T&& val) const noexcept(IsNothrowMoveConstructible<T>) {
        if (m_ptr) *m_ptr = keel::move(val);
    }

private:
    T* m_ptr = nullptr;
};

// ============================================================================
// 2. StringSink — Non-owning mutable UTF-8 string binding (`String`, `SmallString`, `FixedString`, `std::string`)
// ============================================================================

class KEEL_LIFETIME_POINTER StringSink;

template <typename S>
concept WritableString =
    (!IsSame<RemoveCvRef<S>, StringSink>) &&
    (!IsSame<RemoveCvRef<S>, StringRef>) &&
    (!IsConst<RemoveReference<S>>) &&
    requires(S& s, const S& cs) {
        { cs.data() } -> detail::ConvertibleTo<const char*>;
        { cs.size() };
    } &&
    (requires(S& s, StringRef ref) { s.assign(ref); } ||
     requires(S& s, const char* d, usize n) { s.assign(d, n); });

class KEEL_LIFETIME_POINTER StringSink {
public:
    constexpr StringSink() noexcept = default;
    constexpr StringSink(decltype(nullptr)) noexcept {}
    constexpr StringSink(const StringSink&) noexcept = default;
    constexpr StringSink& operator=(const StringSink&) noexcept = default;

    template <WritableString S>
    constexpr StringSink(S& str KEEL_LIFETIMEBOUND) noexcept
        : m_ctx(&str),
          m_view(+[](const void* p) noexcept -> StringRef {
              const auto& s = *static_cast<const S*>(p);
              return StringRef(s.data(), as<usize>(s.size()));
          }),
          m_assign(+[](void* p, StringRef ref) {
              auto& s = *static_cast<S*>(p);
              if constexpr (requires { s.assign(ref); }) {
                  s.assign(ref);
              } else {
                  const char* ptr = ref.data() ? ref.data() : "";
                  s.assign(ptr, ref.size());
              }
          }),
          m_max_size(detail::resolve_sink_max_size<RemoveCvRef<S>>()) {}

    template <typename S>
        requires(!IsReference<S> && WritableString<RemoveCvRef<S>>)
    StringSink(S&&) = delete;

    [[nodiscard]] constexpr bool valid() const noexcept { return m_ctx != nullptr; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_ctx != nullptr; }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return m_ctx == nullptr; }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return m_ctx != nullptr; }

    [[nodiscard]] constexpr StringRef as_ref() const noexcept { return m_ctx ? m_view(m_ctx) : StringRef{}; }
    [[nodiscard]] constexpr const char* data() const noexcept { return as_ref().data(); }
    [[nodiscard]] constexpr usize size() const noexcept { return as_ref().size(); }
    [[nodiscard]] constexpr bool empty() const noexcept { return as_ref().empty(); }
    [[nodiscard]] constexpr usize max_size() const noexcept { return m_max_size; }

    [[nodiscard]] bool try_assign(StringRef ref) const {
        if (!m_ctx || ref.size() > m_max_size) return false;
        m_assign(m_ctx, ref);
        return true;
    }

    void assign(StringRef ref) const {
        if (m_ctx) {
            m_assign(m_ctx, ref);
        }
    }

    void clear() const {
        if (m_ctx) {
            m_assign(m_ctx, StringRef("", 0));
        }
    }

private:
    void* m_ctx = nullptr;
    StringRef (*m_view)(const void*) noexcept = nullptr;
    void (*m_assign)(void*, StringRef) = nullptr;
    usize m_max_size = kInvalidIndex;
};

// ============================================================================
// 3. ListSink<T> — Non-owning mutable contiguous list binding (`Array<T>`, `SmallArray<T, N>`, `FixedArray<T, N>`, `std::vector<T>`)
// ============================================================================

template <typename T> class KEEL_LIFETIME_POINTER ListSink;

template <typename C, typename T>
concept WritableList =
    (!IsConst<RemoveReference<C>>) &&
    (!IsSame<RemoveCvRef<C>, ListSink<T>>) &&
    (!IsSame<RemoveCvRef<C>, ArrayRef<T>>) &&
    (!IsSame<RemoveCvRef<C>, MutArrayRef<T>>) &&
    requires(C& c, const C& cc) {
        { c.data() } -> SameAs<T*>;
        { cc.data() } -> SameAs<const T*>;
        { cc.size() } -> SameAs<usize>;
        c.pop_back();
        c.clear();
    } &&
    (requires(C& c, T&& item) { c.try_push_back(keel::move(item)); } ||
     requires(C& c, T&& item) { c.push_back(keel::move(item)); });

template <typename T>
    requires(!IsConst<T> && !IsReference<T>)
class KEEL_LIFETIME_POINTER ListSink<T> {
public:
    using ValueType = T;
    using Iterator = T*;
    using ConstIterator = const T*;
    using value_type = T;
    using iterator = T*;
    using const_iterator = const T*;

    constexpr ListSink() noexcept = default;
    constexpr ListSink(decltype(nullptr)) noexcept {}
    constexpr ListSink(const ListSink&) noexcept = default;
    constexpr ListSink& operator=(const ListSink&) noexcept = default;

    template <typename C>
        requires WritableList<C, T>
    constexpr ListSink(C& list KEEL_LIFETIMEBOUND) noexcept
        : m_obj(&list), m_ops(&ops_for<RemoveCvRef<C>>()) {}

    template <typename C>
        requires(!IsReference<C> && WritableList<RemoveCvRef<C>, T>)
    ListSink(C&&) = delete;

    [[nodiscard]] constexpr bool valid() const noexcept { return m_obj != nullptr && m_ops != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return valid(); }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return !valid(); }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return valid(); }

    [[nodiscard]] ArrayRef<T> as_ref() const noexcept {
        if (!valid()) return {};
        const MutArrayRef<T> m = m_ops->view_fn(m_obj);
        return ArrayRef<T>(m.data(), m.size());
    }

    [[nodiscard]] MutArrayRef<T> as_mut_ref() const noexcept {
        return valid() ? m_ops->view_fn(m_obj) : MutArrayRef<T>{};
    }

    [[nodiscard]] T* data() const noexcept { return as_mut_ref().data(); }
    [[nodiscard]] usize size() const noexcept { return as_ref().size(); }
    [[nodiscard]] bool empty() const noexcept { return as_ref().empty(); }
    [[nodiscard]] usize max_size() const noexcept { return valid() ? m_ops->max_size_fn(m_obj) : 0u; }

    [[nodiscard]] T* begin() const noexcept { return as_mut_ref().begin(); }
    [[nodiscard]] T* end() const noexcept { return as_mut_ref().end(); }
    [[nodiscard]] const T* cbegin() const noexcept { return as_ref().begin(); }
    [[nodiscard]] const T* cend() const noexcept { return as_ref().end(); }

    [[nodiscard]] T& operator[](usize i) const noexcept { return as_mut_ref()[i]; }

    [[nodiscard]] bool try_push_back(const T& val) const
        requires IsCopyConstructible<T>
    {
        return (valid() && m_ops->try_push_copy_fn) ? m_ops->try_push_copy_fn(m_obj, val) : false;
    }

    [[nodiscard]] bool try_push_back(T&& val) const {
        return valid() ? m_ops->try_push_move_fn(m_obj, keel::move(val)) : false;
    }

    void push_back(const T& val) const
        requires IsCopyConstructible<T>
    {
        if (valid() && m_ops->try_push_copy_fn) keel::discard(m_ops->try_push_copy_fn(m_obj, val));
    }

    void push_back(T&& val) const {
        if (valid()) keel::discard(m_ops->try_push_move_fn(m_obj, keel::move(val)));
    }

    void erase_at(usize idx) const {
        if (valid()) m_ops->erase_at_fn(m_obj, idx);
    }

    void clear() const {
        if (valid()) m_ops->clear_fn(m_obj);
    }

private:
    struct Ops {
        MutArrayRef<T> (*view_fn)(void* obj) noexcept;
        usize (*max_size_fn)(const void* obj) noexcept;
        bool (*try_push_copy_fn)(void* obj, const T& val);
        bool (*try_push_move_fn)(void* obj, T&& val);
        void (*erase_at_fn)(void* obj, usize idx);
        void (*clear_fn)(void* obj);
    };

    template <typename C>
    static bool push_copy_impl(void* obj, const T& val) {
        if constexpr (IsCopyConstructible<T>) {
            auto& c = *static_cast<C*>(obj);
            if constexpr (requires { { c.try_push_back(val) } -> SameAs<bool>; }) {
                return c.try_push_back(val);
            } else {
                if constexpr (requires(const C& cc) { cc.full(); }) {
                    if (c.full()) return false;
                }
                c.push_back(val);
                return true;
            }
        } else {
            keel::unused(obj, val);
            return false;
        }
    }

    template <typename C>
    static const Ops& ops_for() noexcept {
        static constexpr Ops kOps{
            +[](void* obj) noexcept -> MutArrayRef<T> {
                auto& c = *static_cast<C*>(obj);
                return MutArrayRef<T>(c.data(), c.size());
            },
            +[](const void* obj) noexcept -> usize {
                const auto& c = *static_cast<const C*>(obj);
                if constexpr (requires { C::max_size(); }) {
                    return C::max_size();
                } else if constexpr (requires { c.max_size(); }) {
                    return as<usize>(c.max_size());
                } else {
                    return kInvalidIndex;
                }
            },
            IsCopyConstructible<T> ? &push_copy_impl<C> : nullptr,
            +[](void* obj, T&& val) -> bool {
                auto& c = *static_cast<C*>(obj);
                if constexpr (requires { { c.try_push_back(keel::move(val)) } -> SameAs<bool>; }) {
                    return c.try_push_back(keel::move(val));
                } else {
                    if constexpr (requires(const C& cc) { cc.full(); }) {
                        if (c.full()) return false;
                    }
                    c.push_back(keel::move(val));
                    return true;
                }
            },
            +[](void* obj, usize idx) {
                auto& c = *static_cast<C*>(obj);
                const usize n = c.size();
                if (idx >= n) return;
                T* p = c.data();
                for (usize i = idx + 1u; i < n; ++i) {
                    p[i - 1u] = keel::move(p[i]);
                }
                c.pop_back();
            },
            +[](void* obj) {
                static_cast<C*>(obj)->clear();
            },
        };
        return kOps;
    }

    void* m_obj = nullptr;
    const Ops* m_ops = nullptr;
};

template <typename C>
concept WritableIndexList = WritableList<C, usize>;

using IndexListSink = ListSink<usize>;

// ============================================================================
// 4. StringListSink — Non-owning mutable string list binding (`Array<String>`, `SmallArray<SmallString<32>, N>`, `std::vector<std::string>`)
// ============================================================================

class KEEL_LIFETIME_POINTER StringListSink;

template <typename C>
concept WritableStringList =
    (!IsConst<RemoveReference<C>>) &&
    (!IsSame<RemoveCvRef<C>, StringListSink>) &&
    requires(C& c, const C& cc) {
        { cc.size() } -> SameAs<usize>;
        c[usize{0}];
        cc[usize{0}];
        c.pop_back();
        c.clear();
    } &&
    WritableString<RemoveCvRef<decltype((*static_cast<C*>(nullptr))[usize{0}])>> &&
    (requires(C& c, StringRef ref) {
        c.allocator();
        RemoveCvRef<decltype(c[usize{0}])>(ref, c.allocator());
    } || requires(C& c, StringRef ref) {
        RemoveCvRef<decltype(c[usize{0}])>(ref);
    } || requires(C& c, const char* p, usize n) {
        RemoveCvRef<decltype(c[usize{0}])>(p, n);
    }) &&
    (requires(C& c) { c.try_push_back(keel::move(c[usize{0}])); } ||
     requires(C& c) { c.push_back(keel::move(c[usize{0}])); });

class KEEL_LIFETIME_POINTER StringListSink {
public:
    class Iterator {
    public:
        using value_type = StringRef;
        using difference_type = isize;
        using reference = StringRef;
        using pointer = ArrowProxy<StringRef>;

        constexpr Iterator() noexcept = default;
        constexpr Iterator(const StringListSink* sink, usize idx) noexcept : m_sink(sink), m_idx(idx) {}

        [[nodiscard]] StringRef operator*() const noexcept { return (*m_sink)[m_idx]; }
        [[nodiscard]] pointer operator->() const noexcept { return pointer{(*m_sink)[m_idx]}; }
        [[nodiscard]] StringRef operator[](difference_type n) const noexcept {
            return (*m_sink)[as<usize>(as<isize>(m_idx) + n)];
        }

        constexpr Iterator& operator++() noexcept {
            ++m_idx;
            return *this;
        }
        constexpr Iterator operator++(i32) noexcept {
            Iterator tmp = *this;
            ++m_idx;
            return tmp;
        }
        constexpr Iterator& operator--() noexcept {
            --m_idx;
            return *this;
        }
        constexpr Iterator operator--(i32) noexcept {
            Iterator tmp = *this;
            --m_idx;
            return tmp;
        }
        constexpr Iterator& operator+=(difference_type n) noexcept {
            m_idx = as<usize>(as<isize>(m_idx) + n);
            return *this;
        }
        constexpr Iterator& operator-=(difference_type n) noexcept {
            m_idx = as<usize>(as<isize>(m_idx) - n);
            return *this;
        }
        [[nodiscard]] constexpr Iterator operator+(difference_type n) const noexcept {
            return Iterator(m_sink, as<usize>(as<isize>(m_idx) + n));
        }
        [[nodiscard]] friend constexpr Iterator operator+(difference_type n, const Iterator& it) noexcept {
            return it + n;
        }
        [[nodiscard]] constexpr Iterator operator-(difference_type n) const noexcept {
            return Iterator(m_sink, as<usize>(as<isize>(m_idx) - n));
        }
        [[nodiscard]] constexpr difference_type operator-(const Iterator& other) const noexcept {
            return as<isize>(m_idx) - as<isize>(other.m_idx);
        }
        [[nodiscard]] constexpr bool operator==(const Iterator& other) const noexcept {
            return m_sink == other.m_sink && m_idx == other.m_idx;
        }
        [[nodiscard]] constexpr bool operator!=(const Iterator& other) const noexcept {
            return !(*this == other);
        }
        [[nodiscard]] constexpr bool operator<(const Iterator& other) const noexcept {
            return m_idx < other.m_idx;
        }
        [[nodiscard]] constexpr bool operator<=(const Iterator& other) const noexcept {
            return m_idx <= other.m_idx;
        }
        [[nodiscard]] constexpr bool operator>(const Iterator& other) const noexcept {
            return m_idx > other.m_idx;
        }
        [[nodiscard]] constexpr bool operator>=(const Iterator& other) const noexcept {
            return m_idx >= other.m_idx;
        }

    private:
        const StringListSink* m_sink = nullptr;
        usize m_idx = 0;
    };

    using value_type = StringRef;
    using iterator = Iterator;
    using const_iterator = Iterator;

    constexpr StringListSink() noexcept = default;
    constexpr StringListSink(decltype(nullptr)) noexcept {}
    constexpr StringListSink(const StringListSink&) noexcept = default;
    constexpr StringListSink& operator=(const StringListSink&) noexcept = default;

    template <WritableStringList C>
    constexpr StringListSink(C& list KEEL_LIFETIMEBOUND) noexcept
        : m_obj(&list), m_ops(&ops_for<RemoveCvRef<C>>()) {}

    template <typename C>
        requires(!IsReference<C> && WritableStringList<RemoveCvRef<C>>)
    StringListSink(C&&) = delete;

    [[nodiscard]] constexpr bool valid() const noexcept { return m_obj != nullptr && m_ops != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return valid(); }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return !valid(); }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return valid(); }

    [[nodiscard]] usize size() const noexcept { return valid() ? m_ops->size_fn(m_obj) : 0u; }
    [[nodiscard]] bool empty() const noexcept { return size() == 0u; }
    [[nodiscard]] usize max_size() const noexcept { return valid() ? m_ops->max_size_fn(m_obj) : 0u; }

    [[nodiscard]] StringRef get(usize idx) const noexcept {
        return valid() ? m_ops->get_fn(m_obj, idx) : StringRef{};
    }

    [[nodiscard]] StringRef operator[](usize idx) const noexcept {
        KEEL_BOUNDS_ASSERT(idx < size());
        return get(idx);
    }

    [[nodiscard]] Iterator begin() const noexcept { return Iterator(this, 0u); }
    [[nodiscard]] Iterator end() const noexcept { return Iterator(this, size()); }
    [[nodiscard]] Iterator cbegin() const noexcept { return begin(); }
    [[nodiscard]] Iterator cend() const noexcept { return end(); }

    [[nodiscard]] bool try_push_back(StringRef ref) const {
        return valid() ? m_ops->try_push_fn(m_obj, ref) : false;
    }

    void push_back(StringRef ref) const {
        if (valid()) keel::discard(m_ops->try_push_fn(m_obj, ref));
    }

    void erase_at(usize idx) const {
        if (valid()) m_ops->erase_at_fn(m_obj, idx);
    }

    void clear() const {
        if (valid()) m_ops->clear_fn(m_obj);
    }

private:
    struct Ops {
        usize (*size_fn)(const void* obj) noexcept;
        usize (*max_size_fn)(const void* obj) noexcept;
        StringRef (*get_fn)(const void* obj, usize idx) noexcept;
        bool (*try_push_fn)(void* obj, StringRef ref);
        void (*erase_at_fn)(void* obj, usize idx);
        void (*clear_fn)(void* obj);
    };

    template <typename C>
    static const Ops& ops_for() noexcept {
        using ElemT = RemoveCvRef<decltype((*static_cast<C*>(nullptr))[usize{0}])>;
        static constexpr Ops kOps{
            +[](const void* obj) noexcept -> usize {
                return static_cast<const C*>(obj)->size();
            },
            +[](const void* obj) noexcept -> usize {
                const auto& c = *static_cast<const C*>(obj);
                if constexpr (requires { C::max_size(); }) {
                    return C::max_size();
                } else if constexpr (requires { c.max_size(); }) {
                    return as<usize>(c.max_size());
                } else {
                    return kInvalidIndex;
                }
            },
            +[](const void* obj, usize idx) noexcept -> StringRef {
                const auto& c = *static_cast<const C*>(obj);
                if (idx >= c.size()) return {};
                const auto& elem = c[idx];
                return StringRef(elem.data(), as<usize>(elem.size()));
            },
            +[](void* obj, StringRef ref) -> bool {
                auto& c = *static_cast<C*>(obj);
                auto make_elem = [&]() -> ElemT {
                    if constexpr (requires {
                                      c.allocator();
                                      ElemT(ref, c.allocator());
                                  }) {
                        return ElemT(ref, c.allocator());
                    } else if constexpr (requires { ElemT(ref); }) {
                        return ElemT(ref);
                    } else {
                        const char* ptr = ref.data() ? ref.data() : "";
                        return ElemT(ptr, ref.size());
                    }
                };
                if constexpr (requires { { c.try_push_back(make_elem()) } -> SameAs<bool>; }) {
                    return c.try_push_back(make_elem());
                } else {
                    if constexpr (requires(const C& cc) { cc.full(); }) {
                        if (c.full()) return false;
                    }
                    c.push_back(make_elem());
                    return true;
                }
            },
            +[](void* obj, usize idx) {
                auto& c = *static_cast<C*>(obj);
                const usize n = c.size();
                if (idx >= n) return;
                for (usize i = idx + 1u; i < n; ++i) {
                    c[i - 1u] = keel::move(c[i]);
                }
                c.pop_back();
            },
            +[](void* obj) {
                static_cast<C*>(obj)->clear();
            },
        };
        return kOps;
    }

    void* m_obj = nullptr;
    const Ops* m_ops = nullptr;
};

} // namespace keel
