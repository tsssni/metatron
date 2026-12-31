#include <metatron/render/spectra/rgb.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/math/polynomial.hpp>
#include <tuple>

namespace mttr::render {

using Spectrum_Type = Color_Space::Spectrum_Type;

namespace {

struct Coord final {
    bool valid = false;
    usize maxc = 0;
    f32 x = 0.f;
    f32 y = 0.f;
    i32 zi = 0;
    f32 dz = 0.f;
};

auto locate(Rgb_Spectrum& out, fv3 rgb, Spectrum_Type type, Color_Space const* cs, f32 const* scale) noexcept -> Coord {
    out.illuminant = type == Spectrum_Type::illuminant ? cs->illuminant : nullptr;

    if (type == Spectrum_Type::albedo) out.s = 1.f;
    else out.s = 2.f * core::max(rgb);
    if (out.s <= 0.f) {
        out.s = 0.f;
        out.c = fv3{0.f};
        return {};
    }
    rgb = rgb / out.s;
    out.s /= type == Spectrum_Type::illuminant ? cs->illuminant_Y_integral : 1.f;

    if (core::constant(rgb)) {
        auto v = 0.f;
        if (rgb[0] <= 0.f) v = core::low<f32>;
        else if (rgb[0] >= 1.f) v = core::high<f32>;
        else v = (rgb[0] - 0.5f) / core::pow<1, 2>(rgb[0] * (1.f - rgb[0]));
        out.c = fv3{v, 0.f, 0.f};
        return {};
    }

    auto maxc = core::maxi(rgb);
    auto z = rgb[maxc];
    auto x = rgb[(maxc + 1) % 3] * (cs->res - 1) / z;
    auto y = rgb[(maxc + 2) % 3] * (cs->res - 1) / z;

    auto lo = 0;
    auto hi = cs->res;
    while (lo < hi) {
        auto mid = (lo + hi) >> 1;
        if (scale[mid] < z) lo = mid + 1;
        else hi = mid;
    }
    auto zi = core::clamp(lo - 1, 0, cs->res - 2);
    auto dz = core::clamp((z - scale[zi]) / (scale[zi + 1] - scale[zi]), 0.f, 1.f);
    return {true, maxc, x, y, zi, dz};
}

}

Rgb_Spectrum::Rgb_Spectrum(Descriptor const& d) noexcept {
    auto* cs = twinv<Color_Space>{(Color_Space*)d.color_space}.host();
    auto [valid, maxc, x, y, zi, dz] = locate(*this, d.rgb, d.type, cs, cs->scale.host());
    if (!valid) return;

    auto xi = core::clamp(i32(x), 0, cs->res - 2);
    auto yi = core::clamp(i32(y), 0, cs->res - 2);
    auto dx = x - xi;
    auto dy = y - yi;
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
    auto [valid, maxc, x, y, zi, dz] = locate(*this, rgb, type, cs, cs->scale.ptr);
    if (!valid) return;

    auto res = f32(cs->res);
    auto u = (core::clamp(x, 0.f, res - 1.f) + 0.5f) / res;
    auto v = (core::clamp(y, 0.f, res - 1.f) + 0.5f) / res;
    auto w = (f32(maxc * cs->res) + f32(zi) + dz + 0.5f) / (3.f * res);
    c = core::shrink(cs->table[fv3{u, v, w}]);
}

auto Rgb_Spectrum::operator()(f32 lambda) const noexcept -> f32 {
    auto sigmoid = [](f32 x) -> f32 {
        if (!core::isvalid(x)) return x < 0.f ? 0.f : 1.f;
        return 0.5f + x / (2.f * core::pow<1, 2>(1.f + core::pow<2>(x)));
    };
    return s * sigmoid(core::polynomial(lambda, c)) * (illuminant ? (*illuminant)(lambda) : 1.f);
}

}
