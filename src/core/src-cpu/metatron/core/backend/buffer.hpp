#pragma once
#include <bit>
#include <new>

namespace mtt::core {

template<typename T, heap h, usize alignment, bool unique>
buffer<T, h, alignment, unique>::~buffer() noexcept requires(unique) {
    auto constexpr align = std::bit_ceil(max(alignment, alignof(T)));
    if (ptr) ::operator delete((void*)ptr, std::align_val_t{align});
    ptr = nullptr;
}

template<typename T, heap h, usize alignment, bool unique>
buffer<T, h, alignment, unique>::buffer(usize size) noexcept requires(unique) {
    if (size == 0) return;
    auto constexpr align = std::bit_ceil(max(alignment, alignof(T)));
    ptr = (T*)::operator new(size * sizeof(T), std::align_val_t{align});
}

template<typename T, heap h, usize alignment, bool unique>
buffer<T, h, alignment, unique>::buffer(buffer&& rhs) noexcept requires(unique) {
    *this = std::move(rhs);
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::operator=(buffer&& rhs) noexcept -> buffer& requires(unique) {
    if (this == &rhs) return *this;
    auto constexpr align = std::bit_ceil(max(alignment, alignof(T)));
    if (ptr) ::operator delete((void*)ptr, std::align_val_t{align});
    ptr = rhs.ptr;
    rhs.ptr = nullptr;
    return *this;
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::operator[](usize idx) const noexcept -> T const& {
    return ptr[idx];
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::operator[](usize idx) noexcept -> T& {
    return ptr[idx];
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::map() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    return *this;
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::unmap() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    return *this;
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::host() const noexcept -> T* requires(h == heap::twin) {
    return ptr;
}

}
