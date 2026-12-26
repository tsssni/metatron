#include <metatron/render/spectra/color-space.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>

namespace mtt::render {

Color_Space::Color_Space(Descriptor const& d, core::recorder& recorder) noexcept
: illuminant(d.illuminant), illuminant_Y_integral(d.illuminant_Y_integral) {
    auto& rgbw = d.rgbw;
    auto path = d.path;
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
    auto c = w | inv_rgb;
    this->to_XYZ = fm33{c[0], c[1], c[2]} | prims;
    from_XYZ = core::inverse(this->to_XYZ);

    auto coeff = core::filesystem::find(path);
    auto file = std::ifstream{coeff, std::ios::binary};

    auto header = std::string(4, '\0');
    if (!file.read(header.data(), 4) || header != "SPEC")
        core::abort("{} coefficient has wrong header", path);
    file.read((char*)&table_res, sizeof(i32));
    auto scale_size = usize(table_res);
    auto table_size = scale_size * scale_size * scale_size * 3uz * 3uz;
    scale = scale_size;
    table = table_size;
    file.read((char*)scale.host(), scale_size * sizeof(f32));
    file.read((char*)table.host(), table_size * sizeof(f32));
    file.close();

    auto enc = core::memonc{recorder};
    enc.synchronize(core::span{twinv<f32>{scale}, scale_size});
    enc.synchronize(core::span{twinv<f32>{table}, table_size});
}

}
