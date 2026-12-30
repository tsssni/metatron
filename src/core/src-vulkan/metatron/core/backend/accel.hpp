#pragma once
#include <metatron/core/backend/vulkan.hpp>
#include <metatron/core/infra/lib.hpp>
#include <string_view>

namespace mttr::core {

namespace vkacc {

struct pool;

auto init(vkctx& ctx) noexcept -> void;
auto clear(vkctx& ctx) noexcept -> void;
auto hit_group(std::string_view key) noexcept -> uptr;

}

template<auto F>
auto intersect(std::source_location loc) noexcept -> uptr requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn> {
    return vkacc::hit_group(archive::key<F>(loc));
}

}
