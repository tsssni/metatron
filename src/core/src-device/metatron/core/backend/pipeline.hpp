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

template<auto F, typename... Ts, typename C, typename D>
auto pipenc::dispatch(C const&, D, sl) noexcept -> void requires(workgroup<D> && dispatchable<F, C, D>) {}

}
