#pragma once
#include <metatron/render/light/area.hpp>
#include <metatron/render/light/atmosphere.hpp>
#include <metatron/render/light/environment.hpp>
#include <metatron/render/light/infinite.hpp>
#include <metatron/render/light/volume.hpp>

namespace mttr::render {

struct Light final : core::protocol<Area_Light, Volume_Light, Environment_Light, Atmosphere_Light, Infinite_Light> {
    using protocol::protocol;

    auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

auto inline Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    return visit([&](auto* p) noexcept { return (*p)(r, lambda); });
}

auto inline Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    return visit([&](auto* p) noexcept { return p->sample(ctx, u); });
}

template<typename T>
concept Luminous = Light::ts::template contains<T>;

}
