#include <metatron/render/spectra/color-space.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>

namespace mtt::render {

Color_Space::Color_Space(
    std::string_view path,
    fm42 const& rgbw,
    Discrete_Spectrum* illuminant,
    f32 illuminant_Y_integral
) noexcept
: illuminant(illuminant), illuminant_Y_integral(illuminant_Y_integral) {
    auto xyY_to_XYZ = [](fv3 const& xyY) noexcept -> fv3 {
        auto [x, y, Y] = xyY;
        return {x * Y / y, Y, (1.f - x - y) * Y / y};
    };

    // project color primaries and white point to Y=1
    auto w = xyY_to_XYZ({rgbw[3], 1.f});

    auto prims = core::transpose(fm33{
        xyY_to_XYZ({rgbw[0], 1.f}),
        xyY_to_XYZ({rgbw[1], 1.f}),
        xyY_to_XYZ({rgbw[2], 1.f}),
    });
    auto inv_rgb = core::inverse(prims);
    auto c = inv_rgb | w;
    this->to_XYZ = prims | fm33{c[0], c[1], c[2]};
    from_XYZ = core::inverse(this->to_XYZ);

    auto coeff = core::filesystem::find(path);
    auto file = std::ifstream{coeff, std::ios::binary};

    auto header = std::string(4, '\0');
    if (!file.read(header.data(), 4) || header != "SPEC")
        core::abort("{} coefficient has wrong header", path);
    file.read((char*)&table_res, sizeof(i32));
    scale = table_res;
    table = table_res * table_res * table_res * 3 * 3;

    scale.map();
    table.map();
    file.read((char*)scale.ptr, (usize)table_res * sizeof(f32));
    file.read((char*)table.ptr, (usize)table_res * table_res * table_res * 3 * 3 * sizeof(f32));
    scale.unmap();
    table.unmap();
    file.close();
}

}
