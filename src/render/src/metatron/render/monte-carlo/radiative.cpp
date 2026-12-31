#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/render/monte-carlo/context.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/stl/print.hpp>
#include <bit>

namespace mttr::render {

namespace {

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

template<Sampling S>
struct Hit_Payload final {
    Generator<S> sampler;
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
        } in;
        struct {
            Medium medium;
            core::Transform const* medium_to_render;

            core::Ray ray;
            f32 t{0.f};
            bool surface{false};

            fv4 gamma{0.f};
            fv4 mis_d{0.f};
            fv4 mis_l{0.f};
        } out{};
    };
};

template<Sampling S>
struct Track_Payload final {
    Accel_Interaction acc;
    Generator<S> sampler;

    Medium medium;
    core::Transform const* medium_to_render;
    core::Ray ray;
    f32 t;

    fv4 lambda;
    fv4 gamma{1.f};
    fv4 mis_d{1.f};
    fv4 mis_l{1.f};
};

struct Light_Payload final {
    union {
        struct {
            Light light;
            core::Transform const* local_to_render;
            core::Ray_Context ctx;
            fv3 u;
        } in;
        struct {
            Light_Interaction intr;
            f32 jacobian;
        } out{};
    };
};

template<Luminous L>
[[mttr::visible]] auto light(Light_Payload& p) noexcept -> void {
    auto [light, et, ctx, u] = p.in;
    auto& l = *light.template data<L>();
    auto intr = l.sample(ctx ^ *et, u);
    auto jacobian = 0.f;
    if (intr.pdf != 0.f && intr.L != fv4{0.f}) {
        if constexpr (std::same_as<L, Volume_Light>)
            jacobian = flight_jacobian(*et, intr.wi);
        else
            jacobian = solid_angle_jacobian(*et, intr.wi);
        intr.p = core::expand(intr.p, 1.f) | *et;
        intr.wi = core::normalize(core::expand(intr.wi, 0.f) | *et);
    }
    p.out = {intr, jacobian};
}

template<Sampling S>
auto nee(
    Hit_Payload<S>& p,
    core::Ray_Context const& ctx,
    Emitter const* emitter,
    Divider const* div,
    core::Ray_Context const& l_ctx,
    fv3 const& sn, fv3 const& gn,
    auto&& eval
) noexcept -> void {
    auto e_intr = emitter->sample(l_ctx, p.sampler.generate_1d());
    if (e_intr.pdf == 0.f) return;

    auto lu = p.sampler.generate_2d();
    auto lv = p.sampler.generate_1d();
    auto lp = Light_Payload{.in = {e_intr.light, e_intr.local_to_render, l_ctx, {lu[0], lu[1], lv}}};
    core::cartesian{e_intr.light}([]<typename... Ts>() { return &light<Ts...>; }, lp);

    auto [l_intr, jacobian] = lp.out;
    if (l_intr.pdf == 0.f || l_intr.L == fv4{0.f}) return;
    auto p_e = e_intr.pdf * l_intr.pdf * jacobian;
    if (core::abs(p_e) < core::epsilon<f32>) return;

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
    p.out.mis_d = p.mis_s * s_intr.pdf * l_intr.sigma_maj / p_e;
    p.out.mis_l = p.mis_s;
}

[[mttr::visible]] auto miss(Miss_Payload& p) noexcept -> void {
    auto [lambda, d, u, emitter] = p.in;
    auto ctx = core::Ray_Context{lambda, {{}, d}, {}, false};
    auto e_intr = emitter->sample_infinite(ctx, u);
    if (e_intr.pdf > 0.f) {
        auto l_ctx = ctx ^ *e_intr.local_to_render;
        auto l_intr = e_intr.light(l_ctx.r, l_ctx.lambda);
        auto p_e = emitter->pdf(ctx, e_intr.idx).pdf;
        p.out = {l_intr.L / e_intr.pdf, p_e * l_intr.pdf};
    } else p.out = {};
}

template<Sampling S, std::same_as<Vaccum_Medium> Medium>
[[mttr::visible]] auto march(Hit_Payload<S>& p) noexcept -> void {
    p.out = {};
    p.out.surface = true;
}

template<Sampling S, Participating Medium>
[[mttr::visible]] auto march(Hit_Payload<S>& p) noexcept -> void requires(!std::same_as<Medium, Vaccum_Medium>) {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};
    auto div = acc.divider;
    auto& medium = *(ctx.inside ? div->int_medium : div->ext_medium).template data<Medium>();
    auto medium_to_render = ctx.inside ? div->int_to_render : div->ext_to_render;
    auto det = 0.f;
    if constexpr (std::same_as<Medium, Blackbody_Medium>)
        det = core::abs(core::determinant(medium_to_render->transform));
    auto iter = medium.begin(ctx ^ *medium_to_render, acc.t);
    auto surface = false;
    auto scattered = false;
    auto m_intr = decltype(iter.march(0.f)){};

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
        auto vol = core::prod(med.power.voxel_size) * det;
        return p_e * core::guarded_div(core::dot(dp, dp), vol);
    };

    auto emit = [&](f32 flight_pdf) {
        if (core::max(m_intr.sigma_a * m_intr.sigma_e) <= core::epsilon<f32>) return;
        auto p_l = 0.f;
        if constexpr (std::same_as<Medium, Blackbody_Medium>)
            if (div->material.template is<Interface_Material>()) p_l = vpdf(medium, m_intr.p);
        auto mis_l = p.mis_e * (m_intr.transmittance / flight_pdf) * p_l;
        auto mis_a = core::guarded_div(1.f, core::avg(p.mis_s + mis_l));
        p.emission += mis_a * p.beta * m_intr.sigma_a * m_intr.sigma_e;
    };

    auto scatter = [&]() -> void {
        auto p_s = core::guarded_div(m_intr.sigma_s[0], m_intr.sigma_maj[0]);
        p.beta *= m_intr.sigma_s / p_s;
        p.mis_s *= core::guarded_div(m_intr.sigma_s, m_intr.sigma_maj) / p_s;
        auto point = fv3{core::expand(m_intr.p, 1.f) | *medium_to_render};
        auto l_ctx = ctx;
        l_ctx.r.o = point;
        l_ctx.n = {};
        nee(p, ctx, emitter, div, l_ctx, fv3{0.f}, fv3{0.f}, [&](fv3 const& wi) {
            auto p_intr = m_intr.phase(ctx.r.d, wi);
            return Bsdf_Interaction{p_intr.f, fv4{1.f}, wi, p_intr.pdf};
        });

        auto pq = fq::from_rotation_between(-ctx.r.d, {0.f, 1.f, 0.f});
        auto p_intr = m_intr.phase.sample(core::rotate(ctx, pq), p.sampler.generate_2d());
        p_intr.wi = core::normalize(core::rotate(p_intr.wi, core::conj(pq)));
        if (p_intr.pdf == 0.f) {
            p.beta = fv4{0.f};
            return;
        }
        p.beta *= p_intr.f / p_intr.pdf;
        p.mis_e = p.mis_s / p_intr.pdf;

        auto q = fq::from_rotation_between(core::normalize(ctx.r.d), p_intr.wi);
        auto move = [&](core::Ray const& r) -> core::Ray { return {core::rotate(r.o - ctx.r.o, q) + point, core::rotate(r.d, q)}; };
        p.diff = {move(p.diff.rx), move(p.diff.ry)};
        p.r = {point, p_intr.wi};
        p.n = {};
        p.p_s = point;
    };

    auto null = [&](f32 flight_pdf, f32 p_n) -> bool {
        p.beta *= m_intr.sigma_n / p_n;
        p.mis_s *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        p.mis_e *= m_intr.transmittance * m_intr.sigma_maj / (flight_pdf * p_n);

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

    auto step = [&] -> bool {
        m_intr = iter.march(p.sampler.generate_1d());
        surface = m_intr.t >= acc.t;
        auto spectra_pdf = surface ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        p.beta *= m_intr.transmittance / flight_pdf;
        p.mis_s *= spectra_pdf / flight_pdf;
        if (surface) {
            p.mis_e *= spectra_pdf / flight_pdf;
            return false;
        }
        if constexpr (!std::same_as<Medium, Heterogeneous_Medium>) emit(flight_pdf);

        auto p_a = core::guarded_div(m_intr.sigma_a[0], m_intr.sigma_maj[0]);
        auto p_s = core::guarded_div(m_intr.sigma_s[0], m_intr.sigma_maj[0]);
        auto p_n = core::guarded_div(m_intr.sigma_n[0], m_intr.sigma_maj[0]);
        auto distribution = core::Discrete_Distribution<3>{};
        distribution.update({p_a, p_s, p_n});
        auto mode = distribution.sample(p.sampler.generate_1d());
        if (mode == 0uz) {
            p.beta = fv4{0.f};
            return true;
        } else if (mode == 1uz) {
            scattered = true;
            return true;
        } else {
            return null(flight_pdf, p_n);
        }
    };

    while (!surface)
        if (step()) break;
    p.out = {};
    if (scattered) scatter();
    else if (surface) p.out.surface = true;
}

template<Sampling S, Intersectable Shape, std::same_as<Interface_Material> Material>
[[mttr::visible]] auto hit(Hit_Payload<S>& p) noexcept -> void {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(ctx.r ^ *lt, ctx.n ^ *lt, acc.bary, acc.t, acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.gn = core::normalize(intr.gn | *lt);
    if (ctx.inside) ~intr;
    p.r.o = intr.p - 0.001f * intr.gn;
    p.out = {};
}

template<Sampling S, Intersectable Shape, Surfaced Material>
[[mttr::visible]] auto hit(Hit_Payload<S>& p) noexcept -> void requires(!std::same_as<Material, Interface_Material>) {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto l_intr = shape(ctx.r ^ *lt, ctx.n ^ *lt, acc.bary, acc.t, acc.primitive);
    if (ctx.inside) ~l_intr;
    auto intr = l_intr;
    intr.p = core::expand(l_intr.p, 1.f) | *lt;
    intr.gn = core::normalize(l_intr.gn | *lt);

    auto ldiff = p.diff ^ *lt;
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

    auto degrade = [&] {
        p.beta = {p.beta[0], 0.f, 0.f, 0.f};
        p.mis_s = {p.mis_s[0], 0.f, 0.f, 0.f};
        p.mis_e = {p.mis_e[0], 0.f, 0.f, 0.f};
    };
    if (!!(mat_intr.flags & Bsdf_Flags::degraded)) degrade();

    intr.n = core::normalize(mat_intr.normal | *lt);
    p.out = {};
    auto bq = fq::from_rotation_between(intr.n, {0.f, 1.f, 0.f});
    auto n_e = !!(mat_intr.flags & Bsdf_Flags::transmissive) ? fv3{0.f} : intr.n;

    if constexpr (!std::same_as<Material, Dielectric_Material> && !std::same_as<Material, Conductor_Material>) {
        auto l_ctx = ctx;
        l_ctx.r.o = intr.p;
        l_ctx.n = n_e;
        nee(p, ctx, emitter, div, l_ctx, intr.n, intr.gn, [&](fv3 const& wi) {
            auto wo = core::normalize(core::rotate(ctx.r.d, bq));
            auto wl = core::normalize(core::rotate(wi, bq));
            auto b_intr = mat_intr.bsdf(wo, wl);
            b_intr.f *= core::abs(core::dot(wi, intr.n));
            return b_intr;
        });
    }

    auto cu = p.sampler.generate_1d();
    auto du = p.sampler.generate_2d();
    auto b_ctx = core::rotate(ctx, bq);
    b_ctx.r.d = core::normalize(b_ctx.r.d);
    auto b_intr = mat_intr.bsdf.sample(b_ctx, {cu, du[0], du[1]});
    if (b_intr.pdf == 0.f) {
        p.beta = fv4{0.f};
        return;
    }

    auto crossed = b_intr.wi[1] < 0.f;
    auto trace_n = (crossed ? -1.f : 1.f) * intr.gn;
    b_intr.f *= core::abs(core::unit_to_cos_theta(b_intr.wi));
    b_intr.wi = core::normalize(core::rotate(b_intr.wi, core::conj(bq)));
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

template<Sampling S, Intersectable Shape, Participating Medium>
[[mttr::visible]] auto track(Track_Payload<S>& p) noexcept -> void {
    auto inside = !p.acc.front;
    auto l_ctx = core::Ray_Context{p.lambda, p.ray, fv3{0.f}, inside};
    auto& medium = *p.medium.template data<Medium>();
    auto seg = core::min(p.acc.t, p.t);
    auto iter = medium.begin(l_ctx ^ *p.medium_to_render, seg);
    auto boundary = false;

    auto march = [&] -> bool {
        auto m_intr = iter.march(p.sampler.generate_1d());
        boundary = m_intr.t >= seg;
        auto spectra_pdf = boundary ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        p.gamma *= m_intr.transmittance / flight_pdf;
        p.mis_d *= spectra_pdf / flight_pdf;
        p.mis_l *= spectra_pdf / flight_pdf;
        if (boundary) return false;

        p.gamma *= m_intr.sigma_n;
        p.mis_d *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj);
        if (p.gamma == fv4{0.f}) return true;

        if (core::max(p.gamma * core::guarded_div(1.f, core::avg(p.mis_d + p.mis_l))) < 0.05f) {
            if (p.sampler.generate_1d() > 0.25f) {
                p.gamma = fv4{0.f};
                return true;
            }
            p.gamma /= 0.25f;
        }
        return false;
    };

    if constexpr (!std::same_as<Medium, Vaccum_Medium>)
        while (!boundary)
            if (march()) return;

    if (p.acc.t >= p.t - 0.001f) {
        p.t = 0.f;
        return;
    }

    auto div = p.acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(p.ray ^ *lt, fv3{0.f}, p.acc.bary, p.acc.t, p.acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.gn = core::normalize(intr.gn | *lt);

    auto face_n = inside ? -intr.gn : intr.gn;
    p.ray.o = intr.p - 0.001f * face_n;
    p.t -= p.acc.t;
    p.medium = inside ? div->ext_medium : div->int_medium;
    p.medium_to_render = inside ? div->ext_to_render : div->int_to_render;
}

template<Sampling S>
[[mttr::raygen]] auto sample(Monte_Carlo_Context& ctx, uv2 px) noexcept -> void {
    auto size = ctx.film->image_size;
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto sp = Generator<S>{ctx.sampler.data<S>(), {{}, 0, ctx.seed}};
    sp.start(px, size, ctx.sample_index, ctx.film->spp);
    auto fixel = (*ctx.film)(ctx.filter, px, sp.generate_pixel_2d());
    auto s = Camera{}.sample(ctx.lens, fixel.position, fixel.dxdy, sp.generate_2d());
    auto spec = Stochastic_Spectrum{sp.generate_1d()};

    auto volumetric = ctx.integrator.data<Radiative_Integrator>()->volumetric;
    auto hp = Hit_Payload<S>{};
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
        auto marching = volumetric && div && !medium.template is<Vaccum_Medium>();
        auto mcart = marching ? core::cartesian{medium} : core::cartesian{};
        if (volumetric) core::ser::reorder(marching ? u32(mcart.index()) + 1u : 0u, u32(std::bit_width(mcart.total)));

        auto surface = true;
        if (marching) {
            hp.in = {spec.lambda, ctx.emitter, acc};
            mcart([]<typename... Ts>() { return &march<S, Ts...>; }, hp);
            surface = hp.out.surface;
        }

        auto hcart = div && surface ? core::cartesian{div->shape, div->material} : core::cartesian{};
        core::ser::reorder(div && surface ? u32(hcart.index()) + 1u : 0u, u32(std::bit_width(hcart.total)));
        if (!div) {
            auto mp = Miss_Payload{.in = {spec.lambda, hp.r.d, hp.sampler.generate_1d(), ctx.emitter}};
            miss(mp);
            auto mis_w = core::guarded_div(1.f, core::avg(hp.mis_s + hp.mis_e * mp.out.pdf));
            hp.emission += hp.beta * mis_w * mp.out.L;
            break;
        }

        if (surface) {
            hp.in = {spec.lambda, ctx.emitter, acc};
            hcart([]<typename... Ts>() { return &hit<S, Ts...>; }, hp);
        }
        if (hp.out.gamma == fv4{0.f}) continue;

        if (auto q = core::max(hp.out.gamma * core::guarded_div(1.f, core::avg(hp.out.mis_d + hp.out.mis_l))); q < 0.05f) {
            if (hp.sampler.generate_1d() > 0.25f) continue;
            hp.out.gamma /= 0.25f;
        }

        auto occlusion = Accel_Flags(Accel_Flags::hit_first | Accel_Flags::skip_interface);
        if (hp.out.t > 0.001f && (*ctx.accel)(hp.out.ray, occlusion, {0.f, hp.out.t - 0.001f}).divider) continue;

        if (volumetric && hp.out.t > 0.001f && hp.out.gamma != fv4{0.f}) {
            auto tp = Track_Payload<S>{
                .sampler = hp.sampler,
                .medium = hp.out.medium,
                .medium_to_render = hp.out.medium_to_render,
                .ray = hp.out.ray,
                .t = hp.out.t,
                .lambda = spec.lambda,
                .gamma = hp.out.gamma,
                .mis_d = hp.out.mis_d,
                .mis_l = hp.out.mis_l,
            };
            while (tp.t > 0.001f && tp.gamma != fv4{0.f}) {
                auto tacc = (*ctx.accel)(tp.ray, Accel_Flags::only_interface, {0.f, core::high<f32>});
                auto div = tacc.divider;
                if (!div) break;
                tp.acc = tacc;
                core::cartesian{div->shape, tp.medium}([]<typename... Ts>() { return &track<S, Ts...>; }, tp);
            }
            hp.sampler = tp.sampler;
            hp.out.gamma = tp.gamma;
            hp.out.mis_d = tp.mis_d;
            hp.out.mis_l = tp.mis_l;
        }
        if (hp.out.gamma == fv4{0.f}) continue;

        auto mis_u = core::guarded_div(1.f, core::avg(hp.out.mis_d + hp.out.mis_l));
        hp.emission += hp.out.gamma * mis_u;
    }

    auto Li = Stochastic_Spectrum{spec.lambda, hp.emission};
    Li.value /= s.pdf;
    fixel = Li;
}

}

auto Radiative_Integrator::trace(core::recorder& r, Monte_Carlo_Context& ctx) const noexcept -> void {
    auto* film = twinv<Film>{ctx.film}.host();
    ctx.sampler.visit([&]<Sampling S>(S*) noexcept {
        core::pipenc{r}.dispatch<sample<S>, S>(ctx, film->image_size);
    });
}

}
