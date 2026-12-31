#include <metatron/render/spectra/color-space.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>

namespace mttr::render {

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
    file.read((char*)&res, sizeof(i32));
    auto n = usize(res);
    auto texels = n * n * n * 3uz;
    scale = n;
    host = texels;
    file.read((char*)scale.host(), n * sizeof(f32));
    file.read((char*)host.ptr, texels * sizeof(fv4));
    file.close();

    table.update(VK_FORMAT_R32G32B32A32_SFLOAT, {u32(n), u32(n), u32(n * 3uz)}, recorder);
    auto enc = core::memonc{recorder};
    enc.synchronize(core::span{scale, n});
    enc.copy(core::span{host, texels}, table);
}

}
