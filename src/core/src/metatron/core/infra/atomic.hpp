#pragma once
#include <metatron/core/infra/type.hpp>

namespace mtt::core::atomic {

template<typename T>
auto load(T const& dst) noexcept -> T;
template<typename T>
auto store(T& dst, T value) noexcept -> void;
template<typename T>
auto exchange(T& dst, T value) noexcept -> T;
template<typename T>
auto compare_exchange(T& dst, T expected, T desired) noexcept -> T;

template<typename T>
auto add(T& dst, T value) noexcept -> T;
template<typename T>
auto sub(T& dst, T value) noexcept -> T;
template<typename T>
auto min(T& dst, T value) noexcept -> T;
template<typename T>
auto max(T& dst, T value) noexcept -> T;

}

#include <metatron/core/backend/atomic.hpp>
