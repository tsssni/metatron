#pragma once
#include <atomic>

namespace mtt::core::atomic {

template<typename T>
auto load(T const& dst) noexcept -> T {
    return std::atomic_ref<T>{*(T*)&dst}.load(std::memory_order::relaxed);
}

template<typename T>
auto store(T& dst, T value) noexcept -> void {
    std::atomic_ref<T>{dst}.store(value, std::memory_order::relaxed);
}

template<typename T>
auto exchange(T& dst, T value) noexcept -> T {
    return std::atomic_ref<T>{dst}.exchange(value, std::memory_order::relaxed);
}

template<typename T>
auto compare_exchange(T& dst, T expected, T desired) noexcept -> T {
    std::atomic_ref<T>{dst}.compare_exchange_strong(expected, desired, std::memory_order::relaxed);
    return expected;
}

template<typename T>
auto add(T& dst, T value) noexcept -> T {
    return std::atomic_ref<T>{dst}.fetch_add(value, std::memory_order::relaxed);
}

template<typename T>
auto sub(T& dst, T value) noexcept -> T {
    return std::atomic_ref<T>{dst}.fetch_sub(value, std::memory_order::relaxed);
}

template<typename T>
auto min(T& dst, T value) noexcept -> T {
    auto ref = std::atomic_ref<T>{dst};
    auto cur = ref.load(std::memory_order::relaxed);
    while (value < cur && !ref.compare_exchange_weak(cur, value, std::memory_order::relaxed)) {}
    return cur;
}

template<typename T>
auto max(T& dst, T value) noexcept -> T {
    auto ref = std::atomic_ref<T>{dst};
    auto cur = ref.load(std::memory_order::relaxed);
    while (value > cur && !ref.compare_exchange_weak(cur, value, std::memory_order::relaxed)) {}
    return cur;
}

}
