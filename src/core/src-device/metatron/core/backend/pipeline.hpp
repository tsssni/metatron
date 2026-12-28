#pragma once

namespace mttr::core {

struct pipenc::contents final {};

template<auto F, typename C>
auto pipenc::dispatch(C const&, u32, std::source_location) noexcept -> void requires dispatchable<F, C, u32> {}

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv2, std::source_location) noexcept -> void requires dispatchable<F, C, uv2> {}

template<auto F, typename C>
auto pipenc::dispatch(C const&, uv3, std::source_location) noexcept -> void requires dispatchable<F, C, uv3> {}

}
