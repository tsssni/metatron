#pragma once
#include <algorithm>
#include <bit>
#include <cstdlib>

namespace mttr::core {

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::destroy() noexcept -> void requires(unique) {
    if (ptr) std::free((void*)ptr);
    ptr = nullptr;
}

template<typename T, heap h, bool unique>
buffer<T, h, unique>::buffer(usize size, std::align_val_t align) noexcept requires(unique) {
    if (size == 0) return;
    auto a = std::bit_ceil(std::max({usize(align), alignof(T), alignof(void*)}));
    auto bytes = (size * sizeof(T) + a - 1uz) / a * a;
    ptr = (T*)std::aligned_alloc(a, bytes);
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::map() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    return *this;
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::unmap() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    return *this;
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::host() const noexcept -> T* requires(h == heap::twin) {
    return ptr;
}

}
