#include <metatron/render/light/atmosphere.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/infra/subgroup.hpp>
#include <metatron/core/math/integral.hpp>
#include <metatron/core/math/trigonometric.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/ranges.hpp>
#include <vector>

namespace mtt::render {

namespace {

template<typename U>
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

    auto intermediate = std::vector<U>(elems);
    f.read((char*)intermediate.data(), intermediate.size() * sizeof(U));
    f.close();

    auto storage = buf<f32>{elems};
    storage.map();
    std::ranges::transform(intermediate, storage.ptr, [](U x) { return f32(x); });
    storage.unmap();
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

[[mtt::kernel]] auto load_sky(Sky_Context& ctx, core::invocation ivc) noexcept -> void {
    auto px = ivc.global;
    if (px[0] >= ctx.length) return;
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
        auto offset = t * turbidity_size + a * albedo_size + px[0];
        for (auto i = 0; i < sky_num_ctls; ++i)
            value += ctx.data[offset + i * ctx.length] * c[i] * core::pow(x, i) * core::pow(1.f - x, 5 - i);
        return value;
    };
    auto b0 = core::lerp(bezier(t_low, a_low), bezier(t_high, a_low), t_alpha);
    auto b1 = core::lerp(bezier(t_low, a_high), bezier(t_high, a_high), t_alpha);
    auto b = core::lerp(b0, b1, a_alpha);
    ctx.storage[px[0]] = b;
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

[[mtt::kernel]] auto load_sun(Sun_Context& ctx, core::invocation ivc) noexcept -> void {
    auto px = ivc.global;
    if (px[0] >= sun_num_segments * atmo_num_lambda * sun_num_ctls) return;
    auto bspec = Blackbody_Spectrum{ctx.temperature};
    auto sun_scale = fv<atmo_num_lambda>{};
    for (auto i = 0; i < atmo_num_lambda; ++i)
        sun_scale[i] = bspec(atmo_lambda[i]) * sun_blackbody_scale / sun_perp_radiance[i];

    auto ratio = (core::sum(sun_scale) - sun_scale[0] - sun_scale[1]) / 9.f;
    auto lambda = (px[0] / sun_num_ctls) % atmo_num_lambda;
    auto scale = ctx.intensity / ratio * sun_scale[lambda];
    auto turbidity_size = sun_num_segments * atmo_num_lambda * sun_num_ctls;

    auto t_idx = core::clamp(ctx.turbidity - 1.f, 0.f, f32(atmo_num_turbility - 1));
    auto t_low = i32(t_idx);
    auto t_high = core::min(t_low + 1, atmo_num_turbility - 1);
    auto t_alpha = t_idx - t_low;

    auto r_low = ctx.data[t_low * turbidity_size + px[0]];
    auto r_high = ctx.data[t_high * turbidity_size + px[0]];
    ctx.sun_radiance[px[0]] = core::lerp(r_low, r_high, t_alpha) * scale;

    if (px[0] < atmo_num_lambda * sun_num_limb_params)
        ctx.sun_limb[px[0]] = ctx.limb[px[0]];
    if (px[0] < atmo_num_lambda)
        ctx.sky_radiance[px[0]] *= ctx.intensity / ratio * sun_scale[px[0]];
}

struct Tgmm_Context final {
    f32 const* data;
    core::Truncated_Gaussian_Distribution* tgmm_phi_distr;
    core::Truncated_Gaussian_Distribution* tgmm_theta_distr;
    core::Discrete_Distribution<tgmm_num_gaussian>* tgmm_distr;
    f32 turbidity;
    f32 eta;
};

[[mtt::kernel]] auto load_tgmm(Tgmm_Context& ctx, core::invocation ivc) noexcept -> void {
    auto size = core::subgroup::size();
    auto lane = ivc.global[0] % size;
    auto t_idx = core::clamp(ctx.turbidity - 2.f, 0.f, f32(tgmm_num_turbility - 1));
    auto t_low = i32(t_idx);
    auto t_high = core::min(t_low + 1, tgmm_num_turbility - 1);
    auto t_alpha = t_idx - t_low;

    auto eta_idx = core::clamp((core::degrees(ctx.eta) - 2.f) / 3.f, 0.f, f32(tgmm_num_segments - 1));
    auto eta_low = i32(eta_idx);
    auto eta_high = core::min(eta_low + 1, tgmm_num_segments - 1);
    auto eta_alpha = eta_idx - eta_low;

    auto t_eta = im<4, 2>{
        {t_low, eta_low},
        {t_low, eta_high},
        {t_high, eta_low},
        {t_high, eta_high},
    };
    auto b_w = fv4{
        (1.f - t_alpha) * (1.f - eta_alpha),
        (1.f - t_alpha) * eta_alpha,
        t_alpha * (1.f - eta_alpha),
        t_alpha * eta_alpha,
    };

    auto offset = [&](u32 idx) {
        auto [t, eta] = t_eta[idx / tgmm_num_mixture];
        return ((t * tgmm_num_segments + eta) * tgmm_num_mixture + idx % tgmm_num_mixture) * (tgmm_num_gaussian_params + 1);
    };

    auto total = 0.f;
    for (auto base = 0u; base < tgmm_num_gaussian; base += size) {
        auto i = base + lane;
        auto active = i < tgmm_num_gaussian;
        auto w = 0.f;
        if (active) {
            auto o = offset(i);
            ctx.tgmm_phi_distr[i].update(ctx.data[o], ctx.data[o + 2], 0.f, 2.f * core::pi);
            ctx.tgmm_theta_distr[i].update(ctx.data[o + 1], ctx.data[o + 3], 0.f, 0.5f * core::pi);
            w = ctx.data[o + 4] * b_w[i / tgmm_num_mixture];
        }
        auto pref = total + core::subgroup::prefix(w) + w;
        total += core::subgroup::sum(w);
        if (active) {
            ctx.tgmm_distr->pdf[i] = w;
            ctx.tgmm_distr->cdf[i + 1] = pref;
        }
    }
    for (auto i = lane; i < tgmm_num_gaussian; i += size) {
        ctx.tgmm_distr->pdf[i] /= total;
        ctx.tgmm_distr->cdf[i + 1] /= total;
    }
    if (core::subgroup::elect()) ctx.tgmm_distr->cdf[0] = 0.f;
}

auto constexpr integral_num_samples = 200u;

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

auto split(f32 lambda) noexcept -> std::tuple<i32, i32, f32> {
    auto norm = (lambda - atmo_lambda.front()) / atmo_step;
    auto low = core::min(atmo_lambda.size() - 2, usize(norm));
    auto high = low + 1;
    auto alpha = norm - low;
    return {low, high, alpha};
}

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

auto hosek(Atmosphere_Light const& light, f32 lambda, State const& s) noexcept -> f32 {
    if (lambda > atmo_lambda.back()) return 0.f;
    auto [low, high, alpha] = split(lambda);

    auto L = core::lerp(
        hosek_sky(light.sky_params.ptr, light.sky_radiance.ptr, low, s),
        hosek_sky(light.sky_params.ptr, light.sky_radiance.ptr, high, s),
        alpha
    );

    if (s.cos_gamma >= light.cos_sun) {
        auto sun = core::lerp(
            hosek_sun(light.sun_radiance.ptr, low, s),
            hosek_sun(light.sun_radiance.ptr, high, s),
            alpha
        );
        auto limb = core::lerp(
            hosek_limb(light.sun_limb.ptr, low, s),
            hosek_limb(light.sun_limb.ptr, high, s),
            alpha
        );
        L += light.area * sun * limb;
    }

    return L;
}

struct Integral_Context final {
    fv3 d;
    fm44 t;
    f32 cos_sun;
    f32 area;
    f32 const* sky_params;
    f32 const* sky_radiance;
    f32 const* sun_radiance;
    f32 const* sun_limb;
    f32* w_sky;
    Spectrum CIE_Y;
    fv2 const* nodes;
    fv2* partials;
};

[[mtt::kernel]] auto integrate(Integral_Context& ctx, core::invocation ivc) noexcept -> void {
    auto size = core::subgroup::size();
    auto lane = ivc.global[0] % size;
    auto row = ctx.nodes[ivc.group[0]];
    auto partial = fv2{0.f};

    for (auto i = lane; i < integral_num_samples; i += size) {
        auto column = ctx.nodes[i];
        auto phi = core::pi * (column[0] + 1.f);
        auto cos_phi = core::cos(phi);
        auto sin_phi = core::sin(phi);

        auto cos_theta = 0.5f * (row[0] + 1.f);
        auto sin_theta = core::pow<1, 2>(1.f - core::pow<2>(cos_theta));
        auto wi = fv3{sin_theta * cos_phi, cos_theta, sin_theta * sin_phi};
        auto sky_state = State{cos_theta, core::dot(wi, ctx.d), ctx.cos_sun};

        auto cos_gamma = 0.5f * ((1.f - ctx.cos_sun) * row[0] + (1.f + ctx.cos_sun));
        auto sin_gamma = core::pow<1, 2>(1.f - core::pow<2>(cos_gamma));
        auto wi_sun = fv3{sin_gamma * cos_phi, cos_gamma, sin_gamma * sin_phi};
        wi_sun = core::normalize(fv3{core::expand(wi_sun, 0.f) | ctx.t});
        auto sun_state = State{core::unit_to_cos_theta(wi_sun), cos_gamma, ctx.cos_sun};

        auto luminance = fv2{0.f};
        for (auto j = 0; j < atmo_num_lambda; ++j) {
            auto weight = ctx.CIE_Y(atmo_lambda[j]);
            luminance[0] += hosek_sky(ctx.sky_params, ctx.sky_radiance, j, sky_state) * weight;
            luminance[1] += ctx.area * hosek_sun(ctx.sun_radiance, j, sun_state) * hosek_limb(ctx.sun_limb, j, sun_state) * weight;
        }

        partial += luminance * fv2{core::pi * 0.5f, core::pi * 0.5f * (1.f - ctx.cos_sun)} * (row[1] * column[1]);
    }

    partial = {core::subgroup::sum(partial[0]), core::subgroup::sum(partial[1])};
    if (core::subgroup::elect()) ctx.partials[ivc.group[0]] = partial;
}

[[mtt::kernel]] auto reduce(Integral_Context& ctx, core::invocation ivc) noexcept -> void {
    auto size = core::subgroup::size();
    auto lane = ivc.global[0] % size;
    auto luminance = fv2{0.f};
    for (auto i = lane; i < integral_num_samples; i += size)
        luminance += ctx.partials[i];
    luminance = {core::subgroup::sum(luminance[0]), core::subgroup::sum(luminance[1])};
    if (core::subgroup::elect()) *ctx.w_sky = core::guarded_div(luminance[0], luminance[0] + luminance[1]);
}

}

Atmosphere_Light::Atmosphere_Light(Descriptor const& desc, core::recorder& recorder) noexcept
: d(core::unit_spherical_to_cartesian(desc.direction)),
  t(fq::from_rotation_between({0.f, 1.f, 0.f}, d)),
  turbidity(desc.turbidity),
  albedo(desc.albedo),
  cos_sun(core::cos(desc.aperture * 0.5f)),
  phi_sun(desc.direction[1]),
  area((1.f - core::cos(sun_aperture * 0.5f)) / (1.f - cos_sun)),
  sun_distr(cos_sun) {
    auto direction = desc.direction;
    auto temperature = desc.temperature;
    auto intensity = desc.intensity;
    auto CIE_Y = desc.CIE_Y;
    w_sky = 1uz;
    sky_params = atmo_num_lambda * sky_num_params;
    sky_radiance = atmo_num_lambda;
    sun_radiance = sun_num_segments * atmo_num_lambda * sun_num_ctls;
    sun_limb = atmo_num_lambda * sun_num_limb_params;

    tgmm_phi_distr = tgmm_num_gaussian;
    tgmm_theta_distr = tgmm_num_gaussian;
    tgmm_distr = 1uz;

    auto sky_params_table = read<f64>("sky-params");
    auto sky_radiance_table = read<f64>("sky-radiance");
    auto sun_radiance_table = read<f64>("sun-radiance");
    auto sun_limb_table = read<f64>("sun-limb");
    auto tgmm_table = read<f32>("tgmm");

    auto eta = core::pi * 0.5f - direction[0];
    auto params_ctx = Sky_Context{
        sky_params_table.ptr,
        sky_params.ptr,
        atmo_num_lambda * sky_num_params,
        turbidity,
        albedo,
        eta,
    };
    core::pipenc{recorder, load_sky, params_ctx}.dispatch({atmo_num_lambda * sky_num_params, 1, 1});

    auto radiance_ctx = Sky_Context{
        sky_radiance_table.ptr,
        sky_radiance.ptr,
        atmo_num_lambda,
        turbidity,
        albedo,
        eta,
    };
    core::pipenc{recorder, load_sky, radiance_ctx}.dispatch({atmo_num_lambda, 1, 1});

    auto sun_ctx = Sun_Context{
        sun_radiance_table.ptr,
        sun_limb_table.ptr,
        sun_radiance.ptr,
        sun_limb.ptr,
        sky_radiance.ptr,
        turbidity,
        temperature,
        intensity,
    };
    core::pipenc{recorder, load_sun, sun_ctx}.dispatch({sun_num_segments * atmo_num_lambda * sun_num_ctls, 1, 1});

    auto tgmm_ctx = Tgmm_Context{
        tgmm_table.ptr,
        tgmm_phi_distr.ptr,
        tgmm_theta_distr.ptr,
        tgmm_distr.ptr,
        turbidity,
        eta,
    };
    core::pipenc{recorder, load_tgmm, tgmm_ctx}.dispatch({1, 1, 1}, uv3{0});

    auto [nodes, weights] = core::gauss_legendre<f32>(integral_num_samples);
    auto integral_nodes = buf<fv2>{integral_num_samples};
    auto integral_partials = buf<fv2>{integral_num_samples};
    integral_nodes.map();
    for (auto i = 0u; i < integral_num_samples; ++i)
        integral_nodes[i] = {nodes[i], weights[i]};
    integral_nodes.unmap();

    auto ctx = Integral_Context{
        d,
        t,
        cos_sun,
        area,
        sky_params.ptr,
        sky_radiance.ptr,
        sun_radiance.ptr,
        sun_limb.ptr,
        w_sky.ptr,
        CIE_Y,
        integral_nodes.ptr,
        integral_partials.ptr,
    };
    core::pipenc{recorder, integrate, ctx}.dispatch({integral_num_samples, 1, 1}, uv3{0});
    core::pipenc{recorder, reduce, ctx}.dispatch({1, 1, 1}, uv3{0});
    recorder.retain(
        std::move(sky_params_table),
        std::move(sky_radiance_table),
        std::move(sun_radiance_table),
        std::move(sun_limb_table),
        std::move(tgmm_table),
        std::move(integral_nodes),
        std::move(integral_partials)
    );
}

auto Atmosphere_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    auto wi = core::normalize(r.d);
    auto cos_theta = core::unit_to_cos_theta(wi);
    auto sin_theta = core::unit_to_sin_theta(wi);
    auto cos_gamma = core::dot(d, wi);

    // clamp theta to give invalid direction reasonable result
    auto [theta, phi] = core::cartesian_to_unit_spherical(wi);
    theta = core::clamp(
        theta < core::pi * 0.5f ? theta : core::pi - theta,
        0.f, core::pi * 0.5f - 1e-2f
    );
    wi = core::unit_spherical_to_cartesian({theta, phi});

    auto s = State{core::unit_to_cos_theta(wi), core::dot(d, wi), cos_sun};
    auto L = visit([&](f32 lambda, usize i) { return hosek(*this, lambda, s); }, lambda);

    auto tgmm_phi = core::pmod(phi + core::pi * 0.5f - phi_sun, 2.f * core::pi);
    auto sun_pdf = 0.f;
    auto sky_pdf = 0.f;
    for (auto i = 0; cos_theta >= 0.f && i < tgmm_num_gaussian; ++i)
        sky_pdf += tgmm_phi_distr[i].pdf(tgmm_phi) * tgmm_theta_distr[i].pdf(theta) * tgmm_distr[0].pdf[i];
    sky_pdf = core::guarded_div(sky_pdf, core::sin(theta));
    sun_pdf = cos_gamma >= cos_sun ? sun_distr.pdf() : 0.f;
    auto pdf = core::lerp(sun_pdf, sky_pdf, w_sky[0]);

    return {
        .L = L,
        .wi = r.d,
        .p = r.o + r.d * 65504.f,
        .t = 65504.f,
        .pdf = pdf,
    };
}

auto Atmosphere_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto wi = fv3{};
    auto w = w_sky[0];
    if (u[0] < w) {
        auto& distr = tgmm_distr[0];
        auto idx = distr.sample(u[0] / w);
        auto u_phi = core::guarded_div(u[0] / w - distr.cdf[idx], distr.cdf[idx + 1] - distr.cdf[idx]);
        auto u_theta = u[1];

        // data fix sun to phi = pi / 2
        auto tgmm_phi = tgmm_phi_distr[idx].sample(u_phi);
        auto tgmm_theta = tgmm_theta_distr[idx].sample(u_theta);
        auto phi = tgmm_phi + phi_sun - core::pi * 0.5f;
        auto theta = core::clamp(tgmm_theta, 1e-2f, core::pi * 0.5f - 1e-2f);
        wi = core::unit_spherical_to_cartesian({theta, phi});
    } else {
        auto u_sun = fv2{(u[0] - w) / (1.f - w), u[1]};
        wi = core::normalize(fv3{core::expand(sun_distr.sample(u_sun), 0.f) | t});
    }
    return (*this)({ctx.r.o, wi}, ctx.lambda);
}

}
