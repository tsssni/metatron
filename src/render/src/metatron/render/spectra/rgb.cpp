#include <metatron/render/spectra/rgb.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/math/polynomial.hpp>

namespace mttr::render {

using Spectrum_Type = Color_Space::Spectrum_Type;

namespace {

struct Coord final {
    bool valid = false;
    usize maxc = 0;
    fv3 p{};
};

auto locate(Rgb_Spectrum& out, fv3 rgb, Spectrum_Type type, Color_Space const* cs) noexcept -> Coord {
    out.illuminant = type == Spectrum_Type::illuminant ? cs->illuminant : nullptr;

    if (type == Spectrum_Type::albedo) {
        rgb = core::clamp(rgb, fv3{0.f}, fv3{1.f});
        out.s = 1.f;
    } else {
        rgb = core::max(rgb, fv3{0.f});
        out.s = 2.f * core::max(rgb);
        if (out.s <= 0.f) {
            out.s = 0.f;
            out.c = fv3{0.f};
            return {};
        }
        rgb = rgb / out.s;
    }
    out.s /= type == Spectrum_Type::illuminant ? cs->illuminant_Y_integral : 1.f;

    if (core::constant(rgb)) {
        auto v = 0.f;
        if (rgb[0] <= 1e-12f) v = -1e6f;
        else if (rgb[0] >= 1.f) v = 1e6f;
        else v = (rgb[0] - 0.5f) / core::pow<1, 2>(rgb[0] * (1.f - rgb[0]));
        out.c = fv3{v, 0.f, 0.f};
        return {};
    }

    auto inv_smoothstep = [](f32 x) noexcept -> f32 { return 0.5f - core::sin(core::asin(core::clamp(1.f - 2.f * x, -1.f, 1.f)) / 3.f); };
    auto maxc = core::maxi(rgb);
    auto z = rgb[maxc];
    auto x = rgb[(maxc + 1) % 3] / z;
    auto y = rgb[(maxc + 2) % 3] / z;
    auto zz = inv_smoothstep(inv_smoothstep(z));
    return {true, maxc, fv3{x, y, zz}};
}

}

Rgb_Spectrum::Rgb_Spectrum(Descriptor const& d) noexcept {
    auto* cs = twinv<Color_Space>{(Color_Space*)d.color_space}.host();
    auto [valid, maxc, p] = locate(*this, d.rgb, d.type, cs);
    if (!valid) return;

    p = p * f32(cs->res - 1);
    auto xi = core::clamp(i32(p[0]), 0, cs->res - 2);
    auto yi = core::clamp(i32(p[1]), 0, cs->res - 2);
    auto zi = core::clamp(i32(p[2]), 0, cs->res - 2);
    auto dx = p[0] - f32(xi);
    auto dy = p[1] - f32(yi);
    auto dz = p[2] - f32(zi);
    auto co = [&](i32 ox, i32 oy, i32 oz) {
        auto idx = (maxc * cs->res + zi + oz) * cs->res + yi + oy;
        return core::shrink(cs->host[idx * cs->res + xi + ox]);
    };
    c = core::lerp(
        core::lerp(core::lerp(co(0, 0, 0), co(1, 0, 0), dx), core::lerp(co(0, 1, 0), co(1, 1, 0), dx), dy),
        core::lerp(core::lerp(co(0, 0, 1), co(1, 0, 1), dx), core::lerp(co(0, 1, 1), co(1, 1, 1), dx), dy),
        dz
    );
}

Rgb_Spectrum::Rgb_Spectrum(fv3 const& rgb, Spectrum_Type type, Color_Space const* cs) noexcept {
    auto [valid, maxc, p] = locate(*this, rgb, type, cs);
    if (!valid) return;

    auto res = f32(cs->res);
    auto u = (p[0] * (res - 1.f) + 0.5f) / res;
    auto v = (p[1] * (res - 1.f) + 0.5f) / res;
    auto w = (f32(maxc) * res + p[2] * (res - 1.f) + 0.5f) / (3.f * res);
    c = core::shrink(cs->table[fv3{u, v, w}]);
}

auto Rgb_Spectrum::operator()(fv4 const& lambda) const noexcept -> fv4 {
    auto x = core::foreach([&](f32 l, auto) noexcept { return core::polynomial(l, c); }, lambda);
    auto v = s * (0.5f + x / (2.f * core::pow<1, 2>(1.f + core::pow<2>(x))));
    if (illuminant) v *= lambda & *illuminant;
    return v;
}

}
