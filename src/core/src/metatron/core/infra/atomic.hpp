#pragma once
#include <metatron/core/infra/type.hpp>
#include <atomic>

namespace mtt::core::atomic {

auto fence(std::memory_order o = std::memory_order::acq_rel) noexcept -> void;

template<typename T>
auto load(T const& dst, std::memory_order o = std::memory_order::relaxed) noexcept -> T;
template<typename T>
auto store(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> void;
template<typename T>
auto exchange(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> T;
template<typename T>
auto compare_exchange(T& dst, T expected, T desired, std::memory_order o = std::memory_order::relaxed) noexcept -> T;

template<typename T>
auto add(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> T;
template<typename T>
auto sub(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> T;
template<typename T>
auto min(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> T;
template<typename T>
auto max(T& dst, T value, std::memory_order o = std::memory_order::relaxed) noexcept -> T;

}

#include <metatron/core/backend/atomic.hpp>
