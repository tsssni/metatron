#include <metatron/render/emitter/emitter.hpp>
#include <vector>

namespace mtt::render {

Emitter::Emitter(
    std::span<Radiator const> radiators,
    std::span<Divider> dividers
) noexcept {
    auto all = std::vector<Radiator>{radiators.begin(), radiators.end()};
    auto inf = std::vector<u32>{};
    for (auto i = 0uz; i < radiators.size(); ++i) {
        auto flags = radiators[i].light.visit([](auto* ptr) noexcept {
            using L = std::remove_pointer_t<decltype(ptr)>;
            return twinv<L>{ptr}.map().ptr->flags();
        });
        if (std::to_underlying(flags & Light_Flags::inf)) inf.push_back(u32(i));
    }

    auto emit_of = [](Divider const* host_div) noexcept -> Spectrum_Texture {
        return host_div->material.visit([](auto* ptr) noexcept -> Spectrum_Texture {
            using M = std::remove_pointer_t<decltype(ptr)>;
            if constexpr (requires(M const& m) { m.emission; }) return twinv<M>{ptr}.map().ptr->emission;
            else return {};
        });
    };
    auto size_of = [](Divider const* host_div) noexcept -> usize {
        return host_div->shape.visit([](auto* ptr) noexcept {
            using S = std::remove_pointer_t<decltype(ptr)>;
            return twinv<S>{ptr}.map().ptr->size();
        });
    };

    auto* hosts = dividers.empty() ? nullptr : twinv<Divider>{dividers.data()}.map().ptr;
    auto num_areas = 0uz;
    for (auto i = 0uz; i < dividers.size(); ++i)
        if (emit_of(&hosts[i])) num_areas += size_of(&hosts[i]);
    this->areas = buf<Area_Light>{num_areas};
    this->areas.map();
    auto area_idx = 0uz;
    for (auto i = 0uz; i < dividers.size(); ++i) {
        auto& div = hosts[i];
        auto emission = emit_of(&div);
        if (!emission) {
            div.emitter_idx = ~0u;
            continue;
        }
        div.emitter_idx = u32(all.size());
        auto count = size_of(&div);
        for (auto p = 0uz; p < count; ++p) {
            this->areas.ptr[area_idx] = Area_Light{div.shape, u32(p), emission};
            all.push_back(Radiator{Light{this->areas.ptr + area_idx}, div.local_to_render});
            ++area_idx;
        }
    }
    this->areas.unmap();

    num_lights = all.size();
    num_inf_lights = inf.size();
    this->lights = buf<Radiator>{num_lights};
    this->inf_lights = buf<u32>{num_inf_lights};
    this->lights.map();
    this->inf_lights.map();
    std::ranges::copy(all, this->lights.ptr);
    std::ranges::copy(inf, this->inf_lights.ptr);
    this->lights.unmap();
    this->inf_lights.unmap();
}

auto Emitter::sample(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction {
    if (num_lights == 0 && num_inf_lights == 0) return {};
    auto idx = core::clamp(usize(u * num_lights), 0uz, num_lights - 1);
    auto light = lights[idx];
    return {light.light, light.local_to_render, 1.f / f32(num_lights), u32(idx)};
}

auto Emitter::sample_infinite(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction {
    if (num_inf_lights == 0) return {};
    auto i = core::clamp(usize(u * num_inf_lights), 0uz, num_inf_lights - 1);
    auto idx = inf_lights[i];
    auto light = lights[idx];
    return {light.light, light.local_to_render, 1.f / f32(num_inf_lights), idx};
}

auto Emitter::pdf(core::Ray_Context const& ctx, u32 idx) const noexcept -> Emitter_Interaction {
    if (num_lights == 0 || idx >= num_lights) return {};
    auto light = lights[idx];
    return {light.light, light.local_to_render, 1.f / f32(num_lights), idx};
}

}
