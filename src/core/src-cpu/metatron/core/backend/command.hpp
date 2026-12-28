#pragma once
#include <metatron/core/stl/function.hpp>
#include <tuple>
#include <vector>

namespace mttr::core {

struct recorder::contents final {
    queue* q = nullptr;
    std::vector<std::tuple<timeline*, u64>> waits;
    std::vector<function<void() noexcept>> commands;
    std::vector<function<void() noexcept>> retained;
};

template<typename... Ts>
auto recorder::retain(Ts&&... resources) noexcept -> void {
    if constexpr (sizeof...(Ts) > 0)
        impl->retained.emplace_back([... r = std::forward<Ts>(resources)]() noexcept {});
}

}
