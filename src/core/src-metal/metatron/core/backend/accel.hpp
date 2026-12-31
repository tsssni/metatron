#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/infra/lib.hpp>
#include <string_view>

namespace mttr::core {

namespace mtlacc {

struct pool;

auto init(mtlctx& ctx) noexcept -> void;
auto clear(mtlctx& ctx) noexcept -> void;
auto hit_group(std::string_view key) noexcept -> uptr;

}

template<auto F>
auto intersect(std::source_location loc) noexcept -> uptr requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn> {
    return mtlacc::hit_group(archive::key<F>(loc));
}

}
