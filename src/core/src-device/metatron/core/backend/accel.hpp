#pragma once

namespace mttr::core {

template<auto F>
auto intersect(std::source_location) noexcept -> uptr
    requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn> {
    return 0;
}

}
