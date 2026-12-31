#include <metatron/render/media/heterogeneous.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/subgroup.hpp>

namespace mttr::render {

namespace {

struct Context final {
    Volume density;
    Volume temperature;
    Spectrum sigma_a;
    core::Bounding_Box bbox;
    frw3v storage;
};

[[mttr::kernel]] auto major(Context& ctx, u32 id, u32 size) noexcept -> void {
    auto dims = ctx.storage.size();
    auto g = id / size;
    auto group = uv3{g % dims[0], (g / dims[0]) % dims[1], g / (dims[0] * dims[1])};
    auto voxel_size = (ctx.bbox.p_max - ctx.bbox.p_min) / fv3{dims};

    auto p0 = ctx.bbox.p_min + fv3{group} * voxel_size;
    auto p1 = ctx.bbox.p_min + (fv3{group} + 1.f) * voxel_size;
    auto b_min = ctx.density.to_index(p0);
    auto b_max = ctx.density.to_index(p1);
    auto p_min = core::min(b_min, b_max) - 1;
    auto p_max = core::max(b_min, b_max) + 1;

    auto maj = 0.f;
    auto extent = uv3{p_max - p_min + 1};
    auto count = core::prod(extent);
    auto lane = id % size;

    for (auto i = lane; i < count; i += size) {
        auto idx = iv3{i / (extent[1] * extent[2]), (i / extent[2]) % extent[1], i % extent[2]};
        auto ijk = p_min + idx;
        if (ctx.density.inside(ijk)) maj = core::max(maj, ctx.density[ijk]);
    }
    maj = core::subgroup::max(maj);
    if (core::subgroup::elect()) ctx.storage[group] = fv4{maj, 0.f, 0.f, 0.f};
}

[[mttr::kernel]] auto radiant(Context& ctx, u32 id, u32 size) noexcept -> void {
    auto dims = ctx.storage.size();
    auto g = id / size;
    auto group = uv3{g % dims[0], (g / dims[0]) % dims[1], g / (dims[0] * dims[1])};
    auto voxel_size = (ctx.bbox.p_max - ctx.bbox.p_min) / fv3{dims};

    auto p0 = ctx.bbox.p_min + fv3{group} * voxel_size;
    auto p1 = ctx.bbox.p_min + (fv3{group} + 1.f) * voxel_size;
    auto b_min = ctx.density.to_index(p0);
    auto b_max = ctx.density.to_index(p1);
    auto p_min = core::min(b_min, b_max);
    auto p_max = core::max(b_min, b_max);

    auto constexpr lambda = fv4{440.f, 520.f, 600.f, 680.f};
    auto sigma_a = lambda & ctx.sigma_a;
    auto sum = 0.f;
    auto extent = uv3{p_max - p_min + 1};
    auto count = core::prod(extent);
    auto lane = id % size;

    for (auto i = lane; i < count; i += size) {
        auto idx = iv3{i / (extent[1] * extent[2]), (i / extent[2]) % extent[1], i % extent[2]};
        auto ijk = p_min + idx;
        if (!ctx.density.inside(ijk)) continue;
        auto d = ctx.density[ijk];
        if (d <= 0.f) continue;
        auto pos = ctx.density.to_local(ijk);
        auto temp = ctx.temperature(pos);
        auto L = d * sigma_a * (lambda & Blackbody_Spectrum{temp});
        sum += core::max(0.f, core::avg(L));
    }
    sum = core::subgroup::sum(sum);
    if (core::subgroup::elect()) {
        auto avg_L = count > 0u ? sum / f32(count) : 0.f;
        auto phi = 4.f * core::pi * core::prod(voxel_size) * avg_L;
        ctx.storage[group] = fv4{phi, 0.f, 0.f, 0.f};
    }
}

}

Heterogeneous_Medium::Iterator::Iterator(Heterogeneous_Medium const& m, core::Ray_Context const& ctx, f32 t) noexcept {
    medium = &m;
    lambda = ctx.lambda;
    sigma_a = (ctx.lambda & medium->sigma_a);
    sigma_s = (ctx.lambda & medium->sigma_s);

    r = ctx.r;
    cell = medium->majorant.to_index(r.o);
    offset = iv3{0};

    majorant = 0.f;
    t_max = t;
    t_cell = t_max;
    t_boundary = t_max;

    if (!medium->majorant.inside(cell)) {
        auto [t_enter, t_exit] = core::hit(r, medium->majorant.bounding_box());
        if (t_exit < -core::epsilon<f32> || t_enter > t_exit + core::epsilon<f32> || t_enter >= t_max) return;
        t_enter = core::max(0.f, t_enter);
        r.o = r.o + t_enter * r.d;
        t_boundary -= t_enter;
        t_cell = t_boundary;
        cell = core::clamp<i32, 3>(medium->majorant.to_index(r.o), iv3{0}, medium->majorant.dimensions() - 1);
    }
    update_majorant();
}

auto Heterogeneous_Medium::Iterator::march(f32 u) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function> {
    auto transmittance = fv4{1.f};
    auto t_transmitted = 0.f;
    auto sigma_t = sigma_a + sigma_s;

    auto advance = [&](f32 t, fv4 const& sigma_maj) {
        t_transmitted += t;
        t_boundary -= t;
        t_cell -= t;
        r.o += t * r.d;
        auto exp = core::exp(-sigma_maj * t);
        u = core::saturate<true>(1.f - (1.f - u) / exp[0]);
        transmittance *= exp;
    };

    while (true) {
        auto sigma_maj = majorant * sigma_t;
        auto t_u = core::Exponential_Distribution{sigma_maj[0]}.sample(u);
        if (t_boundary <= t_cell && t_u >= t_boundary) {
            advance(t_boundary, sigma_maj);
            return {medium->phase, r.o, t_max, transmittance};
        } else if (t_boundary > t_cell && t_u >= t_cell) {
            advance(t_cell, sigma_maj);
            update_majorant();
        } else {
            advance(t_u, sigma_maj);
            auto density = std::as_const(medium->density)(r.o);
            return {
                medium->phase,
                r.o,
                t_transmitted,
                transmittance,
                density * sigma_a,
                density * sigma_s,
                core::max(sigma_maj - density * sigma_t, fv4{0.f}),
                sigma_maj,
                fv4{0.f},
            };
        }
    }
}

auto Heterogeneous_Medium::Iterator::update_majorant() noexcept -> void {
    auto inside = medium->majorant.inside(cell);
    auto sign = core::sign(r.d);
    auto next_inside = medium->majorant.inside(cell + offset);
    if (inside && !next_inside) {
        t_cell = t_boundary;
        majorant = 0.f;
        return;
    }

    auto bbox = medium->majorant.bounding_box(cell + offset);
    auto [t_enter, t_next, i_enter, i_next] = core::hitvi(r, bbox);
    if (t_next < -core::epsilon<f32> || t_enter > t_next + core::epsilon<f32>) {
        t_next = t_boundary;
        i_next = 0uz;
    }

    t_cell = core::max(0.f, t_next);
    cell += offset;
    offset = sign * iv3{i_next == 0, i_next == 1, i_next == 2};
    majorant = medium->majorant[cell];
}

Heterogeneous_Medium::Heterogeneous_Medium(Descriptor const& d, core::recorder& recorder) noexcept
: phase(d.phase),
  sigma_a(d.sigma_a),
  sigma_s(d.sigma_s),
  density(d.density),
  majorant({
               d.density.visit([](auto* ptr) noexcept {
                   using V = std::remove_pointer_t<decltype(ptr)>;
                   return twinv<V>{ptr}.host()->bounding_box();
               }),
               d.dimensions,
           },
           recorder) {
    auto maj = frw3{};
    maj.update(VK_FORMAT_R32_SFLOAT, d.dimensions, recorder);
    auto ctx = Context{density, {}, sigma_a, majorant.bbox, maj};
    core::pipenc{recorder}.dispatch<major>(ctx, core::prod(d.dimensions) * core::subgroup::size());
    core::memonc{recorder}.copy(maj, majorant.storage);
    recorder.retain(std::move(maj));
}

auto Heterogeneous_Medium::begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator {
    return {*this, ctx, t_max};
}

Blackbody_Medium::Blackbody_Medium(Descriptor const& d, core::recorder& recorder) noexcept
: base({d.phase, d.sigma_a, d.sigma_s, d.density, d.dimensions}, recorder),
  temperature(d.temperature),
  power({base.majorant.bbox, d.size == uv3{0} ? d.dimensions : d.size}, recorder) {
    auto size = power.dimensions();
    if (core::prod(size) == 0u) return;
    auto pw = frw3{};
    pw.update(VK_FORMAT_R32_SFLOAT, size, recorder);
    auto ctx = Context{base.density, temperature, base.sigma_a, base.majorant.bbox, pw};
    core::pipenc{recorder}.dispatch<radiant>(ctx, core::prod(size) * core::subgroup::size());
    core::memonc{recorder}.copy(pw, power.storage);
    recorder.retain(std::move(pw));
}

auto Blackbody_Medium::Iterator::march(f32 u) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function> {
    auto intr = base.march(u);
    if (intr.t < base.t_max)
        intr.sigma_e = base.lambda & Blackbody_Spectrum{(*temperature)(intr.p)};
    return intr;
}

auto Blackbody_Medium::begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator {
    return {base.begin(ctx, t_max), &temperature};
}

auto Blackbody_Medium::sample(core::Ray_Context const& ctx, fv3 const& u, usize idx) const noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function> {
    auto bbox = power.bounding_box(power.to_coord(idx));
    auto p = core::lerp(bbox.p_min, bbox.p_max, u);
    auto t = core::length(p - ctx.r.o);
    auto d = std::as_const(base.density)(p);
    auto temp = std::as_const(temperature)(p);
    auto sigma_a = ctx.lambda & base.sigma_a;
    auto sigma_s = ctx.lambda & base.sigma_s;
    auto sigma_e = ctx.lambda & Blackbody_Spectrum{temp};
    auto cell = core::clamp<i32, 3>(base.majorant.to_index(p), iv3{0}, base.majorant.dimensions() - 1);
    auto sigma_maj = base.majorant[cell] * (sigma_a + sigma_s);
    return {base.phase, p, t, fv4{1.f}, sigma_a * d, sigma_s * d, {}, sigma_maj, sigma_e};
}

}
