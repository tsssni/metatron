#pragma once
#include <metatron/render/spectra/blackbody.hpp>
#include <metatron/render/spectra/constant.hpp>
#include <metatron/render/spectra/discrete.hpp>
#include <metatron/render/spectra/rgb.hpp>
#include <metatron/render/spectra/visible.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::render {

struct Spectrum final : core::protocol<Constant_Spectrum, Rgb_Spectrum, Blackbody_Spectrum, Visible_Spectrum, Discrete_Spectrum> {
    using protocol::protocol;

    auto operator()(fv4 const& lambda) const noexcept -> fv4;
};

template<typename Func, typename... Args>
auto constexpr visit(Func f, Args&&... lambda) noexcept -> fv4 requires(std::same_as<std::decay_t<Args>, fv4> && ...) {
    if ((core::constant(lambda) && ...)) return fv4{f(lambda[0]..., 0)};
    else return core::foreach(f, lambda...);
}

}

namespace mttr {

auto constexpr operator&(fv4 const& lambda, auto const& s) noexcept -> fv4 {
    if constexpr (requires { s(lambda); }) return s(lambda);
    else return core::foreach([&](f32 l, auto) noexcept { return s(l); }, lambda);
}

}

namespace mttr::render {

auto inline Spectrum::operator()(fv4 const& lambda) const noexcept -> fv4 {
    return visit([&](auto* p) noexcept { return lambda & *p; });
}

}
