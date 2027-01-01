#include <metatron/render/light/atmosphere.hpp>
#include <metatron/render/media/henyey-greenstein.hpp>
#include <metatron/render/media/rayleigh.hpp>
#include <metatron/render/spectra/blackbody.hpp>
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

namespace {

using Atmosphere_Spectrum = fm44;

auto constexpr atmo_lambda = Atmosphere_Spectrum{
    fv4{380.f, 405.f, 430.f, 455.f},
    fv4{480.f, 505.f, 530.f, 555.f},
    fv4{580.f, 605.f, 630.f, 655.f},
    fv4{680.f, 705.f, 730.f, 755.f},
};
auto constexpr atmo_num_lambda = 16uz;
auto constexpr atmo_lambda_min = 380.f;
auto constexpr atmo_lambda_step = 25.f;
auto constexpr transmittance_size = uv2{256u, 64u};
auto constexpr scatter_size = uv2{32u, 32u};
auto constexpr sun_omega = 6.86820329e-5f;

auto apply(auto f, auto const&... xs) noexcept -> Atmosphere_Spectrum {
    return {f(xs[0]...), f(xs[1]...), f(xs[2]...), f(xs[3]...)};
}

struct Medium_Coefficients final {
    Atmosphere_Spectrum sigma_s;
    Atmosphere_Spectrum sigma_t;
};

struct Rayleigh_Medium final {
    auto constexpr static scale_height = 8.f;
    auto constexpr static sigma_s = Atmosphere_Spectrum{
        fv4{0.05267681f, 0.04041428f, 0.03154026f, 0.02498522f},
        fv4{0.02005532f, 0.01628827f, 0.01336873f, 0.01107709f},
        fv4{0.009257563f, 0.007797779f, 0.006615444f, 0.005649467f},
        fv4{0.004853926f, 0.004193901f, 0.003642557f, 0.003179071f},
    };

    f32 density = 1.f;
    Rayleigh_Phase_Function phase{};

    auto operator()(f32 h) const noexcept -> Medium_Coefficients {
        auto s = density * core::exp(-core::max(0.f, h) / scale_height) * sigma_s;
        return {s, s};
    }
};

struct Mie_Medium final {
    auto constexpr static scale_height = 1.2f;
    auto constexpr static sigma_s = Atmosphere_Spectrum{
        fv4{0.005371416f, 0.005104481f, 0.00486565f, 0.004650574f},
        fv4{0.004455769f, 0.004278411f, 0.004116185f, 0.003967174f},
        fv4{0.003829775f, 0.003702639f, 0.003584621f, 0.003474742f},
        fv4{0.003372163f, 0.003276154f, 0.003186085f, 0.003101402f},
    };
    auto constexpr static sigma_a = Atmosphere_Spectrum{
        fv4{0.000596824f, 0.0005671646f, 0.0005406278f, 0.0005167304f},
        fv4{0.0004950854f, 0.000475379f, 0.0004573539f, 0.0004407971f},
        fv4{0.0004255305f, 0.0004114043f, 0.0003982912f, 0.0003860825f},
        fv4{0.0003746847f, 0.0003640171f, 0.0003540094f, 0.0003446002f},
    };

    f32 density = 1.f;
    Henyey_Greenstein_Phase_Function phase{0.8f};

    auto operator()(f32 h) const noexcept -> Medium_Coefficients {
        auto d = density * core::exp(-core::max(0.f, h) / scale_height);
        auto s = d * sigma_s;
        return {s, s + d * sigma_a};
    }
};

struct Ozone_Medium final {
    auto constexpr static center_height = 25.f;
    auto constexpr static half_width = 15.f;
    auto constexpr static sigma_a = Atmosphere_Spectrum{
        fv4{0.f, 8.55e-06f, 4.845e-05f, 0.00017385f},
        fv4{0.0004104f, 0.00083505f, 0.00141075f, 0.00220875f},
        fv4{0.0027246f, 0.0028804f, 0.00201495f, 0.0013395f},
        fv4{0.0007866f, 0.000485925f, 0.0003135f, 0.00019665f},
    };

    f32 density = 1.f;

    auto operator()(f32 h) const noexcept -> Medium_Coefficients {
        auto d = density * core::max(0.f, 1.f - core::abs(core::max(0.f, h) - center_height) / half_width);
        return {{}, d * sigma_a};
    }
};

auto constexpr atmo_sun_radiance = Atmosphere_Spectrum{
    fv4{15285.7f, 23679.89f, 24840.18f, 28787.37f},
    fv4{28037.96f, 26885.32f, 26764.47f, 26415.7f},
    fv4{25906.56f, 24723.9f, 23570.24f, 22081.52f},
    fv4{21045.67f, 19719.58f, 18668.37f, 17661.95f},
};

auto constexpr atmo_limb_u = Atmosphere_Spectrum{
    fv4{0.858f, 0.818f, 0.782f, 0.750f},
    fv4{0.720f, 0.693f, 0.668f, 0.646f},
    fv4{0.625f, 0.605f, 0.587f, 0.570f},
    fv4{0.554f, 0.540f, 0.526f, 0.513f},
};

auto constexpr atmo_y_weights = Atmosphere_Spectrum{
    fv4{0.0013035743f, 0.023534225f, 0.31469205f, 1.2505456f},
    fv4{3.6063594f, 10.511282f, 21.154576f, 24.733652f},
    fv4{21.546388f, 14.184973f, 6.7995605f, 2.1667539f},
    fv4{0.46369144f, 0.082046391f, 0.01465801f, 0.0024083487f},
};

struct Atmosphere_Context final {
    Atmosphere_Spectrum* transmittance;
    Atmosphere_Spectrum* scatter;
    f32 radius;
    f32 height;
    Rayleigh_Medium rayleigh;
    Mie_Medium mie;
    Ozone_Medium ozone;
    f32 albedo;
};

struct Marched final {
    Atmosphere_Spectrum l;
    Atmosphere_Spectrum f;
    bool hit;
};

auto escape(Atmosphere_Context const& ctx, f32 r, f32 mu) noexcept -> f32 {
    auto top = ctx.radius + ctx.height;
    auto b = r * mu;
    auto c = (top - r) * (top + r);
    return core::max(0.f, -b + core::sqrt(core::max(0.f, b * b + c)));
}

auto ground(Atmosphere_Context const& ctx, f32 r, f32 mu) noexcept -> f32 {
    auto b = r * mu;
    auto dr = r - ctx.radius;
    auto disc = b * b - dr * (r + ctx.radius);
    if (disc < 0.f) return -1.f;
    auto sd = core::sqrt(disc);
    auto t0 = -b - sd;
    auto t1 = -b + sd;
    return t0 > 0.f ? t0 : (t1 > 0.f ? t1 : -1.f);
}

auto occluded(Atmosphere_Context const& ctx, f32 r, f32 mu) noexcept -> bool {
    auto b = r * mu;
    auto dr = r - ctx.radius;
    return mu < 0.f && b * b >= dr * (r + ctx.radius);
}

auto encode(Atmosphere_Context const& ctx, f32 r, f32 mu) noexcept -> fv2 {
    auto top = ctx.radius + ctx.height;
    auto max_dist = core::sqrt(ctx.height * (ctx.radius + top));
    auto rc = core::clamp(r, ctx.radius, top);
    auto rho = core::sqrt(core::max(0.f, (rc - ctx.radius) * (rc + ctx.radius)));
    auto d = escape(ctx, rc, mu);
    auto d_min = top - rc;
    auto d_max = rho + max_dist;
    return {
        core::clamp(core::guarded_div(d - d_min, d_max - d_min), 0.f, 1.f),
        core::clamp(rho / max_dist, 0.f, 1.f),
    };
}

auto lookup(Atmosphere_Spectrum const* lut, uv2 size, fv2 uv) noexcept -> Atmosphere_Spectrum {
    auto f = core::clamp(uv * fv2{size} - 0.5f, fv2{0.f}, fv2{size} - 1.f);
    auto x0 = u32(f[0]);
    auto y0 = u32(f[1]);
    auto x1 = core::min(x0 + 1u, size[0] - 1u);
    auto y1 = core::min(y0 + 1u, size[1] - 1u);
    auto tx = f[0] - f32(x0);
    auto ty = f[1] - f32(y0);
    auto idx = [&](u32 x, u32 y) noexcept -> usize { return usize(y) * usize(size[0]) + usize(x); };
    auto c0 = lut[idx(x0, y0)] * (1.f - tx) + lut[idx(x1, y0)] * tx;
    auto c1 = lut[idx(x0, y1)] * (1.f - tx) + lut[idx(x1, y1)] * tx;
    return c0 * (1.f - ty) + c1 * ty;
}

auto attenuation(Atmosphere_Context const& ctx, f32 r, f32 mu) noexcept -> Atmosphere_Spectrum {
    return lookup(ctx.transmittance, transmittance_size, encode(ctx, r, mu));
}

auto inscatter(Atmosphere_Context const& ctx, f32 r, f32 mu_s) noexcept -> Atmosphere_Spectrum {
    auto uv = fv2{
        core::clamp(0.5f * (mu_s + 1.f), 0.f, 1.f),
        core::clamp((r - ctx.radius) / ctx.height, 0.f, 1.f),
    };
    return lookup(ctx.scatter, scatter_size, uv);
}

auto integrate(Atmosphere_Spectrum const& sigma_t, Atmosphere_Spectrum const& step_t, f32 dt) noexcept -> Atmosphere_Spectrum {
    auto row = [dt](fv4 const& st, fv4 const& e) noexcept {
        auto step = [dt](f32 s, f32 v, auto) noexcept { return s > 1e-6f ? (1.f - v) / s : dt; };
        return core::foreach(step, st, e);
    };
    return apply(row, sigma_t, step_t);
}

auto lift(fv3 const& wi, f32 min_y) noexcept -> fv3 {
    if (wi[1] >= min_y) return wi;
    auto s = core::sqrt(core::max(0.f, 1.f - min_y * min_y));
    auto xz = core::sqrt(core::max(1e-12f, wi[0] * wi[0] + wi[2] * wi[2]));
    return {wi[0] * (s / xz), min_y, wi[2] * (s / xz)};
}

template<bool multi>
auto march(Atmosphere_Context const& ctx, f32 h0, fv3 const& wi, fv3 const& sun) noexcept -> Marched {
    auto r = ctx.radius + h0;
    auto mu = wi[1];
    auto t_g = ground(ctx, r, mu);
    auto hit_g = t_g > 0.f;
    auto t_max = hit_g ? t_g : escape(ctx, r, mu);

    auto p_r = 0.f;
    auto p_m = 0.f;
    if constexpr (!multi) {
        p_r = ctx.rayleigh.phase(wi, sun).f[0];
        p_m = ctx.mie.phase(wi, sun).f[0];
    }

    auto constexpr steps = multi ? 20u : 32u;
    auto t_ray = Atmosphere_Spectrum{fv4{1.f}};
    auto l = Atmosphere_Spectrum{};
    auto f = Atmosphere_Spectrum{};
    auto t_prev = 0.f;

    for (auto s = 1u; s <= steps; ++s) {
        auto u = f32(s) / f32(steps);
        auto t_next = multi ? t_max * u : t_max * u * u;
        auto dt = t_next - t_prev;
        auto t_mid = 0.5f * (t_prev + t_next);
        t_prev = t_next;

        auto p = fv3{wi[0] * t_mid, r + wi[1] * t_mid, wi[2] * t_mid};
        auto diff = h0 * (r + ctx.radius) + t_mid * (t_mid + 2.f * r * mu);
        auto r2 = ctx.radius * ctx.radius;
        auto ri = core::sqrt(core::max(r2, r2 + diff));
        auto hi = diff / (ri + ctx.radius);
        auto r_m = ctx.rayleigh(hi);
        auto m_m = ctx.mie(hi);
        auto o_m = ctx.ozone(hi);

        auto mu_si = core::clamp(core::dot(p, sun) / ri, -1.f, 1.f);
        auto vis = occluded(ctx, ri, mu_si) ? 0.f : 1.f;
        auto t_sun = attenuation(ctx, ri, mu_si);
        auto psi = Atmosphere_Spectrum{};
        if constexpr (!multi) psi = inscatter(ctx, ri, mu_si);

        auto sigma_s = r_m.sigma_s + m_m.sigma_s;
        auto sigma_t = r_m.sigma_t + m_m.sigma_t + o_m.sigma_t;
        auto step_t = apply([](fv4 const& v) noexcept { return core::exp(v); }, -sigma_t * dt);
        auto integ = integrate(sigma_t, step_t, dt);
        if constexpr (multi) {
            l += t_ray * (sigma_s * t_sun * (vis / (4.f * core::pi))) * integ;
            f += t_ray * sigma_s * integ;
        } else {
            auto in = (r_m.sigma_s * p_r + m_m.sigma_s * p_m) * (t_sun * vis) + sigma_s * psi;
            l += t_ray * in * integ;
        }
        t_ray *= step_t;
    }

    if constexpr (multi)
        if (hit_g) {
            auto p = fv3{wi[0] * t_max, r + wi[1] * t_max, wi[2] * t_max};
            auto ri = core::length(p);
            auto mu_sg = core::clamp(core::dot(p, sun) / ri, -1.f, 1.f);
            if (mu_sg > 0.f)
                l += t_ray * attenuation(ctx, ri, mu_sg) * ((ctx.albedo / core::pi) * mu_sg);
        }

    return {l, f, hit_g};
}

[[mttr::kernel]] auto transmittance(Atmosphere_Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= transmittance_size[0] || px[1] >= transmittance_size[1]) return;
    auto uv = (fv2{px} + 0.5f) / fv2{transmittance_size};
    auto r2 = ctx.radius * ctx.radius;
    auto top = ctx.radius + ctx.height;
    auto max_dist2 = ctx.height * (ctx.radius + top);
    auto max_dist = core::sqrt(max_dist2);
    auto rho = max_dist * uv[1];
    auto r = core::sqrt(rho * rho + r2);
    auto dr0 = rho * rho / (r + ctx.radius);
    auto d_min = top - r;
    auto d_max = rho + max_dist;
    auto d = d_min + uv[0] * (d_max - d_min);
    auto mu = d == 0.f ? 1.f : core::clamp((max_dist2 - rho * rho - d * d) / (2.f * r * d), -1.f, 1.f);

    auto constexpr steps = 40u;
    auto t_max = escape(ctx, r, mu);
    auto dt = t_max / f32(steps);
    auto tau = Atmosphere_Spectrum{};
    for (auto s = 0u; s < steps; ++s) {
        auto t = (f32(s) + 0.5f) * dt;
        auto diff = dr0 * (r + ctx.radius) + t * (t + 2.f * r * mu);
        auto ri = core::sqrt(core::max(r2, r2 + diff));
        auto hi = diff / (ri + ctx.radius);
        auto r_m = ctx.rayleigh(hi);
        auto m_m = ctx.mie(hi);
        auto o_m = ctx.ozone(hi);
        tau += (r_m.sigma_t + m_m.sigma_t + o_m.sigma_t) * dt;
    }

    auto T = apply([](fv4 const& v) noexcept { return core::exp(v); }, -tau);
    ctx.transmittance[usize(px[1]) * usize(transmittance_size[0]) + usize(px[0])] = T;
}

[[mttr::kernel]] auto scatter(Atmosphere_Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= scatter_size[0] || px[1] >= scatter_size[1]) return;
    auto uv = (fv2{px} + 0.5f) / fv2{scatter_size};
    auto mu_s = 2.f * uv[0] - 1.f;
    auto h0 = uv[1] * ctx.height;
    auto sun = fv3{core::sqrt(core::max(0.f, 1.f - mu_s * mu_s)), mu_s, 0.f};

    auto constexpr n_dirs = 64u;
    auto constexpr golden = 2.399963229728653f;
    auto l2 = Atmosphere_Spectrum{};
    auto fms = Atmosphere_Spectrum{};

    for (auto i = 0u; i < n_dirs; ++i) {
        auto dy = 1.f - 2.f * (f32(i) + 0.5f) / f32(n_dirs);
        auto rad = core::sqrt(core::max(0.f, 1.f - dy * dy));
        auto phi = golden * f32(i);
        auto dir = fv3{rad * core::cos(phi), dy, rad * core::sin(phi)};
        auto [l_seg, f_seg, hit] = march<true>(ctx, h0, dir, sun);
        l2 += l_seg;
        fms += f_seg;
    }

    auto inv_n = 1.f / f32(n_dirs);
    auto s = (l2 * inv_n) / apply([](fv4 const& v) noexcept { return core::max(v, fv4{1e-4f}); }, 1.f - fms * inv_n);
    ctx.scatter[usize(px[1]) * usize(scatter_size[0]) + usize(px[0])] = s;
}

struct Bake_Context final {
    Atmosphere_Context atmosphere;
    fv3 d;
    f32 cos_sun;
    f32 inv_omega;
    f32 altitude;
    f32 horizon;
    f32 horizon_sky;
    Atmosphere_Spectrum sun_irradiance;
    frw3v output;
    f32* luminance;
};

struct Weight_Context final {
    f32 const* luminance;
    f32* weights;
    uv2 size;
};

auto radiance(Bake_Context const& ctx, fv3 const& wi) noexcept -> Atmosphere_Spectrum {
    auto h0 = core::max(0.001f, ctx.altitude);
    auto [l, f, hit_g] = march<false>(ctx.atmosphere, h0, wi, ctx.d);

    auto spec = l * ctx.sun_irradiance;
    auto cos_g = core::clamp(core::dot(ctx.d, wi), -1.f, 1.f);
    if (!hit_g && cos_g >= ctx.cos_sun) {
        auto sin_g_sqr = core::max(0.f, 1.f - cos_g * cos_g);
        auto cos_psi = core::sqrt(core::max(0.f, 1.f - sin_g_sqr / core::max(1e-12f, 1.f - ctx.cos_sun * ctx.cos_sun)));
        auto t_sun = attenuation(ctx.atmosphere, ctx.atmosphere.radius + h0, wi[1]);
        auto limb = (1.f - atmo_limb_u * (1.f - cos_psi)) / (1.f - atmo_limb_u / 3.f);
        spec += (ctx.sun_irradiance * ctx.inv_omega) * t_sun * limb;
    }

    return spec;
}

[[mttr::kernel]] auto bake(Bake_Context& ctx, uv2 px, uv2) noexcept -> void {
    auto size = uv2{ctx.output.size()};
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto constexpr n = 4u;
    auto spec = Atmosphere_Spectrum{};
    for (auto sy = 0u; sy < n; ++sy)
        for (auto sx = 0u; sx < n; ++sx) {
            auto uv = (fv2{px} + (fv2{f32(sx), f32(sy)} + 0.5f) / f32(n)) / fv2{size};
            auto wi = core::equal_area_to_cartesian(uv);
            if (wi[1] < ctx.horizon - 0.01f) continue;
            spec += radiance(ctx, lift(wi, ctx.horizon_sky));
        }

    spec = apply([](fv4 const& v) noexcept { return core::max(v, fv4{0.f}); }, spec / f32(n * n));
    auto lum = 0.f;
    for (auto k = 0uz; k < 4uz; ++k) {
        lum += core::dot(spec[k], atmo_y_weights[k]);
        for (auto j = 0uz; j < 4uz; ++j)
            ctx.output[uv3{px, u32(k * 4uz + j)}] = fv4{spec[k][j], 0.f, 0.f, 0.f};
    }
    ctx.luminance[usize(px[1]) * usize(size[0]) + usize(px[0])] = lum;
}

[[mttr::kernel]] auto weight(Weight_Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= ctx.size[0] || px[1] >= ctx.size[1]) return;
    auto extent = iv2{ctx.size};
    auto center = iv2{px};
    auto w = 0.f;
    for (auto dy = -2; dy <= 2; ++dy)
        for (auto dx = -2; dx <= 2; ++dx) {
            auto q = uv2{core::clamp(center + iv2{dx, dy}, iv2{0}, extent - 1)};
            w = core::max(w, ctx.luminance[usize(q[1]) * usize(ctx.size[0]) + usize(q[0])]);
        }
    ctx.weights[usize(px[1]) * usize(ctx.size[0]) + usize(px[0])] = w;
}

auto evaluate(ft3v sky, uv2 size, fv2 uv, fv4 const& lambda) noexcept -> fv4 {
    auto half = 0.5f / fv2{size};
    auto p = core::clamp(uv, half, 1.f - half);
    auto z = core::clamp((lambda - atmo_lambda_min) / atmo_lambda_step, fv4{0.f}, fv4{f32(atmo_num_lambda - 1uz)});
    auto w = (z + 0.5f) / f32(atmo_num_lambda);
    auto sample = [&](f32 c, auto) noexcept { return sky[fv3{p[0], p[1], c}][0]; };
    return core::foreach(sample, w);
}

}

Atmosphere_Light::Atmosphere_Light(Descriptor const& desc, core::recorder& recorder) noexcept {
    auto d = core::unit_spherical_to_cartesian(desc.direction);
    auto cos_sun = core::cos(desc.aperture * 0.5f);
    auto inv_omega = 1.f / (2.f * core::pi * core::max(1e-12f, 1.f - cos_sun));
    auto radius = core::max(1.f, desc.radius * 1e-3f);
    auto height = core::max(1.f, desc.height * 1e-3f);
    auto alt_km = core::clamp(desc.altitude * 1e-3f, 0.f, height - 0.1f);
    auto r0 = radius + core::max(0.001f, alt_km);
    auto dip = core::sqrt(core::max(0.f, (r0 - radius) * (r0 + radius))) / r0;
    horizon = -core::max(0.001f, dip);
    auto horizon_sky = -dip + 1e-4f;

    auto trans_lut = buf<Atmosphere_Spectrum>{usize(core::prod(transmittance_size))};
    auto ms_lut = buf<Atmosphere_Spectrum>{usize(core::prod(scatter_size))};

    auto atmo_ctx = Atmosphere_Context{
        trans_lut.ptr,
        ms_lut.ptr,
        radius,
        height,
        Rayleigh_Medium{desc.air},
        Mie_Medium{desc.turbidity},
        Ozone_Medium{desc.ozone},
        desc.albedo,
    };
    auto b_ref = Blackbody_Spectrum{5778.f};
    auto b_cur = Blackbody_Spectrum{desc.temperature};
    auto ratio = [&](fv4 const& wl) noexcept {
        auto eval = [&](f32 l, auto) noexcept { return core::guarded_div(b_cur(l), b_ref(l)); };
        return core::foreach(eval, wl);
    };
    auto tint = apply(ratio, atmo_lambda);

    auto sum_tint = 0.f;
    auto sum_w = 0.f;
    for (auto k = 0uz; k < 4uz; ++k) {
        sum_tint += core::dot(tint[k], atmo_y_weights[k]);
        sum_w += core::sum(atmo_y_weights[k]);
    }
    auto norm = core::guarded_div(sum_w, sum_tint);
    auto sun_irr = atmo_sun_radiance * tint * (sun_omega * norm * desc.intensity / CIE_Y_integral);

    auto baked = frw3{};
    baked.update(VK_FORMAT_R32_SFLOAT, {desc.size, u32(atmo_num_lambda)}, recorder);
    auto lum = buf<f32>{usize(core::prod(desc.size))};
    auto bake_ctx = Bake_Context{
        atmo_ctx,
        d,
        cos_sun,
        inv_omega,
        alt_km,
        horizon,
        horizon_sky,
        sun_irr,
        baked,
        lum.ptr,
    };

    {
        auto enc = core::pipenc{recorder};
        enc.dispatch<transmittance>(atmo_ctx, transmittance_size);
        enc.barrier();
        enc.dispatch<scatter>(atmo_ctx, scatter_size);
        enc.barrier();
        enc.dispatch<bake>(bake_ctx, desc.size);
    }

    sky.update(VK_FORMAT_R32_SFLOAT, {desc.size, u32(atmo_num_lambda)}, recorder);
    core::memonc{recorder}.copy(baked, sky);

    auto weights = buf<f32>{usize(core::prod(desc.size))};
    auto weight_ctx = Weight_Context{lum.ptr, weights.ptr, desc.size};
    core::pipenc{recorder}.dispatch<weight>(weight_ctx, desc.size);
    distr.update(recorder, std::move(weights), desc.size);

    recorder.retain(
        std::move(trans_lut),
        std::move(ms_lut),
        std::move(lum),
        std::move(baked)
    );
}

auto Atmosphere_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    if (r.d[1] <= horizon) return {};
    auto uv = core::cartesian_to_equal_area(core::normalize(r.d));
    return {
        .L = evaluate(sky, distr.size, uv, lambda),
        .wi = r.d,
        .p = r.o + r.d * 65504.f,
        .pdf = distr.pdf(uv) / (4.f * core::pi),
    };
}

auto Atmosphere_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto uv = distr.sample({u[0], u[1]});
    auto wi = core::equal_area_to_cartesian(uv);
    if (wi[1] <= horizon) return {};
    return {
        .L = evaluate(sky, distr.size, uv, ctx.lambda),
        .wi = wi,
        .p = ctx.r.o + wi * 65504.f,
        .pdf = distr.pdf(uv) / (4.f * core::pi),
    };
}

}
