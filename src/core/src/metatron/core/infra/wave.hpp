#pragma once
#include <metatron/core/infra/type.hpp>

namespace mtt::core::wave {

auto size() noexcept -> u32;
auto elect() noexcept -> bool;
template<typename T>
auto max(T value) noexcept -> T;
template<typename T>
auto sum(T value) noexcept -> T;

}

#include <metatron/core/backend/wave.hpp>
