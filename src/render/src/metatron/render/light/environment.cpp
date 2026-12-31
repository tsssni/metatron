#include <metatron/render/light/environment.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/math/sphere.hpp>
#include <bit>

namespace mttr::render {

namespace {

struct Context final {
    ft2v texture;
    ftw2v weights;
};

[[mttr::kernel]] auto weight(Context& ctx, uv2 px, uv2) noexcept -> void {
    auto uv = (fv2{px} + 0.5f) / fv2{ctx.weights.size()};
    auto c = ctx.texture[fv3{uv, 0.f}];
    auto w = core::abs(core::avg(core::shrink(c)));
    ctx.weights[uv3{px, 0}] = fv4{w, 0.f, 0.f, 0.f};
}

auto build(ft2v texture, core::recorder& recorder) noexcept -> core::Piecewise_Distribution {
    auto extent = texture.size();
    auto size = uv2{std::bit_ceil(extent[0]), std::bit_ceil(extent[1])};
    auto weights = ftw2{};
    weights.update(VK_FORMAT_R32_SFLOAT, {size, 1}, recorder);
    auto ctx = Context{texture, weights};
    core::pipenc{recorder}.dispatch<weight>(ctx, size);
    auto distr = core::Piecewise_Distribution{};
    distr.update(recorder, weights);
    recorder.retain(std::move(weights));
    return distr;
}

}

Environment_Light::Environment_Light(Descriptor const& d, core::recorder& recorder) noexcept
: Environment_Light(
      Image_Spectrum_Texture{{d.path, Color_Space::Spectrum_Type::illuminant, d.color_space}, recorder},
      recorder
  ) {}

Environment_Light::Environment_Light(Image_Spectrum_Texture env_map, core::recorder& recorder) noexcept
: env_map(std::move(env_map)), distr(build(this->env_map.image.texture, recorder)) {}

auto Environment_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    auto uv = core::cartesian_to_equal_area(core::normalize(r.d));
    auto half = 0.5f / fv2{env_map.image.texture.size()};
    auto L = env_map(core::clamp(uv, half, 1.f - half), {}, lambda);
    return {
        .L = L,
        .wi = r.d,
        .p = r.o + r.d * 65504.f,
        .t = 65504.f,
        .pdf = distr.pdf(uv) / (4.f * core::pi),
    };
}

auto Environment_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto uv = distr.sample({u[0], u[1]});
    auto wi = core::equal_area_to_cartesian(uv);
    return (*this)({ctx.r.o, wi}, ctx.lambda);
}

}
