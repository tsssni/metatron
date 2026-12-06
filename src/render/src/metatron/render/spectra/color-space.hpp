#pragma once
#include <metatron/render/spectra/discrete.hpp>
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/stl/protocol.hpp>

namespace mtt::render {

struct [[mtt::reflection]] Color_Space final {
    enum struct Spectrum_Type {
        albedo,
        unbounded,
        illuminant,
    };

    fm33 from_XYZ;
    fm33 to_XYZ;
    Discrete_Spectrum* illuminant;

    i32 table_res;
    f32 illuminant_Y_integral;
    buf<f32> scale;
    buf<f32> table;

    Color_Space(
        std::string_view path,
        fm42 const& rgbw,
        Discrete_Spectrum* illuminant,
        f32 illuminant_Y_integral
    ) noexcept;
};

}
