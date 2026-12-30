#pragma once
#include <metatron/core/infra/vector.hpp>
#include <algorithm>
#include <concepts>
#include <new>
#include <span>
#include <utility>

namespace mttr::core {

enum struct heap : u8 {
    device,
    host,
    coherent,
    readback,
    twin,
};

template<typename T, heap h, bool unique>
struct buffer final {
    T* ptr = nullptr;

    buffer() noexcept = default;
    buffer(buffer const&) noexcept requires(!unique) = default;
    auto operator=(buffer const&) noexcept -> buffer& requires(!unique) = default;
    ~buffer() noexcept requires(!unique) = default;
    ~buffer() noexcept requires(unique);

    template<bool rhs_unique>
    buffer(buffer<T, h, rhs_unique> const& rhs) noexcept requires(!unique && rhs_unique);
    buffer(T* p) noexcept requires(!unique);

    buffer(usize size, std::align_val_t align = std::align_val_t{alignof(T)}) noexcept requires(unique);
    buffer(usize size, T const& value, std::align_val_t align = std::align_val_t{alignof(T)}) noexcept requires(unique && h != heap::device && h != heap::readback);
    template<typename U, usize extent>
    buffer(std::span<U, extent> data, std::align_val_t align = std::align_val_t{alignof(T)}) noexcept requires(unique && h != heap::device && h != heap::readback);

    buffer(buffer const&) requires(unique) = delete;
    buffer(buffer&& rhs) noexcept requires(unique);
    auto operator=(buffer const&) -> buffer& requires(unique) = delete;
    auto operator=(buffer&& rhs) noexcept -> buffer& requires(unique);

    auto operator[](usize idx) const noexcept -> T const&;
    auto operator[](usize idx) noexcept -> T&;
    auto operator+(i64 offset) const noexcept -> buffer<T, h, false>;
    auto operator-(i64 offset) const noexcept -> buffer<T, h, false>;

    explicit operator u64() const noexcept;
    explicit operator bool() const noexcept;

    auto map() noexcept -> buffer& requires(h != heap::device && h != heap::host);
    auto unmap() noexcept -> buffer& requires(h != heap::device && h != heap::host);
    auto host() const noexcept -> T* requires(h == heap::twin);
    auto destroy() noexcept -> void requires(unique);
};

template<typename T, heap h, bool unique>
buffer<T, h, unique>::buffer(usize size, T const& value, std::align_val_t align) noexcept requires(unique && h != heap::device && h != heap::readback)
: buffer(size, align) {
    if constexpr (h != heap::host) map();
    std::fill_n(ptr, size, value);
    if constexpr (h != heap::host) unmap();
}

template<typename T, heap h, bool unique>
template<typename U, usize extent>
buffer<T, h, unique>::buffer(std::span<U, extent> data, std::align_val_t align) noexcept requires(unique && h != heap::device && h != heap::readback)
: buffer(data.size(), align) {
    if constexpr (h != heap::host) map();
    std::ranges::copy(data, ptr);
    if constexpr (h != heap::host) unmap();
}

template<typename T, heap h, bool unique>
template<bool rhs_unique>
buffer<T, h, unique>::buffer(buffer<T, h, rhs_unique> const& rhs) noexcept requires(!unique && rhs_unique)
: ptr(rhs.ptr) {}

template<typename T, heap h, bool unique>
buffer<T, h, unique>::buffer(T* p) noexcept requires(!unique)
: ptr(p) {}

template<typename T, heap h, bool unique>
buffer<T, h, unique>::~buffer() noexcept requires(unique) { destroy(); }

template<typename T, heap h, bool unique>
buffer<T, h, unique>::buffer(buffer&& rhs) noexcept requires(unique)
: ptr(std::exchange(rhs.ptr, nullptr)) {}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::operator=(buffer&& rhs) noexcept -> buffer& requires(unique) {
    if (this == &rhs) return *this;
    destroy();
    ptr = std::exchange(rhs.ptr, nullptr);
    return *this;
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::operator[](usize idx) const noexcept -> T const& { return ptr[idx]; }

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::operator[](usize idx) noexcept -> T& { return ptr[idx]; }

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::operator+(i64 offset) const noexcept -> buffer<T, h, false> {
    return buffer<T, h, false>{(T*)(uptr(ptr) + uptr(offset) * sizeof(T))};
}

template<typename T, heap h, bool unique>
auto buffer<T, h, unique>::operator-(i64 offset) const noexcept -> buffer<T, h, false> {
    return buffer<T, h, false>{(T*)(uptr(ptr) - uptr(offset) * sizeof(T))};
}

template<typename T, heap h, bool unique>
buffer<T, h, unique>::operator u64() const noexcept { return u64(ptr); }
template<typename T, heap h, bool unique>
buffer<T, h, unique>::operator bool() const noexcept { return ptr != nullptr; }

struct slice final {
    usize offset = 0;
    usize size = 0;

    explicit operator bool() const noexcept { return size > 0; }
};

template<typename B>
struct span final {
    B buffer{};
    usize size = 0;

    auto operator[](usize idx) const noexcept -> decltype(auto) { return buffer[idx]; }
    auto operator[](usize idx) noexcept -> decltype(auto) { return buffer[idx]; }
    auto operator+(i64 offset) const noexcept { return span<decltype(buffer + offset)>{buffer + offset, size - usize(offset)}; }
    auto operator-(i64 offset) const noexcept { return span<decltype(buffer - offset)>{buffer - offset, size + usize(offset)}; }

    explicit operator u64() const noexcept { return u64(buffer); }
    explicit operator bool() const noexcept { return bool(buffer) && size > 0; }

    template<typename V>
    requires std::convertible_to<B const&, V> && (!std::same_as<V, B>)
    operator span<V>() const noexcept { return {buffer, size}; }
};

template<typename B>
span(B, usize) -> span<B>;
template<typename T, heap h>
span(buffer<T, h, true>&, usize) -> span<buffer<T, h, false>>;
template<typename T, heap h>
span(buffer<T, h, true> const&, usize) -> span<buffer<T, h, false>>;
template<typename T, heap h>
span(buffer<T, h, true>&&, usize) -> span<buffer<T, h, true>>;

template<typename B>
concept pointer = requires(B const* p) {
    []<typename T, heap h>(buffer<T, h, false> const*) {}(p);
};

template<typename S>
concept dual = requires(S const* p) {
    []<typename T, bool unique>(span<buffer<T, heap::twin, unique>> const*) {}(p);
};

template<typename S>
concept contiguous = requires(S const* p) {
    []<typename T, heap h, bool unique>(span<buffer<T, h, unique>> const*) {}(p);
};

}

namespace mttr {

template<typename T, core::heap h = core::heap::coherent>
using buf = core::buffer<T, h, true>;

template<typename T, core::heap h = core::heap::coherent>
using bufv = core::buffer<T, h, false>;

template<typename T>
using dvb = core::buffer<T, core::heap::device, true>;

template<typename T>
using dvbv = core::buffer<T, core::heap::device, false>;

template<typename T>
using hsb = core::buffer<T, core::heap::host, true>;

template<typename T>
using hsbv = core::buffer<T, core::heap::host, false>;

template<typename T>
using twin = core::buffer<T, core::heap::twin, true>;

template<typename T>
using twinv = core::buffer<T, core::heap::twin, false>;

}

#include <metatron/core/backend/buffer.hpp>
