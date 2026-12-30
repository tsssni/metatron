#pragma once
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::destroy() noexcept -> void requires(unique) {
    ptr = nullptr;
}

template<typename T, heap h, usize alignment, bool unique>
buffer<T, h, alignment, unique>::buffer(usize size) noexcept requires(unique) {
    if (size == 0) return;
    abort("vulkan buffer not implemented yet");
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::map() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    abort("vulkan buffer::map not implemented yet");
    return *this;
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::unmap() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    abort("vulkan buffer::unmap not implemented yet");
    return *this;
}

template<typename T, heap h, usize alignment, bool unique>
auto buffer<T, h, alignment, unique>::host() const noexcept -> T* requires(h == heap::twin) {
    abort("vulkan buffer::host not implemented yet");
    return nullptr;
}

}
