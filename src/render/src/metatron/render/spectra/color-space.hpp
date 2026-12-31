#pragma once
#include <metatron/render/spectra/discrete.hpp>
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/infra/protocol.hpp>

namespace mttr::render {

struct Color_Space final {
    enum struct Spectrum_Type {
        albedo,
        unbounded,
        illuminant,
    };

    struct Descriptor final {
        std::string_view path{};
        fm42 rgbw{};
        Discrete_Spectrum* illuminant{};
        f32 illuminant_Y_integral = 0.f;
    };

    fm33 from_XYZ;
    fm33 to_XYZ;
    Discrete_Spectrum* illuminant;
    f32 illuminant_Y_integral;

    ft3 table;
    i32 res;
    twin<f32> scale;
    hsb<fv4> host;

    Color_Space(Descriptor const& d, core::recorder& recorder) noexcept;
};

}
