#pragma once

namespace mtt::core::wave {

auto inline size() noexcept -> u32 { return 1u; }
auto inline elect() noexcept -> bool { return true; }

template<typename T>
auto max(T value) noexcept -> T { return value; }

template<typename T>
auto sum(T value) noexcept -> T { return value; }

}
