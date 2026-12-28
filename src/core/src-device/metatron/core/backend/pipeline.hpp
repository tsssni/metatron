#pragma once

namespace mttr::core {

struct pipenc::contents final {};

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv3, uv3, std::source_location) noexcept -> void requires std::invocable<decltype(F), C&, invocation> {}

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv3, std::source_location) noexcept -> void requires std::invocable<decltype(F), C&, invocation> {}

}
