#pragma once
#include <metatron/core/infra/type.hpp>

namespace mtt::core::subgroup {

auto size() noexcept -> u32;
auto elect() noexcept -> bool;
auto ballot(bool value) noexcept -> u64;
template<typename T>
auto broadcast(T value, u32 lane) noexcept -> T;
template<typename T>
auto shuffle(T value, u32 lane) noexcept -> T;
template<typename T>
auto min(T value) noexcept -> T;
template<typename T>
auto max(T value) noexcept -> T;
template<typename T>
auto sum(T value) noexcept -> T;
template<typename T>
auto prefix(T value) noexcept -> T;

}

#include <metatron/core/backend/subgroup.hpp>
