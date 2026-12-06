#pragma once
#include <metatron/core/stl/filesystem.hpp>

namespace mtt::render {

struct Renderer final {
    auto render(core::path const& path, core::path const& output = "./result.exr") noexcept -> void;
};

}
