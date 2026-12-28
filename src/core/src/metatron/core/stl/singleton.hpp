#pragma once

namespace mttr::core {

template<typename T, bool local = false>
struct singleton {
    singleton() noexcept = default;
    singleton(singleton const&) = delete;
    singleton(singleton&&) = delete;
    auto operator=(singleton const&) -> singleton& = delete;
    auto operator=(singleton&&) -> singleton& = delete;

    auto static instance() noexcept -> T&;
};

template<typename T, bool local>
auto singleton<T, local>::instance() noexcept -> T& {
    if constexpr (local) {
        T thread_local instance;
        return instance;
    } else {
        T static instance;
        return instance;
    }
}

}
