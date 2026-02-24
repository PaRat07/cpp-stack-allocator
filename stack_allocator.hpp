#pragma once

#include "intrusive_list.hpp"

#include <cstddef>
#include <ranges>
#include <span>
#include <cstdint>


namespace util {
template<typename T>
T* Align(T* ptr, size_t alignment) {
    auto ptr_int = reinterpret_cast<uintptr_t>(ptr);
    auto byte_ptr = reinterpret_cast<const volatile std::byte*>(ptr);
    byte_ptr += ((ptr_int + alignment - 1) & ~(alignment - 1)) - ptr_int;
    auto cvt_ptr = reinterpret_cast<const volatile T*>(byte_ptr);
    return const_cast<T*>(cvt_ptr);
}
void Assert(bool cond) {
    if (!cond) {
        std::terminate();
    }
}
}

/*
Free block layout:
[ block_size:62 is_prev_free:1 is_this_free:1 Node(prev_free next_free) ... block_size ]

Allocated block layout:
[ block_size:62 is_prev_free:1 is_this_free:1 ... offset ~allocated_memory~ ... ]
*/

template <size_t Sz>
struct StackStorage {
    struct Node;

    struct BlockView {
        std::byte* block;


        struct TaggedSz {
            uint64_t* src;


            bool GetFree() {
                return *src & 1u;
            }

            bool GetPrevFree() {
                return *src & 0b10;
            }

            uint64_t GetLen() {
                return *src & ~0b11;
            }

            TaggedSz& SetFree(bool free) {
                *src &= ~1u;
                *src |= free;
                return *this;
            }

            TaggedSz& SetPrevFree(bool free) {
                *src &= ~0b10u;
                *src |= free ? 0b10 : 0u;
                return *this;
            }

            TaggedSz& SetLen(uint64_t len) {
                *src = len | (*src & 0b11);
                return *this;
            }
        };

        BlockView NextBlock() const {
            return {block + GetCommonInfo().taggd_sz.GetLen()};
        }

        struct CommonInfo {
            std::byte* begin;
            TaggedSz taggd_sz;
        };

        CommonInfo GetCommonInfo() const {
            return {
                .begin = block,
                .taggd_sz = {reinterpret_cast<uint64_t*>(block)}
            };
        }

        struct FreeBlockInfo {
            CommonInfo common_info;
            Node* free_list_node;
            uint64_t* block_sz;

            std::span<std::byte> GetMemory() {
                return std::span(common_info.begin, common_info.taggd_sz.GetLen());
            }
        };

        FreeBlockInfo GetFreeBlockInfo() const {
            auto common_info = GetCommonInfo();
            return {
                .common_info = common_info,
                .free_list_node = reinterpret_cast<Node*>(block + sizeof(uint64_t)),
                .block_sz = reinterpret_cast<uint64_t*>(block + (common_info.taggd_sz.GetLen() - sizeof(uint64_t))),
            };
        }
    };

    BlockView::FreeBlockInfo StartLifetimeAsFreeBlock(bool prev_free, std::span<std::byte> storage) {
        BlockView bl_view{storage.data()};
        auto info = bl_view.GetFreeBlockInfo();

        info.common_info.taggd_sz
            .SetLen(storage.size())
            .SetFree(true)
            .SetPrevFree(prev_free);

        info = bl_view.GetFreeBlockInfo();
        *info.block_sz = storage.size();
        free_list.Insert(free_list.begin(), *new (info.free_list_node) Node);
        return info;
    }

    struct Node : ListBaseHook {
        BlockView GetBlockView() {
            return BlockView{ reinterpret_cast<std::byte*>(this) - sizeof(uint64_t) };
        }
    };

    IntursiveList<Node> free_list;
    alignas(max_align_t) std::array<std::byte, (Sz + 7u) & ~7u> data;

    StackStorage() {
        StartLifetimeAsFreeBlock(false, data);
    }

    void* do_allocate(size_t bytes, size_t alignment) {
        constexpr size_t kMinUsableSpace = sizeof(uint64_t) * 3 + sizeof(void*) * 2;
        for (auto it : std::views::iota(free_list.begin(), free_list.end())) {
            auto bl_view = it->GetBlockView();
            auto info = bl_view.GetFreeBlockInfo();
            // util::Assert(*info.block_sz == info.common_info.taggd_sz.GetLen());
            std::byte* usable_beg = util::Align(info.common_info.begin + sizeof(uint64_t) * 2, alignment) - sizeof(uint64_t);
            std::byte* usable_end = info.common_info.begin + info.common_info.taggd_sz.GetLen();
            std::byte* alloc_beg = usable_beg + sizeof(uint64_t);
            std::byte* req_usable_end = std::max(util::Align(alloc_beg + bytes, alignof(uint64_t)), alloc_beg + sizeof(Node) + sizeof(uint64_t));

            if (usable_end - alloc_beg >= bytes) {
                free_list.Erase(it);
            }

            if (req_usable_end + kMinUsableSpace <= usable_end) {
                auto new_info = StartLifetimeAsFreeBlock(true, std::span(req_usable_end, usable_end));
                usable_end = req_usable_end;
                info.common_info.taggd_sz.SetLen(req_usable_end - info.common_info.begin);
                info = bl_view.GetFreeBlockInfo();
                *info.block_sz = req_usable_end - info.common_info.begin;
            }
            if (usable_end - alloc_beg >= bytes) {
                *reinterpret_cast<uint64_t*>(usable_beg) = alloc_beg - info.common_info.begin;
                info.common_info.taggd_sz.SetFree(false);
                if (usable_end != std::to_address(data.end())) {
                    bl_view.NextBlock().GetCommonInfo().taggd_sz.SetPrevFree(false);
                }
                return alloc_beg;
            }
        }
        throw std::bad_alloc{};
    }


    void do_deallocate(void* ptr, size_t) {
        BlockView bl_view{static_cast<std::byte*>(ptr) - *std::prev(reinterpret_cast<uint64_t*>(ptr))};
        auto info = bl_view.GetFreeBlockInfo();
        info.common_info.taggd_sz.SetFree(true);
        while (info.common_info.taggd_sz.GetPrevFree()) {
            size_t old_sz = info.common_info.taggd_sz.GetLen();
            bl_view = BlockView{info.common_info.begin - *std::prev(reinterpret_cast<uint64_t*>(info.common_info.begin))};
            info = bl_view.GetFreeBlockInfo();
            // util::Assert(*info.block_sz == info.common_info.taggd_sz.GetLen());
            free_list.Erase(info.free_list_node);
            info.free_list_node->~Node();
            info.common_info.taggd_sz.SetLen(info.common_info.taggd_sz.GetLen() + old_sz);
        }
        new (info.free_list_node) Node;
        free_list.Insert(free_list.begin(), *info.free_list_node);
        info = bl_view.GetFreeBlockInfo();
        while (info.GetMemory().end().base() - data.data() < data.size()) {
            BlockView next_block = bl_view.NextBlock();
            if (!next_block.GetCommonInfo().taggd_sz.GetFree()) break;
            // util::Assert(*next_block.GetFreeBlockInfo().block_sz == next_block.GetFreeBlockInfo().common_info.taggd_sz.GetLen());
            free_list.Erase(next_block.GetFreeBlockInfo().free_list_node);
            bl_view.GetFreeBlockInfo().free_list_node->~Node();
            info.common_info.taggd_sz.SetLen(info.common_info.taggd_sz.GetLen() + next_block.GetCommonInfo().taggd_sz.GetLen());
        }
        if (info.GetMemory().end().base() < std::to_address(data.end())) {
            BlockView next_block = bl_view.NextBlock();
            next_block.GetCommonInfo().taggd_sz.SetPrevFree(true);
        }

        info = bl_view.GetFreeBlockInfo();
        *info.block_sz = info.common_info.taggd_sz.GetLen();
    }
};


template <typename T, typename SzWrapper>
class StackAllocatorT {
public:
    template<typename _T, typename _SzWrapper>
    friend class StackAllocatorT;


    static constexpr size_t kSz = SzWrapper::value;
    using value_type = T;
    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;

    StackAllocatorT(StackStorage<kSz>& stor) : stor_(&stor) {
    }

    template<typename _T>
    StackAllocatorT(const StackAllocatorT<_T, SzWrapper>& src) : stor_(src.stor_) {}

    T* allocate(size_t cnt) {
        return reinterpret_cast<T*>(stor_->do_allocate(cnt * sizeof(T), alignof(T)));
    }

    void deallocate(void* ptr, size_t cnt) {
        stor_->do_deallocate(ptr, cnt * sizeof(T));
    }

    bool operator==(const StackAllocatorT&) const = default;

private:
    StackStorage<kSz>* stor_;
};

// trick for rebind to work
template <typename T, size_t Sz>
using StackAllocator = StackAllocatorT<T, std::integral_constant<size_t, Sz>>;
