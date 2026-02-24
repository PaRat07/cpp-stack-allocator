#pragma once

#include <iterator>
#include <type_traits>
#include <exception>

struct ListBaseHook {
    mutable const ListBaseHook* prev = nullptr;
    mutable const ListBaseHook* next = nullptr;
};

// #define DO_DEBUG

template<typename T>
class IntursiveList {
public:
    static_assert(std::is_base_of_v<ListBaseHook, T>);

    template<bool Const>
    class Iterator {
    public:
        using value_type = std::conditional_t<Const, const T, T>;
        using hook_ptr = const ListBaseHook*;
        using difference_type = std::ptrdiff_t;

        template<bool _Const>
        friend class Iterator;

        friend class IntursiveList;

        Iterator() = default;

        Iterator(std::conditional_t<Const, hook_ptr, ListBaseHook*> _ptr)
            : ptr(_ptr) {
        }

        template<bool _Const> requires (Const || !_Const)
        Iterator(Iterator<_Const> src)
            : ptr(src.ptr) {
        }

        Iterator& operator++() {
            ptr = ptr->next;
            return *this;
        }

        Iterator operator++(int) {
            auto cpy = *this;
            ptr = ptr->next;
            return cpy;
        }

        Iterator& operator--() {
            ptr = ptr->prev;
            return *this;
        }

        Iterator operator--(int) {
            auto cpy = *this;
            ptr = ptr->prev;
            return cpy;
        }

        value_type* operator->() const {
            return static_cast<value_type*>(const_cast<ListBaseHook*>(ptr));
        }

        value_type& operator*() const {
            return *operator->();
        }

        bool operator==(const Iterator& other) const = default;

    private:
        hook_ptr ptr = nullptr;
    };
    using iterator = Iterator<false>;
    using const_iterator = Iterator<true>;
    static_assert(std::bidirectional_iterator<iterator>);
    static_assert(std::bidirectional_iterator<const_iterator>);

    IntursiveList() {
        head_.next = &head_;
        head_.prev = &head_;
    }

    iterator Insert(const_iterator it, const T& obj) {
        AssertValid();
        auto prev = std::prev(it);
        auto* obj_hook = static_cast<const ListBaseHook*>(&obj);
        obj_hook->next = it.ptr;
        obj_hook->prev = prev.ptr;
        prev->next = obj_hook;
        it->prev = obj_hook;
        // AssertValid();
        return {const_cast<ListBaseHook*>(obj_hook)};
    }

    iterator Erase(const_iterator it) {
        AssertValid();
        Iterator prev = std::prev(it);
        Iterator next = std::next(it);
        prev->next = next.ptr;
        next->prev = prev.ptr;
        // AssertValid();
        return {const_cast<ListBaseHook*>(next.ptr)};
    }

    iterator end() {
        return {&head_};
    }

    iterator begin() {
        return std::next(end());
    }

    const_iterator end() const {
        return {&head_};
    }

    const_iterator begin() const {
        return std::next(end());
    }

    const_iterator cend() const {
        return {&head_};
    }

    const_iterator cbegin() const {
        return std::next(cend());
    }

private:
    ListBaseHook head_;


    void AssertValid() const {
        auto it1 = end();
        auto it2 = std::next(it1);
        do {
            if (std::next(it1) != it2 || std::prev(it2) != it1) std::terminate();
        } while (it1 != end());
    }
};