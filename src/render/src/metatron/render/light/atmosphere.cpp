#include <metatron/render/light/atmosphere.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/math/sphere.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <vector>

namespace mttr::render {

namespace {

auto constexpr atmo_num_lambda = 11;
auto constexpr atmo_num_turbility = 10;
auto constexpr atmo_num_albedo = 2;
auto constexpr atmo_lambda = std::array<f32, atmo_num_lambda>{
    320.f, 360.f, 400.f, 440.f, 480.f, 520.f, 560.f, 600.f, 640.f, 680.f, 720.f
};
auto constexpr atmo_step = 40.f;
auto constexpr sky_num_params = 9;
auto constexpr sky_num_ctls = 6;
auto constexpr sun_num_ctls = 4;
auto constexpr sun_num_segments = 45;
auto constexpr sun_num_limb_params = 6;
auto constexpr sun_aperture = 0.009351474132185619f;
auto constexpr sun_blackbody_scale = core::pi * 3.19992e-10f;
auto constexpr sun_perp_radiance = std::array<f32, atmo_num_lambda>{
    7500.0f, 12500.0f, 21127.5f, 26760.5f, 30663.7f, 27825.0f, 25503.8f, 25134.2f, 23212.1f, 21526.7f, 19870.8f
};

auto read(std::string const& file) noexcept -> buf<f32> {
    auto prefix = std::string{"atmosphere/"};
    auto postfix = std::string{".bin"};
    auto path = prefix + file + postfix;
    auto data = core::filesystem::find(path);

    auto f = std::ifstream{data, std::ios::binary};
    if (!f.is_open()) core::abort("{} not open", path);

    auto header = std::string(3, '\0');
    auto version = 0u;
    if (!f.read(header.data(), 3) || (header != "SKY" && header != "SUN"))
        core::abort("{} has wrong header {}", path, header);
    f.read((char*)&version, sizeof(version));

    auto dims = 0uz;
    f.read((char*)&dims, sizeof(dims));
    auto elems = 1uz;
    auto shape = std::vector<usize>(dims);
    for (auto& s : shape) {
        f.read((char*)&s, sizeof(s));
        if (s == 0uz) core::abort("{} has zero dimension", path);
        elems *= s;
    }

    auto storage = buf<f32>{elems};
    storage.map();
    f.read((char*)storage.ptr, elems * sizeof(f32));
    storage.unmap();
    f.close();
    return storage;
}

struct Sky_Context final {
    f32 const* data;
    f32* storage;
    usize length;
    f32 turbidity;
    f32 albedo;
    f32 eta;
};

[[mttr::kernel]] auto load_sky(Sky_Context& ctx, u32 px, u32) noexcept -> void {
    if (px >= ctx.length) return;
    auto x = core::pow<1, 3>(ctx.eta / (core::pi * 0.5f));

    auto t_idx = core::clamp(ctx.turbidity - 1.f, 0.f, f32(atmo_num_turbility - 1));
    auto t_low = i32(t_idx);
    auto t_high = core::min(t_low + 1, atmo_num_turbility - 1);
    auto t_alpha = t_idx - t_low;

    auto a_idx = core::clamp(ctx.albedo, 0.f, f32(atmo_num_albedo - 1));
    auto a_low = i32(a_idx);
    auto a_high = core::min(a_low + 1, atmo_num_albedo - 1);
    auto a_alpha = a_idx - a_low;

    auto albedo_size = ctx.length * sky_num_ctls;
    auto turbidity_size = albedo_size * atmo_num_albedo;

    auto bezier = [&](i32 t, i32 a) {
        auto value = 0.f;
        auto c = fv<6>{1, 5, 10, 10, 5, 1};
        auto offset = t * turbidity_size + a * albedo_size + px;
        for (auto i = 0; i < sky_num_ctls; ++i)
            value += ctx.data[offset + i * ctx.length] * c[i] * core::pow(x, i) * core::pow(1.f - x, 5 - i);
        return value;
    };
    auto b0 = core::lerp(bezier(t_low, a_low), bezier(t_high, a_low), t_alpha);
    auto b1 = core::lerp(bezier(t_low, a_high), bezier(t_high, a_high), t_alpha);
    auto b = core::lerp(b0, b1, a_alpha);
    ctx.storage[px] = b;
}

struct Sun_Context final {
    f32 const* data;
    f32 const* limb;
    f32* sun_radiance;
    f32* sun_limb;
    f32* sky_radiance;
    f32 turbidity;
    f32 temperature;
    f32 intensity;
};

[[mttr::kernel]] auto load_sun(Sun_Context& ctx, u32 px, u32) noexcept -> void {
    if (px >= sun_num_segments * atmo_num_lambda * sun_num_ctls) return;
    auto bspec = Blackbody_Spectrum{ctx.temperature};
    auto sun_scale = fv<atmo_num_lambda>{};
    for (auto i = 0; i < atmo_num_lambda; ++i)
        sun_scale[i] = bspec(atmo_lambda[i]) * sun_blackbody_scale / sun_perp_radiance[i];

    auto ratio = (core::sum(sun_scale) - sun_scale[0] - sun_scale[1]) / 9.f;
    auto lambda = (px / sun_num_ctls) % atmo_num_lambda;
    auto scale = ctx.intensity / ratio * sun_scale[lambda];
    auto turbidity_size = sun_num_segments * atmo_num_lambda * sun_num_ctls;

    auto t_idx = core::clamp(ctx.turbidity - 1.f, 0.f, f32(atmo_num_turbility - 1));
    auto t_low = i32(t_idx);
    auto t_high = core::min(t_low + 1, atmo_num_turbility - 1);
    auto t_alpha = t_idx - t_low;

    auto r_low = ctx.data[t_low * turbidity_size + px];
    auto r_high = ctx.data[t_high * turbidity_size + px];
    ctx.sun_radiance[px] = core::lerp(r_low, r_high, t_alpha) * scale;

    if (px < atmo_num_lambda * sun_num_limb_params)
        ctx.sun_limb[px] = ctx.limb[px];
    if (px < atmo_num_lambda)
        ctx.sky_radiance[px] *= ctx.intensity / ratio * sun_scale[px];
}

struct Weight_Context final {
    Spectrum r;
    Spectrum g;
    Spectrum b;
    Color_Space const* color_space;
    fv4* weights;
};

[[mttr::kernel]] auto load_weights(Weight_Context& ctx, u32 px, u32) noexcept -> void {
    if (px >= atmo_num_lambda) return;
    auto xyz = fv3{0.f};
    auto lo = core::max(visible_lambda[0], px > 0u ? atmo_lambda[px - 1] : atmo_lambda[0]);
    auto hi = core::min(atmo_lambda.back(), px + 1u < atmo_num_lambda ? atmo_lambda[px + 1] : atmo_lambda.back());
    for (auto l = lo; l <= hi; l += 1.f) {
        auto w = 1.f - core::abs(l - atmo_lambda[px]) / atmo_step;
        if (w <= 0.f) continue;
        xyz += w * fv3{ctx.r(l), ctx.g(l), ctx.b(l)};
    }
    ctx.weights[px] = fv4{xyz | ctx.color_space->from_XYZ, 0.f};
}

struct State final {
    f32 cos_theta;
    f32 cos_gamma;
    f32 gamma;
    f32 sqrt_cos_theta;
    i32 segment;
    f32 x;
    f32 cos_psi;

    State(f32 cos_theta, f32 cos_gamma, f32 cos_sun) noexcept
    : cos_theta(core::clamp(cos_theta, 0.f, 1.f)),
      cos_gamma(core::clamp(cos_gamma, -1.f, 1.f)),
      gamma(core::acos(this->cos_gamma)),
      sqrt_cos_theta(core::pow<1, 2>(this->cos_theta)) {
        auto eta = core::max(0.f, core::pi * 0.5f - core::acos(this->cos_theta));
        segment = core::min(sun_num_segments - 1, i32(core::pow<1, 3>(eta / (core::pi * 0.5f)) * sun_num_segments));
        x = eta - core::pi * 0.5f * core::pow<3>(f32(segment) / f32(sun_num_segments));
        auto sin_gamma_sqr = 1.f - core::pow<2>(this->cos_gamma);
        cos_psi = core::pow<1, 2, true>(1.f - sin_gamma_sqr / (1.f - core::pow<2>(cos_sun)));
    }
};

auto hosek_sky(f32 const* sky_params, f32 const* sky_radiance, i32 idx, State const& s) noexcept -> f32 {
    auto [A, B, C, D, E, F, G, I, H] = *(fv<9> const*)&sky_params[idx * sky_num_params];
    auto chi = [](f32 g, f32 cos_alpha) -> f32 {
        return core::guarded_div(
            1.f + core::pow<2>(cos_alpha),
            core::pow<3, 2>(1.f + core::pow<2>(g) - 2.f * g * cos_alpha)
        );
    };
    auto c0 = 1.f + A * core::exp(B / (s.cos_theta + 0.01f));
    auto c1 = 0.f
        + C + D * core::exp(E * s.gamma)
        + F * core::pow<2>(s.cos_gamma)
        + G * chi(H, s.cos_gamma)
        + I * s.sqrt_cos_theta;
    return c0 * c1 * sky_radiance[idx] / CIE_Y_integral;
}

auto hosek_sun(f32 const* sun_radiance, i32 idx, State const& s) noexcept -> f32 {
    auto L = 0.f;
    auto x_pow = 1.f;
    for (auto i = 0; i < sun_num_ctls; ++i) {
        L += sun_radiance[s.segment * atmo_num_lambda * sun_num_ctls + idx * sun_num_ctls + i] * x_pow;
        x_pow *= s.x;
    }
    return L / CIE_Y_integral;
}

auto hosek_limb(f32 const* sun_limb, i32 idx, State const& s) noexcept -> f32 {
    auto l = 0.f;
    auto psi_pow = 1.f;
    for (auto i = 0; i < sun_num_limb_params; ++i) {
        l += sun_limb[idx * sun_num_limb_params + i] * psi_pow;
        psi_pow *= s.cos_psi;
    }
    return l;
}

struct Bake_Context final {
    fv3 d;
    f32 cos_sun;
    f32 area;
    f32 const* sky_params;
    f32 const* sky_radiance;
    f32 const* sun_radiance;
    f32 const* sun_limb;
    fv4 const* rgb_weights;
    frw2v output;
};

[[mttr::kernel]] auto bake(Bake_Context& ctx, uv2 px, uv2) noexcept -> void {
    auto size = uv2{ctx.output.size()};
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto constexpr n = 4u;
    auto rgb = fv3{0.f};
    for (auto sy = 0u; sy < n; ++sy)
        for (auto sx = 0u; sx < n; ++sx) {
            auto uv = (fv2{px} + (fv2{f32(sx), f32(sy)} + 0.5f) / f32(n)) / fv2{size};
            auto wi = core::equal_area_to_cartesian(uv);
            if (wi[1] < -0.01f) continue;
            auto s = State{core::max(wi[1], 0.01f), core::dot(ctx.d, wi), ctx.cos_sun};
            auto sample = fv3{0.f};
            for (auto k = 1; k < atmo_num_lambda; ++k) {
                auto L = hosek_sky(ctx.sky_params, ctx.sky_radiance, k, s);
                if (wi[1] > 0.f && s.cos_gamma >= ctx.cos_sun)
                    L += ctx.area * hosek_sun(ctx.sun_radiance, k, s) * hosek_limb(ctx.sun_limb, k, s);
                sample += L * core::shrink(ctx.rgb_weights[k]);
            }
            rgb += core::max(sample, fv3{0.f});
        }
    ctx.output[uv3{px, 0}] = fv4{rgb / f32(n * n), 1.f};
}

}

Atmosphere_Light::Atmosphere_Light(Descriptor const& desc, core::recorder& recorder) noexcept {
    auto d = core::unit_spherical_to_cartesian(desc.direction);
    auto cos_sun = core::cos(desc.aperture * 0.5f);
    auto area = (1.f - core::cos(sun_aperture * 0.5f)) / (1.f - cos_sun);
    auto size = desc.size;

    auto sky_params = buf<f32>{atmo_num_lambda * sky_num_params};
    auto sky_radiance = buf<f32>{atmo_num_lambda};
    auto sun_radiance = buf<f32>{sun_num_segments * atmo_num_lambda * sun_num_ctls};
    auto sun_limb = buf<f32>{atmo_num_lambda * sun_num_limb_params};
    auto rgb_weights = buf<fv4>{atmo_num_lambda};

    auto sky_params_table = read("sky-params");
    auto sky_radiance_table = read("sky-radiance");
    auto sun_radiance_table = read("sun-radiance");
    auto sun_limb_table = read("sun-limb");

    auto enc = core::pipenc{recorder};
    auto eta = core::pi * 0.5f - desc.direction[0];
    auto params_ctx = Sky_Context{
        sky_params_table.ptr,
        sky_params.ptr,
        atmo_num_lambda * sky_num_params,
        desc.turbidity,
        desc.albedo,
        eta,
    };
    enc.dispatch<load_sky>(params_ctx, u32(atmo_num_lambda * sky_num_params));

    auto radiance_ctx = Sky_Context{
        sky_radiance_table.ptr,
        sky_radiance.ptr,
        atmo_num_lambda,
        desc.turbidity,
        desc.albedo,
        eta,
    };
    enc.dispatch<load_sky>(radiance_ctx, u32(atmo_num_lambda));

    auto sun_ctx = Sun_Context{
        sun_radiance_table.ptr,
        sun_limb_table.ptr,
        sun_radiance.ptr,
        sun_limb.ptr,
        sky_radiance.ptr,
        desc.turbidity,
        desc.temperature,
        desc.intensity,
    };
    enc.dispatch<load_sun>(sun_ctx, u32(sun_num_segments * atmo_num_lambda * sun_num_ctls));

    auto weight_ctx = Weight_Context{
        desc.r,
        desc.g,
        desc.b,
        desc.color_space,
        rgb_weights.ptr,
    };
    enc.dispatch<load_weights>(weight_ctx, u32(atmo_num_lambda));

    auto baked = frw2{};
    baked.update(VK_FORMAT_R32G32B32A32_SFLOAT, {size, 1u}, recorder);
    auto bake_ctx = Bake_Context{
        d,
        cos_sun,
        area,
        sky_params.ptr,
        sky_radiance.ptr,
        sun_radiance.ptr,
        sun_limb.ptr,
        rgb_weights.ptr,
        baked,
    };
    enc.dispatch<bake>(bake_ctx, size);

    auto img = ft2{};
    img.update(VK_FORMAT_R32G32B32A32_SFLOAT, {size, 1u}, recorder);
    core::memonc{recorder}.copy(baked, img);

    env = Environment_Light{
        Image_Spectrum_Texture{std::move(img), Color_Space::Spectrum_Type::illuminant, desc.color_space},
        recorder,
    };

    recorder.retain(
        std::move(sky_params_table),
        std::move(sky_radiance_table),
        std::move(sun_radiance_table),
        std::move(sun_limb_table),
        std::move(sky_params),
        std::move(sky_radiance),
        std::move(sun_radiance),
        std::move(sun_limb),
        std::move(rgb_weights),
        std::move(baked)
    );
}

auto Atmosphere_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    return r.d[1] <= 0.f ? Light_Interaction{} : env(r, lambda);
}

auto Atmosphere_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto intr = env.sample(ctx, u);
    return intr.wi[1] <= 0.f ? Light_Interaction{} : intr;
}

}
