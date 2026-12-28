#pragma once

namespace mttr::core::subgroup {

auto inline size() noexcept -> u32 { return 1u; }
auto inline elect() noexcept -> bool { return true; }
auto inline ballot(bool value) noexcept -> u64 { return u64(value); }

template<typename T>
auto broadcast(T value, u32 lane) noexcept -> T { return value; }

template<typename T>
auto shuffle(T value, u32 lane) noexcept -> T { return value; }

template<typename T>
auto min(T value) noexcept -> T { return value; }

template<typename T>
auto max(T value) noexcept -> T { return value; }

template<typename T>
auto sum(T value) noexcept -> T { return value; }

template<typename T>
auto prefix(T value) noexcept -> T { return T(0); }

}
