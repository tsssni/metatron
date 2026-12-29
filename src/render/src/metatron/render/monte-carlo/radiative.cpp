#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/render/monte-carlo/context.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/stl/print.hpp>
#include <bit>

namespace mttr::render {

struct Shadow final {
    Medium medium;
    core::Transform const* medium_to_render;

    core::Ray ray;
    f32 t{0.f};

    fv4 gamma{0.f};
    fv4 mis{0.f};
};

struct Miss_Payload final {
    union {
        struct {
            fv4 lambda;
            fv3 d;
            f32 u;
            Emitter const* emitter;
        } in;
        struct {
            fv4 L{0.f};
            f32 pdf{0.f};
        } out{};
    };
};

struct Hit_Payload final {
    Generator sampler;
    core::Ray r;
    fv3 n;
    fv3 p_s;
    core::Ray_Differential diff;

    fv4 emission{0.f};
    fv4 beta{1.f};
    fv4 mis_s{1.f};
    fv4 mis_e{0.f};

    union {
        struct {
            fv4 lambda;
            Emitter const* emitter;
            Accel_Interaction acc;
            bool volumetric;
        } in;
        Shadow out{};
    };
};

struct Track_Payload final {
    Generator sampler;
    Medium medium;
    core::Transform const* medium_to_render;
    core::Ray ray;
    f32 t;

    union {
        struct {
            fv4 lambda;
            Accel_Interaction acc;
        } in;
        struct {
            fv4 gamma{1.f};
            fv4 mis{1.f};
        } out{};
    };
};

[[mttr::visible]] auto miss(Miss_Payload& p) noexcept -> void {
    auto [lambda, d, u, emitter] = p.in;
    p.out = {};
    auto ctx = core::Ray_Context{lambda, {{}, d}, {}, false};
    auto e_intr = emitter->sample_infinite(ctx, u);
    if (e_intr.pdf > 0.f) {
        auto l_ctx = ctx ^ *e_intr.local_to_render;
        auto l_intr = e_intr.light(l_ctx.r, l_ctx.lambda);
        auto p_e = emitter->pdf(ctx, e_intr.idx).pdf;
        p.out = {l_intr.L / e_intr.pdf, p_e * l_intr.pdf};
    }
}

template<Intersectable Shape, Surfaced Material, Participating Medium>
[[mttr::visible]] auto hit(Hit_Payload& p) noexcept -> void {
    auto [lambda, emitter, acc, volumetric] = p.in;
    p.out = {};
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(ctx.r ^ *lt, ctx.n ^ *lt, acc.bary, acc.t, acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.n = core::normalize(intr.n | *lt);
    intr.gn = core::normalize(intr.gn | *lt);

    auto nee = [&](core::Ray_Context const& l_ctx, fv3 const& sn, fv3 const& gn, auto&& eval) {
        auto e_intr = emitter->sample(l_ctx, p.sampler.generate_1d());
        if (e_intr.pdf == 0.f) return;

        auto et = e_intr.local_to_render;
        auto lu = p.sampler.generate_2d();
        auto lv = p.sampler.generate_1d();
        auto l_intr = e_intr.light.sample(l_ctx ^ *et, {lu[0], lu[1], lv});
        if (l_intr.pdf == 0.f || l_intr.L == fv4{0.f}) return;
        auto jacobian = e_intr.light.is<Volume_Light>() ? flight_jacobian(*et, l_intr.wi) : solid_angle_jacobian(*et, l_intr.wi);
        auto p_e = e_intr.pdf * l_intr.pdf * jacobian;
        if (core::abs(p_e) < core::epsilon<f32>) return;

        l_intr.p = core::expand(l_intr.p, 1.f) | *et;
        l_intr.wi = core::normalize(core::expand(l_intr.wi, 0.f) | *et);
        l_intr.pdf = p_e;

        if (gn != fv3{0.f} && (core::dot(l_intr.wi, gn) > 0.f) != (core::dot(l_intr.wi, sn) > 0.f)) return;
        auto s_intr = eval(l_intr.wi);
        if (s_intr.pdf == 0.f) return;
        auto side = core::dot(l_intr.wi, gn) < 0.f ? -1.f : 1.f;
        auto inside = (side > 0.f) == ctx.inside;

        p.out.medium = inside ? div->int_medium : div->ext_medium;
        p.out.medium_to_render = inside ? div->int_to_render : div->ext_to_render;
        p.out.ray = {l_ctx.r.o + 0.001f * side * gn, l_intr.wi};
        p.out.t = !core::isvalid(l_intr.t) ? l_intr.t : core::length(l_intr.p - p.out.ray.o);
        p.out.gamma = p.beta * s_intr.f * l_intr.L / p_e;
        p.out.mis = p.mis_s * s_intr.pdf * l_intr.sigma_maj / p_e + p.mis_s;
    };

    auto& medium = *(ctx.inside ? div->int_medium : div->ext_medium).template data<Medium>();
    auto medium_to_render = ctx.inside ? div->int_to_render : div->ext_to_render;
    auto iter = medium.begin(ctx ^ *medium_to_render, intr.t);
    auto surface = false;

    auto vpdf = [&](auto const& med, fv3 const& pos) noexcept -> f32 {
        auto dims = med.power.dimensions();
        if (p.mis_e == fv4{0.f} || !ctx.inside || div->emitter_idx == ~0u || core::prod(dims) == 0u)
            return 0.f;
        auto ijk = med.power.to_index(pos);
        if (!med.power.inside(ijk)) return 0.f;
        auto prim = u32(med.power.to_linear(ijk));
        auto stx = core::Ray_Context{ctx.lambda, {p.p_s, ctx.r.d}, ctx.n, false};
        auto p_e = emitter->pdf(stx, div->emitter_idx + prim).pdf;
        auto dp = fv3{core::expand(pos, 1.f) | *medium_to_render} - p.p_s;
        auto det = core::abs(core::determinant(medium_to_render->transform));
        auto vol = core::prod(med.power.voxel_size) * det;
        return p_e * core::guarded_div(core::dot(dp, dp), vol);
    };

    auto emit = [&](auto const& m_intr, f32 flight_pdf) {
        if (core::max(m_intr.sigma_a * m_intr.sigma_e) <= core::epsilon<f32>) return;
        auto p_l = 0.f;
        if constexpr (std::same_as<Material, Interface_Material> && std::same_as<Medium, Heterogeneous_Medium>)
            p_l = vpdf(medium, m_intr.p);
        auto mis_l = p.mis_e * (m_intr.transmittance / flight_pdf) * p_l;
        auto mis_a = core::guarded_div(1.f, core::avg(p.mis_s + mis_l));
        p.emission += mis_a * p.beta * m_intr.sigma_a * m_intr.sigma_e;
    };

    auto scatter = [&](auto const& m_intr, f32 p_s) -> bool {
        p.beta *= m_intr.sigma_s / p_s;
        p.mis_s *= core::guarded_div(m_intr.sigma_s, m_intr.sigma_maj) / p_s;
        auto point = fv3{core::expand(m_intr.p, 1.f) | *medium_to_render};
        auto l_ctx = ctx;
        l_ctx.r.o = point;
        l_ctx.n = {};
        nee(l_ctx, fv3{0.f}, fv3{0.f}, [&](fv3 const& wi) {
            auto p_intr = m_intr.phase(ctx.r.d, wi);
            return Bsdf_Interaction{p_intr.f, fv4{1.f}, wi, p_intr.pdf};
        });

        auto pt = core::Transform{};
        pt.transform = fm44{fq::from_rotation_between(-ctx.r.d, {0.f, 1.f, 0.f})};
        pt.inv_transform = core::transpose(pt.transform);
        auto p_intr = m_intr.phase.sample(ctx | pt, p.sampler.generate_2d());
        p_intr.wi = core::normalize(core::expand(p_intr.wi, 0.f) ^ pt);
        if (p_intr.pdf == 0.f) {
            p.beta = fv4{0.f};
            return true;
        }
        p.beta *= p_intr.f / p_intr.pdf;
        p.mis_e = p.mis_s / p_intr.pdf;

        auto translate = [](fv3 const& t) { auto m = fm44{1.f}; for (auto i = 0; i < 3; i++) m[i][3] = t[i]; return m; };
        auto rot = fm44{fq::from_rotation_between(core::normalize(ctx.r.d), p_intr.wi)};
        p.diff = p.diff | core::Transform{translate(-ctx.r.o) | rot | translate(point)};
        p.r = {point, p_intr.wi};
        p.n = {};
        p.p_s = point;
        return true;
    };

    auto null = [&](auto const& m_intr, f32 flight_pdf, f32 p_n) -> bool {
        p.beta *= m_intr.sigma_n / p_n;
        p.mis_s *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        p.mis_e *= m_intr.transmittance * m_intr.sigma_n / (flight_pdf * p_n);

        auto q = core::max(p.beta * core::guarded_div(1.f, core::avg(p.mis_s)));
        if (q < 1.f) {
            if (p.sampler.generate_1d() > q) {
                p.beta = fv4{0.f};
                return true;
            }
            p.beta /= q;
        }
        return false;
    };

    auto march = [&] -> bool {
        auto m_intr = iter.march(p.sampler.generate_1d());
        surface = m_intr.t >= intr.t;
        auto spectra_pdf = surface ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        p.beta *= m_intr.transmittance / flight_pdf;
        p.mis_s *= spectra_pdf / flight_pdf;
        if (surface) {
            p.mis_e *= spectra_pdf / flight_pdf;
            return false;
        }
        emit(m_intr, flight_pdf);

        auto p_a = core::guarded_div(m_intr.sigma_a[0], m_intr.sigma_maj[0]);
        auto p_s = core::guarded_div(m_intr.sigma_s[0], m_intr.sigma_maj[0]);
        auto p_n = core::guarded_div(m_intr.sigma_n[0], m_intr.sigma_maj[0]);
        auto distribution = core::Discrete_Distribution<3>{};
        distribution.update({p_a, p_s, p_n});
        auto mode = distribution.sample(p.sampler.generate_1d());
        if (mode == 0uz) {
            p.beta = fv4{0.f};
            return true;
        } else if (mode == 1uz) return scatter(m_intr, p_s);
        else return null(m_intr, flight_pdf, p_n);
    };

    if (volumetric)
        while (!surface)
            if (march()) return;

    if (ctx.inside) ~intr;
    auto ldiff = p.diff ^ *lt;
    auto l_intr = intr;
    l_intr.p = core::shrink(core::expand(l_intr.p, 1.f) ^ *lt);
    l_intr.n = core::normalize(l_intr.n ^ *lt);
    auto duvdxy = grad(ldiff, l_intr);
    auto& material = *div->material.template data<Material>();
    auto mat_intr = material.sample(ctx, l_intr, duvdxy);

    if (!ctx.inside && core::max(mat_intr.emission) > core::epsilon<f32>) {
        auto stx = core::Ray_Context{ctx.lambda, {p.p_s, ctx.r.d}, ctx.n, false};
        auto p_e = div->emitter_idx != ~0u ? emitter->pdf(stx, div->emitter_idx + acc.primitive).pdf : 0.f;
        auto s_pdf = shape.pdf(stx.r ^ *lt, stx.n ^ *lt, acc.primitive);
        auto wl = core::normalize(fv3{core::expand(stx.r.d, 0.f) ^ *lt});
        p.mis_e *= p_e * s_pdf * solid_angle_jacobian(*lt, wl);
        auto mis_w = core::guarded_div(1.f, core::avg(p.mis_s + p.mis_e));
        p.emission += mis_w * p.beta * mat_intr.emission;
    }

    intr.n = core::normalize(mat_intr.normal | *lt);
    if constexpr (std::same_as<Material, Interface_Material>) {
        p.r.o = intr.p - 0.001f * intr.gn;
        return;
    }

    auto degrade = [&] {
        p.beta = {p.beta[0], 0.f, 0.f, 0.f};
        p.mis_s = {p.mis_s[0], 0.f, 0.f, 0.f};
        p.mis_e = {p.mis_e[0], 0.f, 0.f, 0.f};
    };
    if (!!(mat_intr.flags & Bsdf_Flags::degraded)) degrade();

    auto bt = core::Transform{};
    bt.transform = fm44{fq::from_rotation_between(intr.n, {0.f, 1.f, 0.f})};
    bt.inv_transform = core::transpose(bt.transform);

    auto n_e = !!(mat_intr.flags & Bsdf_Flags::transmissive) ? fv3{0.f} : intr.n;
    auto l_ctx = ctx;
    l_ctx.r.o = intr.p;
    l_ctx.n = n_e;
    nee(l_ctx, intr.n, intr.gn, [&](fv3 const& wi) {
        auto wo = core::normalize(core::expand(ctx.r.d, 0.f) | bt);
        auto wl = core::normalize(core::expand(wi, 0.f) | bt);
        auto b_intr = mat_intr.bsdf(wo, wl);
        b_intr.f *= core::abs(core::dot(wi, intr.n));
        return b_intr;
    });

    auto cu = p.sampler.generate_1d();
    auto du = p.sampler.generate_2d();
    auto b_ctx = ctx | bt;
    b_ctx.r.d = core::normalize(b_ctx.r.d);
    auto b_intr = mat_intr.bsdf.sample(b_ctx, {cu, du[0], du[1]});
    if (b_intr.pdf == 0.f) {
        p.beta = fv4{0.f};
        return;
    }

    auto crossed = b_intr.wi[1] < 0.f;
    auto trace_n = (crossed ? -1.f : 1.f) * intr.gn;
    b_intr.f *= core::abs(core::unit_to_cos_theta(b_intr.wi));
    b_intr.wi = core::normalize(core::expand(b_intr.wi, 0.f) ^ bt);
    if ((core::dot(b_intr.wi, intr.gn) < 0.f) != crossed) {
        p.beta = fv4{0.f};
        return;
    }

    auto l_wo = -core::normalize(core::shrink(core::expand(ctx.r.d, 0.f) ^ *lt));
    auto l_wi = core::normalize(core::shrink(core::expand(b_intr.wi, 0.f) ^ *lt));
    auto specular = !!(b_intr.flags & Bsdf_Flags::specular);
    auto degraded = !!(b_intr.flags & Bsdf_Flags::degraded);
    p.diff = propagate(ldiff, l_intr, duvdxy, l_wo, l_wi, b_intr.eta) | *lt;
    p.r = {intr.p + 0.001f * trace_n, b_intr.wi};
    p.n = n_e;
    p.p_s = p.r.o;
    p.beta *= b_intr.f / b_intr.pdf;
    p.mis_e = specular ? fv4{0.f} : p.mis_s / b_intr.pdf;
    if (degraded) degrade();
}

template<Intersectable Shape, Participating Medium>
[[mttr::visible]] auto track(Track_Payload& p) noexcept -> void {
    auto [lambda, acc] = p.in;
    p.out = {fv4{1.f}, fv4{1.f}};

    auto n = fv3{0.f};
    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(p.ray ^ *lt, n ^ *lt, acc.bary, acc.t, acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.n = core::normalize(intr.n | *lt);
    intr.gn = core::normalize(intr.gn | *lt);

    auto l_ctx = core::Ray_Context{lambda, p.ray, n, !acc.front};
    auto& medium = *p.medium.template data<Medium>();
    auto seg = core::min(intr.t, p.t);
    auto iter = medium.begin(l_ctx ^ *p.medium_to_render, seg);
    auto boundary = false;

    auto march = [&] -> bool {
        auto m_intr = iter.march(p.sampler.generate_1d());
        boundary = m_intr.t >= seg;
        auto spectra_pdf = boundary ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        p.out.gamma *= m_intr.transmittance / flight_pdf;
        p.out.mis *= spectra_pdf / flight_pdf;
        if (boundary) return false;

        auto p_n = core::guarded_div(m_intr.sigma_n[0], m_intr.sigma_maj[0]);
        if (p.sampler.generate_1d() >= p_n) {
            p.out.gamma = fv4{0.f};
            return true;
        }
        p.out.gamma *= m_intr.sigma_n / p_n;
        p.out.mis *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        return false;
    };

    while (!boundary)
        if (march()) return;

    if (intr.t >= p.t - 0.001f) {
        p.t = 0.f;
        return;
    }

    auto face_n = l_ctx.inside ? -intr.gn : intr.gn;
    p.ray.o = intr.p - 0.001f * face_n;
    p.t -= intr.t;
    p.medium = l_ctx.inside ? div->ext_medium : div->int_medium;
    p.medium_to_render = l_ctx.inside ? div->ext_to_render : div->int_to_render;
}

[[mttr::raygen]] auto sample(Monte_Carlo_Context& ctx, uv2 px) noexcept -> void {
    auto size = ctx.film->image_size;
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto sp = Generator{ctx.sampler, {{}, 0, ctx.seed}};
    sp.start(px, size, ctx.sample_index, ctx.film->spp);
    auto fixel = (*ctx.film)(ctx.filter, px, sp.generate_pixel_2d());
    auto s = Camera{}.sample(ctx.lens, fixel.position, fixel.dxdy, sp.generate_2d());
    auto spec = Stochastic_Spectrum{sp.generate_1d()};

    auto hp = Hit_Payload{};
    hp.sampler = sp;
    hp.r = s.r ^ *ctx.camera;
    hp.p_s = hp.r.o;
    hp.diff = s.diff ^ *ctx.camera;

    for (auto bounce = 0u; bounce < ctx.film->depth && hp.beta != fv4{0.f}; bounce += hp.r.o == hp.p_s) {
        auto q = core::max(hp.beta * core::guarded_div(1.f, core::avg(hp.mis_s)));
        if (q < 1.f) {
            if (hp.sampler.generate_1d() > q) break;
            hp.beta /= q;
        }

        auto acc = (*ctx.accel)(hp.r, Accel_Flags(0), {0.f, core::high<f32>});
        auto div = acc.divider;
        auto medium = div ? (acc.front ? div->ext_medium : div->int_medium) : Medium{};
        auto cart = div ? core::cartesian{div->shape, div->material, medium} : core::cartesian{};
        core::ser::reorder(div ? u32(cart.index()) + 1u : 0u, u32(std::bit_width(cart.total)));
        if (!div) {
            auto mp = Miss_Payload{.in = {spec.lambda, hp.r.d, hp.sampler.generate_1d(), ctx.emitter}};
            miss(mp);
            auto mis_w = core::guarded_div(1.f, core::avg(hp.mis_s + hp.mis_e * mp.out.pdf));
            hp.emission += hp.beta * mis_w * mp.out.L;
            break;
        }

        hp.in = {spec.lambda, ctx.emitter, acc, ctx.integrator.data<Radiative_Integrator>()->volumetric};
        cart([]<typename... Ts>() { return &hit<Ts...>; }, hp);
        if (hp.out.gamma == fv4{0.f}) continue;

        if (auto q = core::max(hp.out.gamma * core::guarded_div(1.f, core::avg(hp.out.mis))); q < 0.05f) {
            if (hp.sampler.generate_1d() > 0.25f) continue;
            hp.out.gamma /= 0.25f;
        }

        auto occlusion = Accel_Flags(Accel_Flags::hit_first | Accel_Flags::skip_interface);
        if (hp.out.t > 0.001f && (*ctx.accel)(hp.out.ray, occlusion, {0.f, hp.out.t - 0.001f}).divider) continue;

        auto volumetric = ctx.integrator.data<Radiative_Integrator>()->volumetric;
        if (volumetric && hp.out.t > 0.001f && hp.out.gamma != fv4{0.f}) {
            auto tp = Track_Payload{
                .sampler = hp.sampler,
                .medium = hp.out.medium,
                .medium_to_render = hp.out.medium_to_render,
                .ray = hp.out.ray,
                .t = hp.out.t,
            };
            while (tp.t > 0.001f && hp.out.gamma != fv4{0.f}) {
                auto tacc = (*ctx.accel)(tp.ray, Accel_Flags::only_interface, {0.f, core::high<f32>});
                auto div = tacc.divider;
                if (!div) break;
                tp.in = {spec.lambda, tacc};
                core::cartesian{div->shape, tp.medium}([]<typename... Ts>() { return &track<Ts...>; }, tp);
                hp.out.gamma *= tp.out.gamma;
                hp.out.mis *= tp.out.mis;
            }
            hp.sampler = tp.sampler;
        }
        if (hp.out.gamma == fv4{0.f}) continue;

        auto mis_u = core::guarded_div(1.f, core::avg(hp.out.mis));
        hp.emission += hp.out.gamma * mis_u;
    }

    auto Li = Stochastic_Spectrum{spec.lambda, hp.emission};
    Li.value /= s.pdf;
    fixel = Li;
}

auto Radiative_Integrator::trace(core::recorder& r, Monte_Carlo_Context& ctx) const noexcept -> void {
    auto* film = twinv<Film>{ctx.film}.host();
    core::pipenc{r}.dispatch<sample>(ctx, film->image_size);
}

}
