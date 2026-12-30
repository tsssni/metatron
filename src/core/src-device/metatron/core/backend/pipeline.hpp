#pragma once

namespace mttr::core {

namespace device::pipeline {

[[mttr::builtin]] auto invoke(void const* table, u32 idx, void* payload) noexcept -> void;

}

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&&, Args&&... args) const noexcept -> void {
    device::pipeline::invoke(table<F>().data(), u32(index()), &args...);
}

struct pipenc::contents final {};

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const&, u32, std::source_location) noexcept -> void requires dispatchable<F, C, u32> {}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const&, uv2, std::source_location) noexcept -> void requires dispatchable<F, C, uv2> {}

template<auto F, typename... Ts, typename C>
auto pipenc::dispatch(C const&, uv3, std::source_location) noexcept -> void requires dispatchable<F, C, uv3> {}

}
