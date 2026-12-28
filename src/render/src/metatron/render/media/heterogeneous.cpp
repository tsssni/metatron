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
    auto dims = uv3{ctx.storage.size()};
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
    auto extent = uzv3{p_max - p_min + 1};
    auto count = core::prod(extent);
    auto lane = id % size;

    for (auto i = usize(lane); i < count; i += size) {
        auto idx = iv3{i / (extent[1] * extent[2]), (i / extent[2]) % extent[1], i % extent[2]};
        auto ijk = p_min + idx;
        if (ctx.density.inside(ijk)) maj = core::max(maj, ctx.density[ijk]);
    }
    maj = core::subgroup::max(maj);
    if (core::subgroup::elect()) ctx.storage[uzv3{group}] = fv4{maj, 0.f, 0.f, 0.f};
}

[[mttr::kernel]] auto radiant(Context& ctx, u32 id, u32 size) noexcept -> void {
    auto dims = uv3{ctx.storage.size()};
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
    auto extent = uzv3{p_max - p_min + 1};
    auto count = core::prod(extent);
    auto lane = id % size;

    for (auto i = usize(lane); i < count; i += size) {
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
        auto avg_L = count > 0uz ? sum / f32(count) : 0.f;
        auto phi = 4.f * core::pi * core::prod(voxel_size) * avg_L;
        ctx.storage[uzv3{group}] = fv4{phi, 0.f, 0.f, 0.f};
    }
}

}

Heterogeneous_Medium::Iterator::Iterator(Heterogeneous_Medium const& m, core::Ray_Context const& ctx, f32 t) noexcept {
    medium = &m;
    lambda = ctx.lambda;
    sigma_a = (ctx.lambda & medium->sigma_a);
    sigma_s = (ctx.lambda & medium->sigma_s);
    sigma_maj = fv4{0.f};

    transmittance = fv4{1.f};
    r = ctx.r;
    cell = medium->majorant.to_index(r.o);
    offset = iv3{0};

    t_max = t;
    t_cell = t_max;
    t_boundary = t_max;
    t_transmitted = 0.f;

    if (!medium->majorant.inside(cell)) {
        auto [t_enter, t_exit] = core::hit(r, medium->majorant.bounding_box());
        if (t_exit < -core::epsilon<f32> || t_enter > t_exit + core::epsilon<f32> || t_enter >= t_max) return;
        t_enter = core::max(0.f, t_enter);
        r.o = r.o + t_enter * r.d;
        t_boundary -= t_enter;
        t_cell = t_boundary;
        cell = core::clamp<i32, 3>(medium->majorant.to_index(r.o), iv3{0}, medium->majorant.dimensions() - 1);
    }
    update_majorant(t_max);
}

auto Heterogeneous_Medium::Iterator::march(f32 uu) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function> {
    transmittance = {1.f};
    t_transmitted = 0.f;
    u = uu;

    while (true) {
        auto sigma_t = sigma_a + sigma_s;
        auto t_u = core::Exponential_Distribution{sigma_maj[0]}.sample(u);
        if (t_boundary <= t_cell && t_u >= t_boundary) {
            update_transmittance(t_boundary);
            return {medium->phase, r.o, t_max, transmittance};
        } else if (t_boundary > t_cell && t_u >= t_cell) {
            update_transmittance(t_cell);
            update_majorant(t_boundary);
        } else {
            update_transmittance(t_u);
            auto density = std::as_const(medium->density)(r.o);
            auto temperature = medium->temperature ? std::as_const(medium->temperature)(r.o) : 0.f;
            auto sigma_e = lambda & Blackbody_Spectrum{temperature};
            return {
                medium->phase,
                r.o,
                t_transmitted,
                transmittance,
                density * sigma_a,
                density * sigma_s,
                core::max(sigma_maj - density * sigma_t, fv4{0.f}),
                sigma_maj,
                sigma_e,
            };
        }
    }
}

auto Heterogeneous_Medium::Iterator::update_majorant(f32 t) noexcept -> void {
    auto inside = medium->majorant.inside(cell);
    auto sign = core::sign(r.d);
    auto next_inside = medium->majorant.inside(cell + offset);
    if (inside && !next_inside) {
        t_cell = t_boundary;
        sigma_maj = fv4{0.f};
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
    sigma_maj = medium->majorant[cell] * (sigma_a + sigma_s);
}

auto Heterogeneous_Medium::Iterator::update_transmittance(f32 t) noexcept -> void {
    t_transmitted += t;
    t_boundary -= t;
    t_cell -= t;
    r.o += t * r.d;
    auto exp = core::exp(-sigma_maj * t);
    u = core::saturate<true>(1.f - (1.f - u) / exp[0]);
    transmittance *= exp;
}

Heterogeneous_Medium::Heterogeneous_Medium(Descriptor const& d, core::recorder& recorder) noexcept
: phase(d.phase),
  sigma_a(d.sigma_a),
  sigma_s(d.sigma_s),
  density(d.density),
  temperature(d.temperature),
  majorant({
      d.density.visit([](auto* ptr) noexcept {
          using V = std::remove_pointer_t<decltype(ptr)>;
          return twinv<V>{ptr}.host()->bounding_box();
      }),
      d.dimensions,
  }),
  power({
      majorant.bbox,
      d.temperature ? d.size : uzv3{0},
  }) {
    auto maj = frw3{};
    maj.update<core::ordinary<32>, core::encoding::sf>(d.dimensions);
    auto ctx = Context{density, temperature, sigma_a, majorant.bbox, maj};
    core::pipenc{recorder}.dispatch<major>(ctx, u32(core::prod(d.dimensions)) * core::subgroup::size());
    core::memonc{recorder}.copy(maj, majorant.storage);
    recorder.retain(std::move(maj));
    if (!d.temperature || core::prod(d.size) == 0uz) return;

    auto pw = frw3{};
    pw.update<core::ordinary<32>, core::encoding::sf>(d.size);
    ctx.storage = pw;
    core::pipenc{recorder}.dispatch<radiant>(ctx, u32(core::prod(d.size)) * core::subgroup::size());
    core::memonc{recorder}.copy(pw, power.storage);
    recorder.retain(std::move(pw));
}

auto Heterogeneous_Medium::begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator {
    return {*this, ctx, t_max};
}

auto Heterogeneous_Medium::sample(core::Ray_Context const& ctx, fv3 const& u, usize idx) const noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function> {
    auto bbox = power.bounding_box(power.to_coord(idx));
    auto p = core::lerp(bbox.p_min, bbox.p_max, u);
    auto t = core::length(p - ctx.r.o);
    auto d = std::as_const(density)(p);
    auto temp = temperature ? std::as_const(temperature)(p) : 0.f;
    auto sigma_a = ctx.lambda & this->sigma_a;
    auto sigma_s = ctx.lambda & this->sigma_s;
    auto sigma_e = ctx.lambda & Blackbody_Spectrum{temp};
    auto cell = core::clamp<i32, 3>(majorant.to_index(p), iv3{0}, majorant.dimensions() - 1);
    auto sigma_maj = majorant[cell] * (sigma_a + sigma_s);
    return {phase, p, t, fv4{1.f}, sigma_a * d, sigma_s * d, {}, sigma_maj, sigma_e};
}

}
