#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/render/monte-carlo/context.hpp>
#include <metatron/core/distribution/discrete.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/math/sphere.hpp>
#include <metatron/core/stl/print.hpp>
#include <metatron/core/stl/thread.hpp>
#include <metatron/core/stl/variant.hpp>
#include <array>
#include <bit>
#include <type_traits>
#include <utility>
#include <variant>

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

struct Light_Payload final {
    union {
        struct {
            Light light;
            core::Transform const* local_to_render;
            core::Ray_Context ctx;
            fv3 u;
        } in;
        Light_Interaction out{};
    };
};

struct Shadow final {
    core::Ray r{};
    f32 t{0.f};
    fv4 contrib{0.f};
};

struct Bounce final {
    core::variant<Surface, Scatter> scatter{};
    fv4 beta{0.f};
    fv3 p{};
    fv3 sn{};
    fv3 gn{};
    bool degraded{false};
};

template<Sampling S, bool volumetric, bool differential, bool emissive>
struct Hit_Payload final {
    Generator<S> sampler;
    core::Ray r;
    fv3 n;
    fv3 p_s;
    [[no_unique_address]] std::conditional_t<differential, core::Ray_Differential, std::monostate> diff{};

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
        std::conditional_t<!volumetric && !emissive, Shadow, Bounce> out{};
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

struct Vertex final {
    fv4 beta;
    fv4 mis_s;
    fv3 p;
    fv3 sn;
    fv3 gn;
};

struct Connection final {
    core::Ray r{};
    f32 t{0.f};
    fv4 gamma{0.f};
    fv4 mis_d{0.f};
    fv4 mis_l{0.f};
};

template<bool volume = false>
auto transform(Light_Interaction& intr, core::Transform const& et) noexcept -> void {
    if (intr.pdf == 0.f || intr.L == fv4{0.f}) return;
    if constexpr (volume) intr.pdf *= flight_jacobian(et, intr.wi);
    else intr.pdf *= solid_angle_jacobian(et, intr.wi);
    intr.p = core::expand(intr.p, 1.f) | et;
    intr.wi = core::normalize(core::expand(intr.wi, 0.f) | et);
}

auto connect(auto& sampler, Vertex const& v, Light_Interaction const& l_intr, auto&& eval) noexcept -> Connection {
    if (core::abs(l_intr.pdf) < core::epsilon<f32> || l_intr.L == fv4{0.f}) return {};
    if (v.gn != fv3{0.f} && (core::dot(l_intr.wi, v.gn) > 0.f) != (core::dot(l_intr.wi, v.sn) > 0.f)) return {};

    auto [f, pdf] = eval(l_intr.wi);
    if (pdf == 0.f) return {};

    auto side = core::dot(l_intr.wi, v.gn) < 0.f ? -1.f : 1.f;
    auto r = core::Ray{v.p + 0.001f * side * v.gn, l_intr.wi};
    auto t = core::length(l_intr.p - r.o);
    auto gamma = v.beta * f * l_intr.L / l_intr.pdf;
    auto mis_d = v.mis_s * pdf * l_intr.sigma_maj / l_intr.pdf;
    auto mis_l = v.mis_s;
    if (gamma == fv4{0.f}) return {};

    if (auto q = core::max(gamma * core::guarded_div(1.f, core::avg(mis_d + mis_l))); q < 0.05f) {
        if (sampler.generate_1d() > 0.25f) return {};
        gamma /= 0.25f;
    }
    return {r, t, gamma, mis_d, mis_l};
}

auto direct(auto& p, Shape_Interaction const& intr, fq const& bq, fv3 const& wo, auto const& bsdf) noexcept -> Shadow {
    if (p.beta == fv4{0.f}) return {};
    auto* emitter = p.in.emitter;
    auto num_inf = emitter->lights.size - emitter->areas.size - emitter->volumes.size;
    if (num_inf == 0uz) return {};

    auto l_ctx = core::Ray_Context{p.in.lambda, {intr.p, p.r.d}, p.n, !p.in.acc.front};
    auto eu = num_inf > 1uz ? p.sampler.generate_1d() : 0.f;
    auto e_intr = emitter->sample_infinite(l_ctx, eu);
    if (e_intr.pdf == 0.f) return {};

    auto lu = p.sampler.generate_2d();
    auto et = e_intr.local_to_render;
    auto rctx = l_ctx ^ *et;
    auto u = fv3{lu[0], lu[1], 0.f};
    auto l_intr = e_intr.light.visit([&]<typename T>(T const* l) noexcept -> Light_Interaction {
        if constexpr (std::same_as<T, Area_Light> || std::same_as<T, Volume_Light>) return {};
        else return l->sample(rctx, u);
    });
    transform(l_intr, *et);
    l_intr.pdf *= e_intr.pdf;

    auto c = connect(p.sampler, {p.beta, p.mis_s, intr.p, intr.n, intr.gn}, l_intr, [&](fv3 const& wi) noexcept {
        auto s_intr = bsdf(wo, core::normalize(core::rotate(wi, bq)));
        return std::pair{s_intr.f * core::abs(core::dot(wi, intr.n)), s_intr.pdf};
    });
    if (c.gamma == fv4{0.f}) return {};
    return {c.r, c.t, c.gamma * core::guarded_div(1.f, core::avg(c.mis_d + c.mis_l))};
}

template<Luminous L>
[[mttr::visible]] auto light(Light_Payload& p) noexcept -> void {
    auto [l, et, ctx, u] = p.in;
    auto intr = l.template data<L>()->sample(ctx ^ *et, u);
    transform<std::same_as<L, Volume_Light>>(intr, *et);
    p.out = intr;
}

[[mttr::visible]] auto miss(Miss_Payload& p) noexcept -> void {
    auto [lambda, d, u, emitter] = p.in;
    auto ctx = core::Ray_Context{lambda, {{}, d}, {}, false};
    auto e_intr = emitter->sample_infinite(ctx, u);
    if (e_intr.pdf > 0.f) {
        auto l_ctx = ctx ^ *e_intr.local_to_render;
        auto l_intr = e_intr.light.visit([&]<typename T>(T const* l) noexcept -> Light_Interaction {
            if constexpr (std::same_as<T, Area_Light> || std::same_as<T, Volume_Light>) return {};
            else return (*l)(l_ctx.r, l_ctx.lambda);
        });
        auto p_e = emitter->pdf(ctx, e_intr.idx).pdf;
        p.out = {l_intr.L / e_intr.pdf, p_e * l_intr.pdf};
    } else p.out = {};
}

template<Sampling S, Participating Medium, bool differential, bool emissive>
[[mttr::visible]] auto march(Hit_Payload<S, true, differential, emissive>& p) noexcept -> void requires(!std::same_as<Medium, Vaccum_Medium>) {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};
    auto div = acc.divider;
    auto& medium = *(ctx.inside ? div->int_medium : div->ext_medium).template data<Medium>();
    auto medium_to_render = ctx.inside ? div->int_to_render : div->ext_to_render;
    auto det = 0.f;
    if constexpr (std::same_as<Medium, Blackbody_Medium>)
        det = core::abs(core::determinant(*medium_to_render));
    auto iter = medium.begin(ctx ^ *medium_to_render, acc.t);
    auto surface = false;
    auto scattered = false;
    auto m_intr = decltype(iter.march(0.f)){};
    auto prim = ~0u;
    auto p_e = 0.f;

    auto vpdf = [&](auto const& med, fv3 const& pos) noexcept -> f32 {
        auto dims = med.power.dimensions();
        if (p.mis_e == fv4{0.f} || !ctx.inside || div->emitter_idx == ~0u || core::prod(dims) == 0u)
            return 0.f;
        auto ijk = med.power.to_index(pos);
        if (!med.power.inside(ijk)) return 0.f;
        if (auto idx = u32(med.power.to_linear(ijk)); idx != prim) {
            auto stx = core::Ray_Context{ctx.lambda, {p.p_s, ctx.r.d}, ctx.n, false};
            p_e = emitter->pdf(stx, div->emitter_idx + idx).pdf;
            prim = idx;
        }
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
        p.n = {};
        p.out = {
            .scatter = Scatter{m_intr.phase},
            .beta = p.beta,
            .p = point,
        };

        auto pq = fq::from_rotation_between(-ctx.r.d, {0.f, 1.f, 0.f});
        auto p_intr = m_intr.phase.sample(core::rotate(ctx, pq), p.sampler.generate_2d());
        p_intr.wi = core::normalize(core::rotate(p_intr.wi, core::conj(pq)));
        if (p_intr.pdf == 0.f) {
            p.beta = fv4{0.f};
            return;
        }
        p.beta *= p_intr.f / p_intr.pdf;
        p.mis_e = p.mis_s / p_intr.pdf;

        if constexpr (differential) {
            auto q = fq::from_rotation_between(core::normalize(ctx.r.d), p_intr.wi);
            auto move = [&](core::Ray const& r) -> core::Ray { return {core::rotate(r.o - ctx.r.o, q) + point, core::rotate(r.d, q)}; };
            p.diff = {move(p.diff.rx), move(p.diff.ry)};
        }
        p.r = {point, p_intr.wi};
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
}

template<Sampling S, Intersectable Shape, std::same_as<Interface_Material> Material, bool volumetric, bool differential, bool emissive>
[[mttr::visible]] auto hit(Hit_Payload<S, volumetric, differential, emissive>& p) noexcept -> void {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto [pos, gn] = shape(ctx.r ^ *lt, acc.t, acc.primitive);
    pos = fv3{core::expand(pos, 1.f) | *lt};
    gn = core::normalize(gn | *lt);
    if (ctx.inside) gn = -gn;
    p.r.o = pos - 0.001f * gn;
    p.out = {};
}

template<Sampling S, Intersectable Shape, Surfaced Material, bool volumetric, bool differential, bool emissive>
[[mttr::visible]] auto hit(Hit_Payload<S, volumetric, differential, emissive>& p) noexcept -> void requires(!std::same_as<Material, Interface_Material>) {
    auto [lambda, emitter, acc] = p.in;
    auto ctx = core::Ray_Context{lambda, p.r, p.n, !acc.front};

    auto div = acc.divider;
    auto lt = div->local_to_render;
    auto& shape = *div->shape.template data<Shape>();
    auto l_intr = shape(ctx.r ^ *lt, acc.bary, acc.t, acc.primitive);
    if (ctx.inside) ~l_intr;
    auto intr = l_intr;
    intr.p = core::expand(l_intr.p, 1.f) | *lt;
    intr.gn = core::normalize(l_intr.gn | *lt);

    auto ldiff = core::Ray_Differential{};
    auto duvdxy = fv4{0.f};
    if constexpr (differential) {
        ldiff = p.diff ^ *lt;
        duvdxy = grad(ldiff, l_intr);
    }
    auto& material = *div->material.template data<Material>();
    auto mat_intr = material.sample(ctx, l_intr, duvdxy);

    auto pdf = [&]() noexcept -> f32 {
        if (p.mis_e == fv4{0.f} || div->emitter_idx == ~0u) return 0.f;
        auto stx = core::Ray_Context{ctx.lambda, {p.p_s, ctx.r.d}, ctx.n, false};
        auto p_e = emitter->pdf(stx, div->emitter_idx + acc.primitive).pdf;
        auto s_pdf = shape.pdf(stx.r ^ *lt, stx.n ^ *lt, acc.primitive);
        auto wl = core::normalize(fv3{core::expand(stx.r.d, 0.f) ^ *lt});
        return p_e * s_pdf * solid_angle_jacobian(*lt, wl);
    };

    if constexpr (emissive) {
        auto emission = emit(material.emission, ctx, l_intr.uv);
        if (!ctx.inside && core::max(emission) > core::epsilon<f32>) {
            p.mis_e *= pdf();
            auto mis_w = core::guarded_div(1.f, core::avg(p.mis_s + p.mis_e));
            p.emission += mis_w * p.beta * emission;
        }
    }

    auto degrade = [&] {
        p.beta = {p.beta[0], 0.f, 0.f, 0.f};
        p.mis_s = {p.mis_s[0], 0.f, 0.f, 0.f};
        p.mis_e = {p.mis_e[0], 0.f, 0.f, 0.f};
    };
    if (!!(mat_intr.flags & Bsdf_Flags::degraded)) degrade();

    auto normal = perturb(material.bump, material.normal, ctx, l_intr, duvdxy);
    intr.n = core::normalize(normal | *lt);
    auto bq = fq::from_rotation_between(intr.n, {0.f, 1.f, 0.f});
    p.n = !!(mat_intr.flags & Bsdf_Flags::transmissive) ? fv3{0.f} : intr.n;

    auto b_ctx = core::rotate(ctx, bq);
    b_ctx.r.d = core::normalize(b_ctx.r.d);
    if constexpr (Dirac_Delta<Material>) {
        p.out = {};
    } else if constexpr (!volumetric && !emissive) {
        p.out = direct(p, intr, bq, b_ctx.r.d, mat_intr.bsdf);
    } else {
        p.out = {
            .scatter = Surface{mat_intr.bsdf},
            .beta = p.beta,
            .p = intr.p,
            .sn = intr.n,
            .gn = intr.gn,
        };
    }

    auto cu = p.sampler.generate_1d();
    auto du = p.sampler.generate_2d();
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

    if constexpr (differential) {
        auto l_wo = -core::normalize(core::shrink(core::expand(ctx.r.d, 0.f) ^ *lt));
        auto l_wi = core::normalize(core::shrink(core::expand(b_intr.wi, 0.f) ^ *lt));
        p.diff = propagate(ldiff, l_intr, duvdxy, l_wo, l_wi, b_intr.eta) | *lt;
    }
    auto specular = !!(b_intr.flags & Bsdf_Flags::specular);
    p.r = {intr.p + 0.001f * trace_n, b_intr.wi};
    p.p_s = p.r.o;
    p.beta *= b_intr.f / b_intr.pdf;
    p.mis_e = specular ? fv4{0.f} : p.mis_s / b_intr.pdf;
    if constexpr (!volumetric && !emissive) {
        if (!!(b_intr.flags & Bsdf_Flags::degraded)) degrade();
    } else {
        p.out.degraded = !!(b_intr.flags & Bsdf_Flags::degraded);
    }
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
    auto [pos, gn] = shape(p.ray ^ *lt, p.acc.t, p.acc.primitive);
    pos = fv3{core::expand(pos, 1.f) | *lt};
    gn = core::normalize(gn | *lt);

    auto face_n = inside ? -gn : gn;
    p.ray.o = pos - 0.001f * face_n;
    p.t -= p.acc.t;
    p.medium = inside ? div->ext_medium : div->int_medium;
    p.medium_to_render = inside ? div->ext_to_render : div->int_to_render;
}

template<Sampling S, typename Volumetric, typename Relighting, typename Differential, typename Emissive>
auto sample(Monte_Carlo_Context& ctx, Hit_Payload<S, false, Differential::value, false>& hp, fv4 const& lambda) noexcept -> bool {
    auto q = core::max(hp.beta * core::guarded_div(1.f, core::avg(hp.mis_s)));
    if (q < 1.f) {
        if (hp.sampler.generate_1d() > q) return false;
        hp.beta /= q;
    }

    auto acc = (*ctx.accel)(hp.r, Accel_Flags(0), {0.f, core::high<f32>});
    auto div = acc.divider;
    auto hcart = div ? core::cartesian{div->shape, div->material} : core::cartesian{};
    core::ser::reorder(div ? u32(hcart.index()) + 1u : 0u, u32(std::bit_width(hcart.total)));
    if (!div) {
        auto mp = Miss_Payload{.in = {lambda, hp.r.d, hp.sampler.generate_1d(), ctx.emitter}};
        miss(mp);
        auto mis_w = core::guarded_div(1.f, core::avg(hp.mis_s + hp.mis_e * mp.out.pdf));
        hp.emission += hp.beta * mis_w * mp.out.L;
        return false;
    }

    hp.in = {lambda, ctx.emitter, acc};
    hcart([]<typename... Ts>() { return &hit<S, Ts..., false, Differential::value, false>; }, hp);
    if (hp.out.contrib != fv4{0.f}) {
        auto occlusion = Accel_Flags(Accel_Flags::hit_first | Accel_Flags::skip_interface);
        if (hp.out.t <= 0.001f || !(*ctx.accel)(hp.out.r, occlusion, {0.f, hp.out.t - 0.001f}).divider)
            hp.emission += hp.out.contrib;
    }
    return true;
}

template<Sampling S, typename Volumetric, typename Relighting, typename Differential, typename Emissive>
auto sample(Monte_Carlo_Context& ctx, Hit_Payload<S, Volumetric::value, Differential::value, Emissive::value>& hp, fv4 const& lambda) noexcept -> bool requires(Volumetric::value || Emissive::value) {
    auto q = core::max(hp.beta * core::guarded_div(1.f, core::avg(hp.mis_s)));
    if (q < 1.f) {
        if (hp.sampler.generate_1d() > q) return false;
        hp.beta /= q;
    }

    auto acc = (*ctx.accel)(hp.r, Accel_Flags(0), {0.f, core::high<f32>});
    auto div = acc.divider;
    auto wo = hp.r.d;
    auto medium = Medium{};
    auto surface = true;
    if constexpr (Volumetric::value) {
        medium = div ? (acc.front ? div->ext_medium : div->int_medium) : Medium{};
        auto marching = div && !medium.template is<Vaccum_Medium>();
        auto mcart = marching ? core::cartesian{medium} : core::cartesian{};
        core::ser::reorder(marching ? u32(mcart.index()) + 1u : 0u, u32(std::bit_width(mcart.total)));
        if (marching) {
            using Fn = auto (*)(Hit_Payload<S, true, Differential::value, Emissive::value>&) noexcept -> void;
            hp.in = {lambda, ctx.emitter, acc};
            auto fn = []<typename M>() -> Fn {
                if constexpr (std::same_as<M, Vaccum_Medium>) return nullptr;
                else return &march<S, M, Differential::value, Emissive::value>;
            };
            mcart(fn, hp);
            surface = hp.beta != fv4{0.f} && hp.out.beta == fv4{0.f};
        }
    }

    auto hcart = div && surface ? core::cartesian{div->shape, div->material} : core::cartesian{};
    core::ser::reorder(div && surface ? u32(hcart.index()) + 1u : 0u, u32(std::bit_width(hcart.total)));
    if (!div) {
        auto mp = Miss_Payload{.in = {lambda, hp.r.d, hp.sampler.generate_1d(), ctx.emitter}};
        miss(mp);
        auto mis_w = core::guarded_div(1.f, core::avg(hp.mis_s + hp.mis_e * mp.out.pdf));
        hp.emission += hp.beta * mis_w * mp.out.L;
        return false;
    }

    if (surface) {
        hp.in = {lambda, ctx.emitter, acc};
        hcart([]<typename... Ts>() { return &hit<S, Ts..., Volumetric::value, Differential::value, Emissive::value>; }, hp);
    }
    auto mis_s = hp.mis_s;
    if (hp.out.degraded) {
        hp.beta = {hp.beta[0], 0.f, 0.f, 0.f};
        hp.mis_s = {hp.mis_s[0], 0.f, 0.f, 0.f};
        hp.mis_e = {hp.mis_e[0], 0.f, 0.f, 0.f};
    }

    auto inside = !acc.front;
    auto l_ctx = core::Ray_Context{lambda, {hp.out.p, wo}, hp.n, inside};
    auto e_intr = Emitter_Interaction{};
    if constexpr (Relighting::value) {
        if (hp.out.beta != fv4{0.f}) e_intr = ctx.emitter->sample(l_ctx, hp.sampler.generate_1d());
        auto active = e_intr.pdf != 0.f;
        auto lcart = active ? core::cartesian{e_intr.light} : core::cartesian{};
        core::ser::reorder(active ? u32(lcart.index()) + 1u : 0u, u32(std::bit_width(lcart.total)));
        if (!active) return true;
    } else {
        if (hp.out.beta == fv4{0.f}) return true;
        e_intr = ctx.emitter->sample(l_ctx, hp.sampler.generate_1d());
        if (e_intr.pdf == 0.f) return true;
    }

    using Fn = auto (*)(Light_Payload&) noexcept -> void;
    auto lu = hp.sampler.generate_2d();
    auto mu = [&] {
        if constexpr (Volumetric::value) return hp.sampler.generate_1d();
        else return 0.f;
    }();
    auto lp = Light_Payload{.in = {e_intr.light, e_intr.local_to_render, l_ctx, {lu[0], lu[1], mu}}};
    auto fn = []<typename L>() -> Fn {
        if constexpr ((!Emissive::value && std::same_as<L, Area_Light>) || (!Volumetric::value && std::same_as<L, Volume_Light>))
            return nullptr;
        else
            return &light<L>;
    };
    core::cartesian{e_intr.light}(fn, lp);

    auto l_intr = lp.out;
    l_intr.pdf *= e_intr.pdf;
    auto sn = hp.out.sn;
    auto gn = hp.out.gn;
    auto c = connect(hp.sampler, {hp.out.beta, mis_s, hp.out.p, sn, gn}, l_intr, [&](fv3 const& wi) noexcept -> std::pair<fv4, f32> {
        if (Volumetric::value && !surface) {
            return medium.visit([&]<typename T>(T const*) noexcept -> std::pair<fv4, f32> {
                if constexpr (!std::same_as<T, Vaccum_Medium>) {
                    using P = decltype(std::declval<T const&>().begin({}, 0.f).march(0.f).phase);
                    auto p_intr = hp.out.scatter.template get<Scatter>().template get<P>()(wo, wi);
                    return {p_intr.f, p_intr.pdf};
                } else return {{0.f}, 0.f};
            });
        }
        auto bq = fq::from_rotation_between(sn, {0.f, 1.f, 0.f});
        auto w_o = core::normalize(core::rotate(wo, bq));
        auto w_l = core::normalize(core::rotate(wi, bq));
        auto s_intr = div->material.visit([&]<typename T>(T const*) noexcept -> Bsdf_Interaction {
            if constexpr (!Dirac_Delta<T> && !std::same_as<T, Interface_Material>) {
                using B = decltype(std::declval<T const&>().sample({}, {}, {}).bsdf);
                return hp.out.scatter.template get<Surface>().template get<B>()(w_o, w_l);
            } else return {};
        });
        return {s_intr.f * core::abs(core::dot(wi, sn)), s_intr.pdf};
    });
    if (c.gamma == fv4{0.f}) return true;

    auto occlusion = Accel_Flags(Accel_Flags::hit_first | Accel_Flags::skip_interface);
    if (c.t > 0.001f && (*ctx.accel)(c.r, occlusion, {0.f, c.t - 0.001f}).divider) return true;

    if constexpr (Volumetric::value) {
        auto in = (core::dot(c.r.d, gn) >= 0.f) == inside;
        auto tp = Track_Payload<S>{
            .sampler = hp.sampler,
            .medium = in ? div->int_medium : div->ext_medium,
            .medium_to_render = in ? div->int_to_render : div->ext_to_render,
            .ray = c.r,
            .t = c.t,
            .lambda = lambda,
            .gamma = c.gamma,
            .mis_d = c.mis_d,
            .mis_l = c.mis_l,
        };
        while (tp.t > 0.001f && tp.gamma != fv4{0.f}) {
            auto tacc = (*ctx.accel)(tp.ray, Accel_Flags::only_interface, {0.f, core::high<f32>});
            auto div = tacc.divider;
            if (!div) break;
            tp.acc = tacc;
            core::cartesian{div->shape, tp.medium}([]<typename... Ts>() { return &track<S, Ts...>; }, tp);
        }
        hp.sampler = tp.sampler;
        c.gamma = tp.gamma;
        c.mis_d = tp.mis_d;
        c.mis_l = tp.mis_l;
    }
    if (c.gamma == fv4{0.f}) return true;

    auto mis_u = core::guarded_div(1.f, core::avg(c.mis_d + c.mis_l));
    hp.emission += c.gamma * mis_u;
    return true;
}

template<Sampling S, typename Volumetric, typename Relighting, typename Differential, typename Emissive>
[[mttr::raygen]] auto trace(Monte_Carlo_Context& ctx, uv2 px) noexcept -> void {
    auto size = ctx.film->image_size;
    if (px[0] >= size[0] || px[1] >= size[1]) return;

    auto sp = Generator<S>{ctx.sampler.data<S>(), {{}, 0, ctx.seed}};
    sp.start(px, size, ctx.sample_index, ctx.film->spp);
    auto fixel = (*ctx.film)(ctx.filter, px, sp.generate_pixel_2d());
    auto s = Camera{}.sample(ctx.lens, fixel.position, fixel.dxdy, sp.generate_2d());
    auto spec = Stochastic_Spectrum{sp.generate_1d()};

    auto hp = Hit_Payload<S, Volumetric::value, Differential::value, Emissive::value>{};
    hp.sampler = sp;
    hp.r = s.r ^ *ctx.camera;
    hp.p_s = hp.r.o;
    if constexpr (Differential::value) hp.diff = s.diff ^ *ctx.camera;

    for (auto bounce = 0u; bounce < ctx.film->depth && hp.beta != fv4{0.f}; bounce += hp.r.o == hp.p_s)
        if (!sample<S, Volumetric, Relighting, Differential, Emissive>(ctx, hp, spec.lambda)) break;
    auto Li = Stochastic_Spectrum{spec.lambda, hp.emission};
    Li.value /= s.pdf;
    fixel = Li;
}

struct Normalize_Context final {
    twinv<f32> image;
    uv2 size;
};

[[mttr::kernel]] auto normalize(Normalize_Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= ctx.size[0] || px[1] >= ctx.size[1]) return;
    auto idx = (usize(px[1]) * usize(ctx.size[0]) + usize(px[0])) * 4uz;
    auto w = ctx.image[idx + 3];
    for (auto i = 0uz; i < 4uz; ++i)
        ctx.image[idx + i] = core::guarded_div(ctx.image[idx + i], w);
}

}

auto Radiative_Integrator::render(Monte_Carlo_Context& ctx, core::queue& queue) const noexcept -> void {
    auto* film = twinv<Film>{ctx.film}.host();
    auto spp = film->spp;
    auto size = film->image_size;
    auto img = Normalize_Context{film->image, size};
    ctx.seed = film->seed;

    auto mask = (usize(volumetric) << 3) | (usize(relighting) << 2) | (usize(differential) << 1) | usize(emissive);
    auto dispatch = [&](core::recorder& r) noexcept {
        ctx.sampler.visit([&]<Sampling S>(S*) noexcept {
            [&]<usize... Is>(std::index_sequence<Is...>) noexcept {
                auto step = [&]<usize I>() noexcept {
                    using V = std::integral_constant<bool, bool(I & 8)>;
                    using R = std::integral_constant<bool, bool(I & 4)>;
                    using D = std::integral_constant<bool, bool(I & 2)>;
                    using E = std::integral_constant<bool, bool(I & 1)>;
                    if (mask == I) core::pipenc{r}.dispatch<render::trace<S, V, R, D, E>, S, V, R, D, E>(ctx, size);
                };
                (step.template operator()<Is>(), ...);
            }(std::make_index_sequence<16>{});
        });
    };

    auto timeline = core::timeline{};
    auto signal = 0ull;
    auto constexpr batch = 32u;
    auto progress = core::progress{spp};
    auto monitor = core::scheduler::async_spawn([&] {
        for (auto i = 0u; i < spp; ++i) {
            timeline.wait(i + 1u);
            ++progress;
        }
        timeline.wait(spp + 1u);
    });

    auto slots = std::array{core::recorder{&queue}, core::recorder{&queue}};
    for (auto i = 0u; i < spp; i += batch) {
        auto slot = (i / batch) & 1u;
        if (i >= 2u * batch) {
            timeline.wait(i - batch);
            slots[slot].reset();
        }
        auto end = core::min(i + batch, spp);
        for (auto j = i; j < end; ++j) {
            slots[slot].begin(signal > 0 ? core::timelines{{&timeline, signal}} : core::timelines{});
            ctx.sample_index = j;
            dispatch(slots[slot]);
            slots[slot].submit({{&timeline, ++signal}});
        }
    }

    auto count = usize(size[0]) * usize(size[1]) * 4uz;
    auto sync = core::recorder{&queue};
    sync.begin(signal > 0 ? core::timelines{{&timeline, signal}} : core::timelines{});
    core::pipenc{sync}.dispatch<normalize>(img, size);
    core::memonc{sync}.synchronize<core::heap::host>(core::span{film->image, count});
    sync.submit({{&timeline, ++signal}});

    monitor.wait();
    for (auto& s : slots) s.reset();
    sync.reset();
    ~progress;
}

}
