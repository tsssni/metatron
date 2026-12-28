#pragma once

namespace mttr::core::atomic {

auto inline fence(std::memory_order o) noexcept -> void {
    std::atomic_thread_fence(o);
}

template<typename T>
auto load(T const& dst, std::memory_order o) noexcept -> T {
    return std::atomic_ref<T const>{dst}.load(o);
}

template<typename T>
auto store(T& dst, T value, std::memory_order o) noexcept -> void {
    std::atomic_ref<T>{dst}.store(value, o);
}

template<typename T>
auto exchange(T& dst, T value, std::memory_order o) noexcept -> T {
    return std::atomic_ref<T>{dst}.exchange(value, o);
}

template<typename T>
auto compare_exchange(T& dst, T expected, T desired, std::memory_order o) noexcept -> T {
    std::atomic_ref<T>{dst}.compare_exchange_strong(expected, desired, o);
    return expected;
}

template<typename T>
auto add(T& dst, T value, std::memory_order o) noexcept -> T {
    return std::atomic_ref<T>{dst}.fetch_add(value, o);
}

template<typename T>
auto sub(T& dst, T value, std::memory_order o) noexcept -> T {
    return std::atomic_ref<T>{dst}.fetch_sub(value, o);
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
