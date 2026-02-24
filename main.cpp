#include <chrono>


#include "stack_allocator.hpp"

#include <iostream>
#include <list>
#include <memory>
#include <vector>
constexpr size_t kSz = 3ull * 1024 * 1024 * 1024;
auto my_alloc = std::make_unique<StackStorage<kSz>>();

template<typename AllocT>
auto Test(std::list<int, AllocT> list) {
    auto beg = std::chrono::steady_clock::now();
    std::vector<typename decltype(list)::iterator> vec;
    for (int i = 0; i < 10'000'000; ++i) {
        if (rand() % 2 != 0 || vec.empty()) {
            list.push_front(1);
            vec.push_back(list.begin());
        } else {
            int idx = rand() % vec.size();
            list.erase(vec[idx]);
            std::swap(vec[idx], vec.back());
            vec.pop_back();
        }
    }

    auto end = std::chrono::steady_clock::now();
    std::cout << __PRETTY_FUNCTION__ << " : " << std::chrono::duration_cast<std::chrono::milliseconds>(end - beg) << std::endl;
    return end - beg;
}

int main() {
    auto s = Test(std::list<int, std::allocator<int>>{});
    auto my = Test(std::list<int, StackAllocator<int, kSz>>(*my_alloc));
    std::cout << float(std::chrono::duration_cast<std::chrono::nanoseconds>(s).count()) / std::chrono::duration_cast<std::chrono::nanoseconds>(my).count() << std::endl;

    return 0;
}
