#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/stl/function.hpp>
#include <vector>

namespace mttr::core {

using mtlctx = context::contents;

struct recorder::contents final {
    queue* q = nullptr;
    MTL::CommandBuffer* cmd = nullptr;
    std::vector<function<void() noexcept>> retained{};

    ~contents() noexcept;
};

namespace mtlcmd {

auto retain(recorder& r, function<void() noexcept> fn) noexcept -> void;

}

template<typename... Ts>
auto recorder::retain(Ts&&... resources) noexcept -> void {
    if constexpr (sizeof...(Ts) > 0)
        mtlcmd::retain(*this, [... r = std::forward<Ts>(resources)]() noexcept {});
}

}
