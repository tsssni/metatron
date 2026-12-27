#pragma once

namespace mtt::core {

template<typename F, typename C>
struct pipenc<F, C>::contents final {};

template<typename F, typename C>
pipenc<F, C>::pipenc(recorder&, F&, C&) noexcept {}

template<typename F, typename C>
pipenc<F, C>::~pipenc() noexcept = default;

template<typename F, typename C>
auto pipenc<F, C>::dispatch(uv3, uv3) noexcept -> void requires std::invocable<F, C&, invocation> {}

template<typename F, typename C>
auto pipenc<F, C>::dispatch(uv3) noexcept -> void requires std::invocable<F, C&, invocation> {}

}
