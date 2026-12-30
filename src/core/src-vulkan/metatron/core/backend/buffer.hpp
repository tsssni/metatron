#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/stl/print.hpp>
#include <algorithm>

namespace mttr::core {

namespace vkbuf {

struct pool;

struct slice final {
    VkBuffer device = VK_NULL_HANDLE;
    VkBuffer host = VK_NULL_HANDLE;
    usize offset = 0;
    u64 bda = 0;
    byte* mapped = nullptr;

    explicit operator bool() const noexcept { return device != VK_NULL_HANDLE; }
};

auto init(vkctx& ctx) noexcept -> void;
auto clear(vkctx& ctx) noexcept -> void;
auto create(vkctx& ctx, usize size, usize alignment, heap h) noexcept -> slice;
auto create(usize size, usize alignment, heap h) noexcept -> slice;
auto alloc(usize size, usize alignment, heap h) noexcept -> void*;
auto free(u64 addr, heap h = heap::device) noexcept -> void;
auto map(u64 addr) noexcept -> void*;
auto unmap(u64 addr) noexcept -> u64;
auto locate(u64 addr, heap h = heap::device) noexcept -> slice;

}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::destroy() noexcept -> void requires(unique) {
    if (!ptr) return;
    vkbuf::free(u64(uptr(ptr)), h);
    ptr = nullptr;
}

template<typename T, heap h, bool unique>
buffer<T, h, unique>::buffer(usize size, std::align_val_t align) noexcept requires(unique) {
    if (size == 0) return;
    ptr = (T*)vkbuf::alloc(size * sizeof(T), std::max(usize(align), alignof(T)), h);
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::map() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    if (ptr) ptr = (T*)vkbuf::map(u64(uptr(ptr)));
    return *this;
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::unmap() noexcept -> buffer& requires(h != heap::device && h != heap::host) {
    if (ptr) ptr = (T*)uptr(vkbuf::unmap(u64(uptr(ptr))));
    return *this;
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::host() const noexcept -> T* requires(h == heap::twin) {
    return ptr ? (T*)vkbuf::map(u64(uptr(ptr))) : nullptr;
}

}
