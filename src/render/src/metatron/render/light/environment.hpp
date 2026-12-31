#pragma once
#include <metatron/render/light/interaction.hpp>
#include <metatron/render/texture/image.hpp>
#include <metatron/core/distribution/piecewise.hpp>
#include <metatron/core/infra/command.hpp>
#include <string_view>

namespace mttr::render {

struct Environment_Light final {
    struct Descriptor final {
        std::string_view path{};
        Color_Space const* color_space{};
    };

    Image_Spectrum_Texture env_map{};
    core::Piecewise_Distribution distr{};

    Environment_Light() noexcept = default;
    Environment_Light(Descriptor const& d, core::recorder& recorder) noexcept;
    Environment_Light(Image_Spectrum_Texture env_map, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
