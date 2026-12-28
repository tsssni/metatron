#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/render/monte-carlo/context.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/stl/print.hpp>
#include <bit>

namespace mttr::render {

struct Path final {
    Generator sampler;
    core::Ray_Context ctx;
    core::Ray_Context stx;
    core::Ray_Differential diff;

    fv4 emission{0.f};
    fv4 beta{1.f};
    fv4 mis_s{1.f};
    fv4 mis_e{0.f};
};

struct Shadow final {
    core::Ray ray;
    Medium medium;
    core::Transform const* medium_to_render;

    f32 t{0.f};
    fv4 gamma{0.f};
    fv4 mis_d{0.f};
    fv4 mis_l{0.f};
};

[[mttr::visible]] auto miss(Emitter const& emitter, Path& path) noexcept -> void {
    auto e_intr = emitter.sample_infinite(path.ctx, path.sampler.generate_1d());
    if (e_intr.pdf > 0.f) {
        auto l_ctx = path.ctx ^ *e_intr.local_to_render;
        auto l_intr = e_intr.light(l_ctx.r, l_ctx.lambda);
        auto p_e = emitter.pdf(path.stx, e_intr.idx).pdf;
        path.mis_e *= p_e * l_intr.pdf;
        auto mis_w = core::guarded_div(1.f, core::avg(path.mis_s + path.mis_e));
        path.emission += path.beta * mis_w * l_intr.L / e_intr.pdf;
    }
    path.beta = fv4{0.f};
}

template<Intersectable Shape, Surfaced Material, Participating Medium>
[[mttr::visible]] auto hit(Emitter const& emitter, Accel_Interaction const& acc, bool volumetric, Path& path, Shadow& sh) noexcept -> void {
    auto& div = acc.divider;
    auto& sp = path.sampler;
    sh.gamma = fv4{0.f};

    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(path.ctx.r ^ *lt, path.ctx.n ^ *lt, acc.bary, acc.t, acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.n = core::normalize(intr.n | *lt);
    intr.gn = core::normalize(intr.gn | *lt);
    path.ctx.inside = !acc.front;

    auto nee = [&](core::Ray_Context const& l_ctx, fv3 const& sn, fv3 const& gn, auto&& eval) {
        auto e_intr = emitter.sample(l_ctx, sp.generate_1d());
        if (e_intr.pdf == 0.f) return;

        auto et = e_intr.local_to_render;
        auto lu = sp.generate_2d();
        auto lv = sp.generate_1d();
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
        auto inside = (side > 0.f) == path.ctx.inside;

        sh.medium = inside ? div->int_medium : div->ext_medium;
        sh.medium_to_render = inside ? div->int_to_render : div->ext_to_render;
        sh.ray = {l_ctx.r.o + 0.001f * side * gn, l_intr.wi};
        sh.t = !core::isvalid(l_intr.t) ? l_intr.t : core::length(l_intr.p - sh.ray.o);
        sh.gamma = path.beta * s_intr.f * l_intr.L / p_e;
        sh.mis_d = path.mis_s * s_intr.pdf * l_intr.sigma_maj / p_e;
        sh.mis_l = path.mis_s;
    };

    auto& medium = *(path.ctx.inside ? div->int_medium : div->ext_medium).template data<Medium>();
    auto medium_to_render = path.ctx.inside ? div->int_to_render : div->ext_to_render;
    auto iter = medium.begin(path.ctx ^ *medium_to_render, intr.t);
    auto surface = false;

    auto vpdf = [&](auto const& med, fv3 const& p) noexcept -> f32 {
        auto dims = med.power.dimensions();
        if (path.mis_e == fv4{0.f} || !path.ctx.inside || div->emitter_idx == ~0u || core::prod(dims) == 0uz)
            return 0.f;
        auto ijk = med.power.to_index(p);
        if (!med.power.inside(ijk)) return 0.f;
        auto prim = u32(med.power.to_linear(ijk));
        auto p_e = emitter.pdf(path.stx, div->emitter_idx + prim).pdf;
        auto dp = fv3{core::expand(p, 1.f) | *medium_to_render} - path.stx.r.o;
        auto det = core::abs(core::determinant(medium_to_render->transform));
        auto vol = core::prod(med.power.voxel_size) * det;
        return p_e * core::guarded_div(core::dot(dp, dp), vol);
    };

    auto emit = [&](auto const& m_intr, f32 flight_pdf) {
        if (core::max(m_intr.sigma_a * m_intr.sigma_e) <= core::epsilon<f32>) return;
        auto p_l = 0.f;
        if constexpr (std::same_as<Material, Interface_Material> && std::same_as<Medium, Heterogeneous_Medium>)
            p_l = vpdf(medium, m_intr.p);
        auto mis_l = path.mis_e * (m_intr.transmittance / flight_pdf) * p_l;
        auto mis_a = core::guarded_div(1.f, core::avg(path.mis_s + mis_l));
        path.emission += mis_a * path.beta * m_intr.sigma_a * m_intr.sigma_e;
    };

    auto scatter = [&](auto const& m_intr, f32 p_s) -> bool {
        path.beta *= m_intr.sigma_s / p_s;
        path.mis_s *= core::guarded_div(m_intr.sigma_s, m_intr.sigma_maj) / p_s;
        auto point = fv3{core::expand(m_intr.p, 1.f) | *medium_to_render};
        auto l_ctx = path.ctx;
        l_ctx.r.o = point;
        l_ctx.n = {};
        nee(l_ctx, fv3{0.f}, fv3{0.f}, [&](fv3 const& wi) {
            auto p_intr = m_intr.phase(path.ctx.r.d, wi);
            return Bsdf_Interaction{p_intr.f, fv4{1.f}, wi, p_intr.pdf};
        });

        auto pt = core::Transform{};
        pt.transform = fm44{fq::from_rotation_between(-path.ctx.r.d, {0.f, 1.f, 0.f})};
        pt.inv_transform = core::transpose(pt.transform);
        auto p_intr = m_intr.phase.sample(path.ctx | pt, sp.generate_2d());
        p_intr.wi = core::normalize(core::expand(p_intr.wi, 0.f) ^ pt);
        if (p_intr.pdf == 0.f) {
            path.beta = fv4{0.f};
            return true;
        }
        path.beta *= p_intr.f / p_intr.pdf;
        path.mis_e = path.mis_s / p_intr.pdf;

        auto translate = [](fv3 const& t) { auto m = fm44{1.f}; for (auto i = 0; i < 3; i++) m[i][3] = t[i]; return m; };
        auto rot = fm44{fq::from_rotation_between(core::normalize(path.diff.r.d), p_intr.wi)};
        path.diff = path.diff | core::Transform{translate(-path.diff.r.o) | rot | translate(point)};
        path.ctx.r = {point, p_intr.wi};
        path.ctx.n = {};
        path.stx = path.ctx;
        return true;
    };

    auto null = [&](auto const& m_intr, f32 flight_pdf, f32 p_n) -> bool {
        path.beta *= m_intr.sigma_n / p_n;
        path.mis_s *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        path.mis_e *= m_intr.transmittance * m_intr.sigma_n / (flight_pdf * p_n);

        auto q = core::max(path.beta * core::guarded_div(1.f, core::avg(path.mis_s)));
        if (q < 1.f) {
            if (sp.generate_1d() > q) {
                path.beta = fv4{0.f};
                return true;
            }
            path.beta /= q;
        }
        return false;
    };

    auto march = [&] -> bool {
        auto m_intr = iter.march(sp.generate_1d());
        surface = m_intr.t >= intr.t;
        auto spectra_pdf = surface ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        path.beta *= m_intr.transmittance / flight_pdf;
        path.mis_s *= spectra_pdf / flight_pdf;
        if (surface) {
            path.mis_e *= spectra_pdf / flight_pdf;
            return false;
        }
        emit(m_intr, flight_pdf);

        auto p_a = core::guarded_div(m_intr.sigma_a[0], m_intr.sigma_maj[0]);
        auto p_s = core::guarded_div(m_intr.sigma_s[0], m_intr.sigma_maj[0]);
        auto p_n = core::guarded_div(m_intr.sigma_n[0], m_intr.sigma_maj[0]);
        auto distribution = core::Discrete_Distribution<3>{};
        distribution.update({p_a, p_s, p_n});
        auto mode = distribution.sample(sp.generate_1d());
        if (mode == 0uz) {
            path.beta = fv4{0.f};
            return true;
        } else if (mode == 1uz) return scatter(m_intr, p_s);
        else return null(m_intr, flight_pdf, p_n);
    };

    if (volumetric)
        while (!surface)
            if (march()) return;

    if (path.ctx.inside) ~intr;
    auto ldiff = path.diff ^ *lt;
    auto l_intr = intr;
    l_intr.p = core::shrink(core::expand(l_intr.p, 1.f) ^ *lt);
    l_intr.n = core::normalize(l_intr.n ^ *lt);
    auto duvdxy = grad(ldiff, l_intr);
    auto& material = *div->material.template data<Material>();
    auto mat_intr = material.sample(path.ctx, l_intr, duvdxy);

    if (!path.ctx.inside && core::max(mat_intr.emission) > core::epsilon<f32>) {
        auto p_e = div->emitter_idx != ~0u ? emitter.pdf(path.stx, div->emitter_idx + acc.primitive).pdf : 0.f;
        auto s_pdf = shape.pdf(path.stx.r ^ *lt, path.stx.n ^ *lt, acc.primitive);
        auto wl = core::normalize(fv3{core::expand(path.stx.r.d, 0.f) ^ *lt});
        path.mis_e *= p_e * s_pdf * solid_angle_jacobian(*lt, wl);
        auto mis_w = core::guarded_div(1.f, core::avg(path.mis_s + path.mis_e));
        path.emission += mis_w * path.beta * mat_intr.emission;
    }

    intr.n = core::normalize(mat_intr.normal | *lt);
    if constexpr (std::same_as<Material, Interface_Material>) {
        path.ctx.r.o = intr.p - 0.001f * intr.gn;
        return;
    }

    auto degrade = [&] {
        path.beta = {path.beta[0], 0.f, 0.f, 0.f};
        path.mis_s = {path.mis_s[0], 0.f, 0.f, 0.f};
        path.mis_e = {path.mis_e[0], 0.f, 0.f, 0.f};
    };
    if (!!(mat_intr.flags & Bsdf_Flags::degraded)) degrade();

    auto bt = core::Transform{};
    bt.transform = fm44{fq::from_rotation_between(intr.n, {0.f, 1.f, 0.f})};
    bt.inv_transform = core::transpose(bt.transform);

    auto n_e = !!(mat_intr.flags & Bsdf_Flags::transmissive) ? fv3{0.f} : intr.n;
    auto l_ctx = path.ctx;
    l_ctx.r.o = intr.p;
    l_ctx.n = n_e;
    nee(l_ctx, intr.n, intr.gn, [&](fv3 const& wi) {
        auto wo = core::normalize(core::expand(path.ctx.r.d, 0.f) | bt);
        auto wl = core::normalize(core::expand(wi, 0.f) | bt);
        auto b_intr = mat_intr.bsdf(wo, wl);
        b_intr.f *= core::abs(core::dot(wi, intr.n));
        return b_intr;
    });

    auto cu = sp.generate_1d();
    auto du = sp.generate_2d();
    auto b_ctx = path.ctx | bt;
    b_ctx.r.d = core::normalize(b_ctx.r.d);
    auto b_intr = mat_intr.bsdf.sample(b_ctx, {cu, du[0], du[1]});
    if (b_intr.pdf == 0.f) {
        path.beta = fv4{0.f};
        return;
    }

    auto crossed = b_intr.wi[1] < 0.f;
    auto trace_n = (crossed ? -1.f : 1.f) * intr.gn;
    b_intr.f *= core::abs(core::unit_to_cos_theta(b_intr.wi));
    b_intr.wi = core::normalize(core::expand(b_intr.wi, 0.f) ^ bt);
    if ((core::dot(b_intr.wi, intr.gn) < 0.f) != crossed) {
        path.beta = fv4{0.f};
        return;
    }

    auto l_wi = core::normalize(core::shrink(core::expand(b_intr.wi, 0.f) ^ *lt));
    auto specular = !!(b_intr.flags & Bsdf_Flags::specular);
    auto degraded = !!(b_intr.flags & Bsdf_Flags::degraded);
    path.diff = propagate(ldiff, l_intr, duvdxy, l_wi, b_intr.eta) | *lt;
    path.ctx.r = {intr.p + 0.001f * trace_n, b_intr.wi};
    path.ctx.n = n_e;
    path.stx = path.ctx;
    path.beta *= b_intr.f / b_intr.pdf;
    path.mis_e = specular ? fv4{0.f} : path.mis_s / b_intr.pdf;
    if (degraded) degrade();
}

template<Intersectable Shape, Participating Medium>
[[mttr::visible]] auto track(Accel_Interaction const& acc, Generator& sp, fv4 const& lambda, Shadow& sh) noexcept -> void {
    auto& r = sh.ray;
    auto n = fv3{0.f};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto intr = shape(r ^ *lt, n ^ *lt, acc.bary, acc.t, acc.primitive);
    intr.p = core::expand(intr.p, 1.f) | *lt;
    intr.n = core::normalize(intr.n | *lt);
    intr.gn = core::normalize(intr.gn | *lt);

    auto l_ctx = core::Ray_Context{r, n, lambda, !acc.front};
    auto& medium = *sh.medium.template data<Medium>();
    auto seg = core::min(intr.t, sh.t);
    auto iter = medium.begin(l_ctx ^ *sh.medium_to_render, seg);
    auto boundary = false;

    auto march = [&] -> bool {
        auto m_intr = iter.march(sp.generate_1d());
        boundary = m_intr.t >= seg;
        auto spectra_pdf = boundary ? m_intr.transmittance : m_intr.sigma_maj * m_intr.transmittance;
        auto flight_pdf = spectra_pdf[0];

        sh.gamma *= m_intr.transmittance / flight_pdf;
        sh.mis_d *= spectra_pdf / flight_pdf;
        sh.mis_l *= spectra_pdf / flight_pdf;
        if (boundary) return false;

        auto p_n = core::guarded_div(m_intr.sigma_n[0], m_intr.sigma_maj[0]);
        if (sp.generate_1d() >= p_n) {
            sh.gamma = fv4{0.f};
            return true;
        }
        sh.gamma *= m_intr.sigma_n / p_n;
        sh.mis_d *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        sh.mis_l *= core::guarded_div(m_intr.sigma_n, m_intr.sigma_maj) / p_n;
        return false;
    };

    while (!boundary)
        if (march()) return;

    if (intr.t >= sh.t - 0.001f) {
        sh.t = 0.f;
        return;
    }

    auto face_n = l_ctx.inside ? -intr.gn : intr.gn;
    r.o = intr.p - 0.001f * face_n;
    sh.t -= intr.t;
    sh.medium = l_ctx.inside ? div->ext_medium : div->int_medium;
    sh.medium_to_render = l_ctx.inside ? div->ext_to_render : div->int_to_render;
}

[[mttr::raygen]] auto sample(Monte_Carlo_Context& ctx, core::invocation ivc) noexcept -> void {
    auto px = ivc.global;
    auto size = ctx.film->image_size;
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto sp = Generator{ctx.sampler, {{}, uv2{px}, size, ctx.sample_index, ctx.film->spp, 0, ctx.seed}};
    sp.start();
    auto fixel = (*ctx.film)(ctx.filter, uzv2{px}, sp.generate_pixel_2d());
    auto s = Camera{}.sample(ctx.lens, fixel.position, fixel.dxdy, sp.generate_2d());
    s.ray_differential = s.ray_differential ^ *ctx.camera;
    auto spec = Stochastic_Spectrum{sp.generate_1d()};

    auto path = Path{};
    path.sampler = sp;
    path.ctx.r = s.ray_differential.r;
    path.ctx.lambda = spec.lambda;
    path.stx = path.ctx;
    path.diff = s.ray_differential;

    for (auto bounce = 0u; bounce < ctx.film->depth && path.beta != fv4{0.f}; bounce += path.ctx.r.o == path.stx.r.o) {
        auto q = core::max(path.beta * core::guarded_div(1.f, core::avg(path.mis_s)));
        if (q < 1.f) {
            if (path.sampler.generate_1d() > q) break;
            path.beta /= q;
        }

        auto acc = (*ctx.accel)(path.ctx.r, Accel_Flags(0), {0.f, core::high<f32>});
        auto div = acc.divider;
        auto medium = div ? (acc.front ? div->ext_medium : div->int_medium) : Medium{};
        auto cart = div ? core::cartesian{div->shape, div->material, medium} : core::cartesian{};
        core::ser::reorder(div ? u32(cart.index()) + 1u : 0u, u32(std::bit_width(cart.total)));
        if (!div) {
            miss(*ctx.emitter, path);
            break;
        }

        auto sh = Shadow{};
        auto vol = ctx.integrator.data<Radiative_Integrator>()->volumetric;
        cart([]<typename... Ts>() { return &hit<Ts...>; }, *ctx.emitter, acc, vol, path, sh);
        if (sh.gamma == fv4{0.f}) continue;

        if (auto q = core::max(sh.gamma * core::guarded_div(1.f, core::avg(sh.mis_d + sh.mis_l))); q < 0.05f) {
            if (path.sampler.generate_1d() > 0.25f) continue;
            sh.gamma /= 0.25f;
        }

        auto occlusion = Accel_Flags(Accel_Flags::hit_first | Accel_Flags::skip_interface);
        if (sh.t > 0.001f && (*ctx.accel)(sh.ray, occlusion, {0.f, sh.t - 0.001f}).divider) continue;

        auto volumetric = ctx.integrator.data<Radiative_Integrator>()->volumetric;
        while (volumetric && sh.t > 0.001f && sh.gamma != fv4{0.f}) {
            auto tacc = (*ctx.accel)(sh.ray, Accel_Flags::only_interface, {0.f, core::high<f32>});
            auto div = tacc.divider;
            if (!div) break;
            core::cartesian{div->shape, sh.medium}([]<typename... Ts>() { return &track<Ts...>; }, tacc, path.sampler, path.ctx.lambda, sh);
        }
        if (sh.gamma == fv4{0.f}) continue;

        auto mis_u = core::guarded_div(1.f, core::avg(sh.mis_d + sh.mis_l));
        path.emission += sh.gamma * mis_u;
    }

    auto Li = Stochastic_Spectrum{path.ctx.lambda, path.emission};
    Li.value /= s.pdf;
    fixel = Li;
}

auto Radiative_Integrator::trace(core::recorder& r, Monte_Carlo_Context& ctx) const noexcept -> void {
    auto* film = twinv<Film>{ctx.film}.host();
    core::pipenc{r}.dispatch<sample>(ctx, {film->image_size, 1});
}

}
