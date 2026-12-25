#include <metatron/render/emitter/emitter.hpp>
#include <metatron/core/infra/atomic.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/subgroup.hpp>
#include <metatron/core/math/cmath.hpp>
#include <metatron/core/math/encode.hpp>
#include <array>
#include <bit>
#include <vector>

namespace mtt::render {

namespace {

auto merge(Light_Bounds const& a, Light_Bounds const& b) noexcept -> Light_Bounds {
    if (a.phi == 0.f) return b;
    if (b.phi == 0.f) return a;
    return {
        .bbox = core::merge(a.bbox, b.bbox),
        .cone = core::merge(a.cone, b.cone),
        .phi = a.phi + b.phi,
    };
}

auto saoh(Light_Bounds const& b) noexcept -> f32 {
    if (b.phi <= 0.f) return 0.f;
    auto cos_o = b.cone.cos_theta;
    auto sin_o = core::pow<1, 2, true>(1.f - cos_o * cos_o);
    // solid  = 2*pi * int_0^{theta_o} sin(t) dt
    // falloff = 2*pi * int_{theta_o}^{min(theta_o + pi/2, pi)} cos(t - theta_o) sin(t) dt
    auto solid = 2.f * core::pi * (1.f - cos_o);
    auto falloff = cos_o >= 0.f
        ? 0.5f * core::pi * core::pi * sin_o + core::pi * cos_o
        : core::pi * (core::pi - core::acos(cos_o)) * sin_o;
    auto extent = core::max(b.bbox.p_max - b.bbox.p_min, fv3{0.f});
    auto area = 2.f * (extent[0] * extent[1] + extent[1] * extent[2] + extent[2] * extent[0]);
    return b.phi * (solid + falloff) * (area + core::epsilon<f32>);
}

auto importance(Light_Bounds const& b, fv3 const& p, fv3 const& n) noexcept -> f32 {
    if (b.phi <= 0.f) return 0.f;

    auto pc = 0.5f * (b.bbox.p_min + b.bbox.p_max);
    auto half = 0.5f * (b.bbox.p_max - b.bbox.p_min);
    auto dp = p - pc;

    if (n != fv3{0.f} && core::dot(n, -dp) + core::dot(core::abs(n), half) <= 0.f) return 0.f;
    if (b.cone.cos_theta > 0.f) {
        auto proj = core::dot(b.cone.w, dp) + core::dot(core::abs(b.cone.w), half);
        auto sin_o = core::pow<1, 2, true>(1.f - b.cone.cos_theta * b.cone.cos_theta);
        if (proj <= -sin_o * core::length(core::abs(dp) + half)) return 0.f;
    }

    auto d2 = core::dot(dp, dp);
    auto r2_sphere = core::dot(half, half);
    auto d2_min = core::max(r2_sphere, core::epsilon<f32>);
    if (d2 <= d2_min) return b.phi / d2_min;

    auto wi = core::normalize(dp);
    auto cos_theta_b = core::pow<1, 2, true>(1.f - r2_sphere / d2);
    auto cos_tp = core::dotmax(b.cone, core::Cone{wi, cos_theta_b});
    if (cos_tp <= 0.f) return 0.f;

    auto imp = b.phi * cos_tp / d2;
    if (n == fv3{0.f}) return imp;
    auto cos_ip = core::dotmax(core::Cone{-wi, cos_theta_b}, n);
    return imp * core::max(0.f, cos_ip);
}

struct Init_Context final {
    bufv<Radiator> lights;
    bufv<Light_Bounds> bounds;
    bufv<core::Bounding_Box> scene;
    bufv<u32> active;
    bufv<u32> alive;
    u32 count;
};

[[mtt::kernel]] auto init(Init_Context& ctx, core::invocation ivc) noexcept -> void {
    auto area_bounds = [](Area_Light const& area, core::Transform const& t) noexcept -> Light_Bounds {
        auto bbox = area.shape.bounding_box(t, area.primitive);
        auto cone = area.shape.normal_cone(t, area.primitive);
        auto a = area.shape.area(t, area.primitive);
        auto [uv, duvdxy] = area.shape.uv_bounds(area.primitive);
        auto constexpr lambda = fv4{440.f, 520.f, 600.f, 680.f};
        auto L = area.emission(uv, duvdxy, lambda);
        auto phi = core::pi * a * core::max(0.f, core::avg(L));
        return {bbox, cone, phi};
    };

    auto volume_bounds = [](Volume_Light const& vol, core::Transform const& t) noexcept -> Light_Bounds {
        auto& pw = vol.medium->power;
        auto ijk = pw.to_coord(vol.primitive);
        auto bbox = t | pw.bounding_box(ijk);
        auto cone = core::Cone{{0.f, 1.f, 0.f}, -1.f};
        auto& m = t.transform;
        auto c0 = fv3{m[0][0], m[1][0], m[2][0]};
        auto c1 = fv3{m[0][1], m[1][1], m[2][1]};
        auto c2 = fv3{m[0][2], m[1][2], m[2][2]};
        auto det = core::abs(core::dot(c0, core::cross(c1, c2)));
        auto phi = core::max(0.f, pw[ijk] * det);
        return {bbox, cone, phi};
    };

    auto i = ivc.global[0];
    auto lane = i % core::subgroup::size();
    auto b = Light_Bounds{};
    if (i < ctx.count) {
        auto& rad = ctx.lights[i];
        auto& t = *rad.local_to_render;
        if (rad.light.is<Area_Light>()) b = area_bounds(*rad.light.data<Area_Light>(), t);
        else if (rad.light.is<Volume_Light>()) b = volume_bounds(*rad.light.data<Volume_Light>(), t);
        ctx.bounds[i] = b;
    }

    auto valid = i < ctx.count && b.phi > 0.f;
    auto bbox = valid ? b.bbox : core::Bounding_Box{};
    auto rank = core::subgroup::prefix(u32(valid));
    auto total = core::subgroup::sum(u32(valid));
    auto base = 0u;
    if (lane == 0u && total > 0u)
        base = core::atomic::add(ctx.alive[0], total, std::memory_order::relaxed);
    base = core::subgroup::broadcast(base, 0u);
    if (valid) ctx.active[base + rank] = i;

    auto p_min = fv3{};
    auto p_max = fv3{};
    for (auto c = 0uz; c < 3uz; ++c) {
        p_min[c] = core::subgroup::min(bbox.p_min[c]);
        p_max[c] = core::subgroup::max(bbox.p_max[c]);
    }
    if (core::subgroup::elect() && total > 0u) {
        for (auto c = 0uz; c < 3uz; ++c) {
            core::atomic::min(ctx.scene[0].p_min[c], p_min[c]);
            core::atomic::max(ctx.scene[0].p_max[c], p_max[c]);
        }
    }
}

struct Morton_Context final {
    bufv<Light_Bounds> bounds;
    bufv<core::Bounding_Box> scene;
    bufv<u32> active;
    bufv<u32> alive;
    bufv<u64> keys;
    bufv<Light_Node> nodes;
    bufv<u32> counter;
};

[[mtt::kernel]] auto morton(Morton_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    if (i == 0u) {
        ctx.counter[0] = n > 0u ? n - 1u : 0u;
        if (n == 0u) ctx.nodes[0] = {};
    }
    if (i >= n) return;
    auto idx = ctx.active[i];
    auto& s = ctx.scene[0];
    auto extent = core::max(s.p_max - s.p_min, fv3{core::epsilon<f32>});
    auto pos = core::lerp(ctx.bounds[idx].bbox.p_min, ctx.bounds[idx].bbox.p_max, 0.5f) - s.p_min;
    auto voxel = uv3{core::min(core::max(pos / extent * 1024.f, fv3{0.f}), fv3{1023.f})};
    ctx.keys[i] = (u64(core::morton_encode(voxel)) << 32) | u64(idx);
}

struct Radix_Context final {
    bufv<u32> alive;
    bufv<u64> keys;
    bufv<u64> kezs;
    bufv<u32> hist;
    u32 tiles;
    u32 shift;
};

[[mtt::kernel]] auto histogram(Radix_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    auto tile = i / core::subgroup::size();
    auto d = i < n ? u32((ctx.keys[i] >> ctx.shift) & 0xfu) : 16u;
    for (auto b = 0u; b < 16u; ++b) {
        auto s = core::subgroup::sum(u32(d == b));
        if (core::subgroup::elect() && tile < ctx.tiles) ctx.hist[b * ctx.tiles + tile] = s;
    }
}

[[mtt::kernel]] auto scan(Radix_Context& ctx, core::invocation ivc) noexcept -> void {
    auto lane = ivc.global[0];
    auto w = core::subgroup::size();
    if (lane >= w) return;
    auto offset = 0u;
    for (auto b = 0u; b < 16u; ++b) {
        for (auto base = 0u; base < ctx.tiles; base += w) {
            auto t = base + lane;
            auto v = t < ctx.tiles ? ctx.hist[b * ctx.tiles + t] : 0u;
            auto r = core::subgroup::prefix(v);
            if (t < ctx.tiles) ctx.hist[b * ctx.tiles + t] = offset + r;
            offset += core::subgroup::sum(v);
        }
    }
}

[[mtt::kernel]] auto scatter(Radix_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    auto tile = i / core::subgroup::size();
    auto d = i < n ? u32((ctx.keys[i] >> ctx.shift) & 0xfu) : 16u;
    auto rank = 0u;
    for (auto b = 0u; b < 16u; ++b) {
        auto r = core::subgroup::prefix(u32(d == b));
        if (d == b) rank = r;
    }
    if (i < n) {
        auto pos = ctx.hist[d * ctx.tiles + tile] + rank;
        ctx.kezs[pos] = ctx.keys[i];
    }
}

struct Build_Context final {
    bufv<Light_Bounds> bounds;
    bufv<u32> alive;
    bufv<u64> keys;
    bufv<Light_Node> nodes;
    bufv<u32> parents;
    bufv<u32> clusters;
    bufv<u32> states;
    bufv<u32> counter;
};

[[mtt::kernel]] auto leaf(Build_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    if (i >= n) return;
    auto idx = u32(ctx.keys[i]);
    auto id = n - 1u + i;
    ctx.nodes[id] = {
        .bounds = ctx.bounds[idx],
        .left = idx,
        .right = core::maxv<u32>,
    };
    ctx.clusters[i] = id;
}

auto select_bit(u64 mask, u32 k) noexcept -> u32 {
    auto pos = 0u;
    auto c = u32(std::popcount(mask & 0xffffffffull));
    if (k >= c) {
        mask >>= 32u;
        k -= c;
        pos += 32u;
    }
    c = u32(std::popcount(mask & 0xffffull));
    if (k >= c) {
        mask >>= 16u;
        k -= c;
        pos += 16u;
    }
    c = u32(std::popcount(mask & 0xffull));
    if (k >= c) {
        mask >>= 8u;
        k -= c;
        pos += 8u;
    }
    c = u32(std::popcount(mask & 0xfull));
    if (k >= c) {
        mask >>= 4u;
        k -= c;
        pos += 4u;
    }
    c = u32(std::popcount(mask & 0x3ull));
    if (k >= c) {
        mask >>= 2u;
        k -= c;
        pos += 2u;
    }
    c = u32(mask & 1ull);
    if (k >= c) pos += 1u;
    return pos;
}

auto ascend(Build_Context& ctx, u32& l, u32& r, u32& split) noexcept -> bool {
    auto n = ctx.alive[0];
    auto dl = l > 0u ? std::countl_zero(ctx.keys[l - 1u] ^ ctx.keys[l]) : -1;
    auto dr = r + 1u < n ? std::countl_zero(ctx.keys[r] ^ ctx.keys[r + 1u]) : -1;
    auto left_child = dr > dl;
    auto parent = left_child ? r : l - 1u;
    auto bound = left_child ? l : r;
    auto prev = core::atomic::exchange(ctx.states[parent], bound, std::memory_order::acq_rel);
    if (prev == core::maxv<u32>) return false;
    if (left_child) {
        split = r + 1u;
        r = prev;
    } else {
        split = l;
        l = prev;
    }
    return true;
}

auto fuse(Build_Context& ctx, u32 lane, u32& num, u32& ci, Light_Bounds& b) noexcept -> void {
    auto shuffle = [&](u32 src) noexcept -> Light_Bounds {
        return {
            .bbox = {core::subgroup::shuffle(b.bbox.p_min, src), core::subgroup::shuffle(b.bbox.p_max, src)},
            .cone = {core::subgroup::shuffle(b.cone.w, src), core::subgroup::shuffle(b.cone.cos_theta, src)},
            .phi = core::subgroup::shuffle(b.phi, src),
        };
    };

    auto constexpr radius = 8u;
    auto best = core::maxv<u64>;
    auto r_max = core::min(radius, num - 1u);
    for (auto d = 1u; d <= r_max; ++d) {
        auto right = lane + d;
        auto nb = shuffle(right < num ? right : lane);
        auto cost = right < num ? saoh(merge(b, nb)) : core::maxv<f32>;
        auto cbits = std::bit_cast<u32>(cost);
        if (right < num) best = core::min(best, (u64(cbits) << 32) | u64(right));
        auto lbits = core::subgroup::shuffle(cbits, lane >= d ? lane - d : lane);
        if (lane >= d && lane < num) best = core::min(best, (u64(lbits) << 32) | u64(lane - d));
    }

    auto partner = lane < num ? u32(best) : lane;
    auto nn = core::subgroup::shuffle(partner, partner);
    auto mutual = lane < num && nn == lane;
    auto merged = mutual && lane < partner;
    auto alive = lane < num && !(mutual && lane > partner);

    auto count = core::subgroup::sum(u32(merged));
    auto rank = core::subgroup::prefix(u32(merged));
    auto base = 0u;
    if (lane == 0u) base = core::atomic::sub(ctx.counter[0], count, std::memory_order::relaxed);
    base = core::subgroup::broadcast(base, 0u);

    auto r_ci = core::subgroup::shuffle(ci, partner);
    auto r_b = shuffle(partner);
    if (merged) {
        auto id = base - 1u - rank;
        b = merge(b, r_b);
        ctx.nodes[id] = {b, ci, r_ci};
        ctx.parents[ci] = id;
        ctx.parents[r_ci] = id;
        ci = id;
    }

    auto alive_mask = core::subgroup::ballot(alive);
    auto new_num = u32(std::popcount(alive_mask));
    auto gather = lane < new_num ? select_bit(alive_mask, lane) : lane;
    ci = core::subgroup::shuffle(ci, gather);
    b = shuffle(gather);
    num = new_num;
}

auto ploc(Build_Context& ctx, u32 lane, u32 l, u32 r, u32 split, bool root) noexcept -> void {
    auto half = core::subgroup::size() / 2u;
    auto left_cap = core::min(split - l, half);
    auto right_cap = core::min(r - split + 1u, half);

    auto ci = core::maxv<u32>;
    if (lane < left_cap) ci = ctx.clusters[l + lane];
    auto num_left = core::subgroup::sum(u32(ci != core::maxv<u32>));
    if (lane >= num_left && lane < num_left + right_cap) ci = ctx.clusters[split + (lane - num_left)];
    auto num = core::subgroup::sum(u32(ci != core::maxv<u32>));

    auto b = lane < num ? ctx.nodes[ci].bounds : Light_Bounds{};
    auto threshold = root ? 1u : half;
    while (num > threshold) fuse(ctx, lane, num, ci, b);
    if (lane < threshold) ctx.clusters[l + lane] = lane < num ? ci : core::maxv<u32>;
}

[[mtt::kernel]] auto build(Build_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    if (n <= 1u) return;

    auto w = core::subgroup::size();
    auto half = w / 2u;
    auto i = ivc.global[0];
    auto lane = i % w;

    auto l = i;
    auto r = i;
    auto split = 0u;
    auto active = i < n;

    while (core::subgroup::ballot(active) != 0ull) {
        if (active) active = ascend(ctx, l, r, split);
        auto size = r - l + 1u;
        auto root = active && size == n;
        auto mask = core::subgroup::ballot(active && (size > half || root));
        if (mask != 0ull) {
            core::atomic::fence(std::memory_order::acquire);
            while (mask != 0ull) {
                auto src = u32(std::countr_zero(mask));
                ploc(
                    ctx, lane,
                    core::subgroup::broadcast(l, src),
                    core::subgroup::broadcast(r, src),
                    core::subgroup::broadcast(split, src),
                    bool(core::subgroup::broadcast(u32(root), src))
                );
                mask &= mask - 1ull;
            }
            core::atomic::fence(std::memory_order::release);
        }
        if (root) active = false;
    }
}

auto fuse(Build_Context& ctx, u32& num, std::array<u32, 32>& ci, std::array<Light_Bounds, 32>& lb) noexcept -> void {
    auto constexpr radius = 8u;
    auto best = std::array<u64, 32>{};
    for (auto i = 0u; i < num; ++i) best[i] = core::maxv<u64>;

    for (auto i = 0u; i < num; ++i) {
        auto hi = core::min(num, i + radius + 1u);
        for (auto j = i + 1u; j < hi; ++j) {
            auto cbits = u64(std::bit_cast<u32>(saoh(merge(lb[i], lb[j])))) << 32;
            best[i] = core::min(best[i], cbits | u64(j));
            best[j] = core::min(best[j], cbits | u64(i));
        }
    }

    auto count = 0u;
    for (auto i = 0u; i < num; ++i) {
        auto j = u32(best[i]);
        if (i < j && u32(best[j]) == i) ++count;
    }
    auto base = core::atomic::sub(ctx.counter[0], count, std::memory_order::relaxed);

    auto write = 0u;
    auto rank = 0u;
    for (auto i = 0u; i < num; ++i) {
        auto j = u32(best[i]);
        auto mutual = u32(best[j]) == i;
        if (mutual && i > j) continue;
        if (mutual) {
            auto id = base - 1u - rank;
            ++rank;
            auto b = merge(lb[i], lb[j]);
            ctx.nodes[id] = {b, ci[i], ci[j]};
            ctx.parents[ci[i]] = id;
            ctx.parents[ci[j]] = id;
            ci[write] = id;
            lb[write] = b;
        } else {
            ci[write] = ci[i];
            lb[write] = lb[i];
        }
        ++write;
    }
    num = write;
}

auto ploc(Build_Context& ctx, u32 l, u32 r, u32 split, bool root) noexcept -> void {
    auto constexpr half = 16u;
    auto ci = std::array<u32, 32>{};
    auto lb = std::array<Light_Bounds, 32>{};
    auto num = 0u;

    auto left_cap = core::min(split - l, half);
    for (auto k = 0u; k < left_cap; ++k) {
        auto id = ctx.clusters[l + k];
        if (id == core::maxv<u32>) break;
        ci[num] = id;
        lb[num] = ctx.nodes[id].bounds;
        ++num;
    }

    auto right_cap = core::min(r - split + 1u, half);
    for (auto k = 0u; k < right_cap; ++k) {
        auto id = ctx.clusters[split + k];
        if (id == core::maxv<u32>) break;
        ci[num] = id;
        lb[num] = ctx.nodes[id].bounds;
        ++num;
    }

    auto threshold = root ? 1u : half;
    while (num > threshold) fuse(ctx, num, ci, lb);
    for (auto k = 0u; k < threshold; ++k)
        ctx.clusters[l + k] = k < num ? ci[k] : core::maxv<u32>;
}

[[mtt::kernel]] auto scalar(Build_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    if (n <= 1u || i >= n) return;

    auto constexpr half = 16u;
    auto l = i;
    auto r = i;
    auto split = 0u;

    while (ascend(ctx, l, r, split)) {
        auto size = r - l + 1u;
        auto root = size == n;
        if (size > half || root) ploc(ctx, l, r, split, root);
        if (root) break;
    }
}

struct Trail_Context final {
    bufv<u32> alive;
    bufv<Light_Node> nodes;
    bufv<u32> parents;
    bufv<u64> trails;
};

[[mtt::kernel]] auto trail(Trail_Context& ctx, core::invocation ivc) noexcept -> void {
    auto n = ctx.alive[0];
    auto i = ivc.global[0];
    if (i >= n) return;
    auto curr = n - 1u + i;
    auto idx = ctx.nodes[curr].left;
    auto bits = 0ull;
    while (ctx.parents[curr] != core::maxv<u32>) {
        auto parent = ctx.parents[curr];
        bits = (bits << 1u) | u64(ctx.nodes[parent].right == curr);
        curr = parent;
    }
    ctx.trails[idx] = bits;
}

struct Patch_Context final {
    twinv<Divider> dividers;
    bufv<u32> indices;
    u32 count;
};

[[mtt::kernel]] auto patch(Patch_Context& ctx, core::invocation ivc) noexcept -> void {
    auto i = ivc.global[0];
    if (i < ctx.count) ctx.dividers[i].emitter_idx = ctx.indices[i];
}

}

Emitter::Emitter(
    std::span<Radiator> radiators,
    core::span<twinv<Divider>> dividers,
    core::recorder& recorder
) noexcept {
    auto emit_of = [](Divider const& div) noexcept -> Spectrum_Texture {
        return div.material.visit([](auto* ptr) noexcept -> Spectrum_Texture {
            using M = std::remove_pointer_t<decltype(ptr)>;
            if constexpr (requires(M const& m) { m.emission; }) return twinv<M>{ptr}.host()->emission;
            else return {};
        });
    };
    auto size_of = [](Divider const& div) noexcept -> usize {
        return div.shape.visit([](auto* ptr) noexcept {
            using S = std::remove_pointer_t<decltype(ptr)>;
            return twinv<S>{ptr}.host()->size();
        });
    };
    auto vol_of = [](Divider const& div) noexcept -> usize {
        using IM = Interface_Material;
        using HM = Heterogeneous_Medium;
        if (!div.material.is<IM>() || !div.int_medium.is<HM>())
            return 0uz;
        return core::prod(twinv<HM const>{div.int_medium.data<HM>()}.host()->power.dimensions());
    };

    auto* hosts = dividers ? dividers.buffer.host() : nullptr;
    auto num_areas = 0uz;
    auto num_volumes = 0uz;
    for (auto i = 0uz; i < dividers.size; ++i) {
        if (emit_of(hosts[i])) num_areas += size_of(hosts[i]);
        else num_volumes += vol_of(hosts[i]);
    }

    auto num_finite = num_areas + num_volumes;
    auto all = std::vector<Radiator>{};
    all.reserve(num_finite + radiators.size());

    areas = {buf<Area_Light>{num_areas}, num_areas};
    volumes = {buf<Volume_Light>{num_volumes}, num_volumes};
    if (num_areas > 0uz) areas.buffer.map();
    if (num_volumes > 0uz) volumes.buffer.map();
    auto div_indices = std::vector<u32>(dividers.size, ~0u);
    auto area_idx = 0uz;
    auto vol_idx = 0uz;
    auto push_area = [&](usize i, Divider const& div, Spectrum_Texture emission) {
        div_indices[i] = u32(all.size());
        auto count = size_of(div);
        for (auto p = 0uz; p < count; ++p) {
            areas[area_idx] = Area_Light{div.shape, u32(p), emission};
            all.push_back(Radiator{Light{areas.buffer.ptr + area_idx}, div.local_to_render});
            ++area_idx;
        }
    };
    auto push_volume = [&](usize i, Divider const& div, usize count) {
        div_indices[i] = u32(all.size());
        auto* med = div.int_medium.data<Heterogeneous_Medium>();
        for (auto p = 0uz; p < count; ++p) {
            volumes[vol_idx] = Volume_Light{med, u32(p)};
            all.push_back(Radiator{Light{volumes.buffer.ptr + vol_idx}, div.int_to_render});
            ++vol_idx;
        }
    };
    for (auto i = 0uz; i < dividers.size; ++i) {
        auto& div = hosts[i];
        if (auto emission = emit_of(div)) push_area(i, div, emission);
        else if (auto count = vol_of(div)) push_volume(i, div, count);
    }
    if (num_areas > 0uz) areas.buffer.unmap();
    if (num_volumes > 0uz) volumes.buffer.unmap();

    for (auto& rad : radiators)
        if (rad.light.is<Environment_Light>() || rad.light.is<Atmosphere_Light>())
            all.push_back(rad);

    lights = {buf<Radiator>{std::span<Radiator>{all}}, all.size()};
    if (num_finite == 0uz) return;

    if (dividers.size > 0uz) {
        auto indices = buf<u32>{std::span<u32>{div_indices}};
        auto patch_ctx = Patch_Context{dividers.buffer, indices, u32(dividers.size)};
        core::pipenc{recorder, patch, patch_ctx}.dispatch({u32(dividers.size), 1u, 1u});
        recorder.retain(std::move(indices));
    }

    auto n = u32(num_finite);
    auto num_nodes = usize(2u * n - 1u);
    nodes = {buf<Light_Node>{num_nodes}, num_nodes};
    trails = {buf<u64>{num_finite, core::maxv<u64>}, num_finite};

    auto bounds = buf<Light_Bounds>{usize(n)};
    auto scene = buf<core::Bounding_Box>{1uz, {}};
    auto active = buf<u32>{usize(n)};
    auto alive = buf<u32>{1uz, 0u};

    auto w = core::subgroup::size();
    auto tiles = (n + w - 1u) / w;
    auto aligned = tiles * w;
    auto keys = buf<u64>{usize(n)};
    auto kezs = buf<u64>{usize(n)};
    auto hist = buf<u32>{usize(16u * tiles)};
    auto parents = buf<u32>{num_nodes, core::maxv<u32>};
    auto clusters = buf<u32>{usize(n)};
    auto states = buf<u32>{usize(n), core::maxv<u32>};
    auto counter = buf<u32>{1uz, 0u};

    auto init_ctx = Init_Context{lights.buffer, bounds, scene, active, alive, n};
    core::pipenc{recorder, init, init_ctx}.dispatch({aligned, 1u, 1u});

    auto morton_ctx = Morton_Context{bounds, scene, active, alive, keys, nodes.buffer, counter};
    core::pipenc{recorder, morton, morton_ctx}.dispatch({n, 1u, 1u});

    auto radix_ctx = Radix_Context{alive, keys, kezs, hist, tiles, 0u};
    for (auto pass = 0u; pass < 8u; ++pass) {
        radix_ctx.shift = 32u + pass * 4u;
        core::pipenc{recorder, histogram, radix_ctx}.dispatch({aligned, 1u, 1u});
        core::pipenc{recorder, scan, radix_ctx}.dispatch({w, 1u, 1u});
        core::pipenc{recorder, scatter, radix_ctx}.dispatch({aligned, 1u, 1u});
        std::swap(radix_ctx.keys, radix_ctx.kezs);
    }

    auto build_ctx = Build_Context{bounds, alive, radix_ctx.keys, nodes.buffer, parents, clusters, states, counter};
    core::pipenc{recorder, leaf, build_ctx}.dispatch({n, 1u, 1u});
    if (w > 1u) core::pipenc{recorder, build, build_ctx}.dispatch({aligned, 1u, 1u});
    else core::pipenc{recorder, scalar, build_ctx}.dispatch({n, 1u, 1u});

    auto trail_ctx = Trail_Context{alive, nodes.buffer, parents, trails.buffer};
    core::pipenc{recorder, trail, trail_ctx}.dispatch({n, 1u, 1u});

    recorder.retain(
        std::move(bounds), std::move(scene), std::move(active), std::move(alive),
        std::move(keys), std::move(kezs), std::move(hist),
        std::move(parents), std::move(clusters), std::move(states), std::move(counter)
    );
}

auto Emitter::sample(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction {
    if (!lights) return {};

    auto num_finite = areas.size + volumes.size;
    auto num_inf = lights.size - num_finite;
    auto has_bvh = nodes && nodes[0].bounds.phi > 0.f;
    auto p_inf = num_inf > 0uz ? (has_bvh ? 0.5f : 1.f) : 0.f;
    if (num_inf > 0uz && (!has_bvh || u < p_inf)) {
        auto u_inf = u / p_inf;
        auto i = core::clamp(usize(u_inf * num_inf), 0uz, num_inf - 1);
        auto idx = u32(num_finite + i);
        auto& rad = lights[idx];
        return {rad.light, rad.local_to_render, p_inf / f32(num_inf), idx};
    }
    if (!has_bvh) return {};

    auto u_bvh = (u - p_inf) / (1.f - p_inf);
    auto pdf = 1.f - p_inf;
    auto node_idx = 0u;
    while (nodes[node_idx].right != core::maxv<u32>) {
        auto& node = nodes[node_idx];
        auto ci = importance(nodes[node.left].bounds, ctx.r.o, ctx.n);
        auto cj = importance(nodes[node.right].bounds, ctx.r.o, ctx.n);
        auto sum = ci + cj;
        if (sum == 0.f) return {};
        auto p_left = ci / sum;
        if (u_bvh < p_left) {
            u_bvh = core::saturate<true>(u_bvh / p_left);
            pdf *= p_left;
            node_idx = node.left;
        } else {
            u_bvh = core::saturate<true>(core::guarded_div(u_bvh - p_left, 1.f - p_left));
            pdf *= 1.f - p_left;
            node_idx = node.right;
        }
    }

    auto idx = nodes[node_idx].left;
    auto& rad = lights[idx];
    return {rad.light, rad.local_to_render, pdf, idx};
}

auto Emitter::sample_infinite(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction {
    auto num_finite = areas.size + volumes.size;
    auto num_inf = lights.size - num_finite;
    if (num_inf == 0uz) return {};
    auto i = core::clamp(usize(u * num_inf), 0uz, num_inf - 1);
    auto idx = u32(num_finite + i);
    auto& rad = lights[idx];
    return {rad.light, rad.local_to_render, 1.f / f32(num_inf), idx};
}

auto Emitter::pdf(core::Ray_Context const& ctx, u32 idx) const noexcept -> Emitter_Interaction {
    if (!lights || idx >= lights.size) return {};
    auto& rad = lights[idx];
    auto num_finite = areas.size + volumes.size;
    auto num_inf = lights.size - num_finite;
    auto has_bvh = nodes && nodes[0].bounds.phi > 0.f;
    auto p_inf = num_inf > 0uz ? (has_bvh ? 0.5f : 1.f) : 0.f;
    if (idx >= num_finite)
        return {rad.light, rad.local_to_render, p_inf / f32(num_inf), idx};
    if (!has_bvh || trails[idx] == core::maxv<u64>)
        return {rad.light, rad.local_to_render, 0.f, idx};

    auto trail = trails[idx];
    auto pdf = 1.f - p_inf;
    auto node_idx = 0u;
    while (nodes[node_idx].right != core::maxv<u32>) {
        auto& node = nodes[node_idx];
        auto ci = importance(nodes[node.left].bounds, ctx.r.o, ctx.n);
        auto cj = importance(nodes[node.right].bounds, ctx.r.o, ctx.n);
        auto sum = ci + cj;
        if (sum == 0.f) return {rad.light, rad.local_to_render, 0.f, idx};
        auto right = bool(trail & 1ull);
        trail >>= 1u;
        pdf *= (right ? cj : ci) / sum;
        node_idx = right ? node.right : node.left;
    }
    return {rad.light, rad.local_to_render, pdf, idx};
}

}
