#pragma once
#include <metatron/core/infra/lib.hpp>
#include <string_view>

namespace mttr::core {

auto hit_group_id(std::string_view key) noexcept -> uptr;

template<auto F>
auto intersect(std::source_location loc) noexcept -> uptr requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn> {
    return hit_group_id(archive::key<F>(loc));
}

}
