#pragma once
#include <metatron/core/stl/filesystem.hpp>

namespace mttr::render {

struct Renderer final {
    auto render(core::path const& path, core::path const& output = "./result.exr") noexcept -> void;
};

}
