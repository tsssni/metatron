#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mtt::core {

namespace device::atomic {

auto fence(u32 order) noexcept -> void;
template<typename T>
auto load(T const* dst, u32 order) noexcept -> T;
template<typename T>
auto store(T* dst, T value, u32 order) noexcept -> void;
template<typename T>
auto exchange(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
auto cas(T* dst, T expected, T desired, u32 order) noexcept -> T;
template<typename T>
auto add(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
auto sub(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
auto fmin(T* dst, T value) noexcept -> T;
template<typename T>
auto smin(T* dst, T value) noexcept -> T;
template<typename T>
auto umin(T* dst, T value) noexcept -> T;
template<typename T>
auto fmax(T* dst, T value) noexcept -> T;
template<typename T>
auto smax(T* dst, T value) noexcept -> T;
template<typename T>
auto umax(T* dst, T value) noexcept -> T;

}

namespace atomic {

auto inline fence(std::memory_order o) noexcept -> void { device::atomic::fence(u32(o)); }

template<typename T>
auto load(T const& dst, std::memory_order o) noexcept -> T { return device::atomic::load(&dst, u32(o)); }

template<typename T>
auto store(T& dst, T value, std::memory_order o) noexcept -> void { device::atomic::store(&dst, value, u32(o)); }

template<typename T>
auto exchange(T& dst, T value, std::memory_order o) noexcept -> T { return device::atomic::exchange(&dst, value, u32(o)); }

template<typename T>
auto compare_exchange(T& dst, T expected, T desired, std::memory_order o) noexcept -> T {
    return device::atomic::cas(&dst, expected, desired, u32(o));
}

template<typename T>
auto add(T& dst, T value, std::memory_order o) noexcept -> T { return device::atomic::add(&dst, value, u32(o)); }

template<typename T>
auto sub(T& dst, T value, std::memory_order o) noexcept -> T { return device::atomic::sub(&dst, value, u32(o)); }

template<typename T>
auto min(T& dst, T value) noexcept -> T {
    if constexpr (floating_point<T>) return device::atomic::fmin(&dst, value);
    else if constexpr (std::signed_integral<T>) return device::atomic::smin(&dst, value);
    else return device::atomic::umin(&dst, value);
}

template<typename T>
auto max(T& dst, T value) noexcept -> T {
    if constexpr (floating_point<T>) return device::atomic::fmax(&dst, value);
    else if constexpr (std::signed_integral<T>) return device::atomic::smax(&dst, value);
    else return device::atomic::umax(&dst, value);
}

}

}
