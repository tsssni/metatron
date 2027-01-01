#include <metatron/core/distribution/piecewise.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <utility>

namespace mttr::core {

namespace {

using Entry = Piecewise_Distribution::Entry;

struct Row_Context final {
    Entry* table;
    f32 const* weights;
    f32* row_avg;
    uv2 size;
};

struct Marginal_Context final {
    Entry* table;
    f32* row_avg;
    u32 height;
};

struct Scale_Context final {
    f32* pdfs;
    f32 const* total_avg;
    uv2 size;
};

auto build(Entry* dst, f32 const* weights, u32 n) noexcept -> f32 {
    auto sum = 0.f;
    for (auto i = 0u; i < n; ++i) sum += weights[i];
    auto avg = sum / f32(n);

    for (auto i = 0u; i < n; ++i)
        dst[i] = {avg > 0.f ? weights[i] / avg : 1.f, i};

    auto s = 0u;
    auto l = 0u;
    auto next_small = [&] {
        while (s < n && (dst[s].prob >= 1.f || dst[s].alias != s)) ++s;
        return s < n ? s++ : n;
    };
    auto next_large = [&] {
        while (l < n && dst[l].prob < 1.f) ++l;
        return l < n ? l++ : n;
    };

    auto si = next_small();
    auto li = next_large();
    while (si < n && li < n) {
        dst[si].alias = li;
        dst[li].prob = (dst[li].prob + dst[si].prob) - 1.f;
        if (dst[li].prob < 1.f) {
            si = li;
            li = next_large();
        } else {
            si = next_small();
        }
    }
    while (si < n) {
        dst[si].prob = 1.f;
        si = next_small();
    }
    while (li < n) {
        dst[li].prob = 1.f;
        li = next_large();
    }
    return avg;
}

[[mttr::kernel]] auto row(Row_Context& ctx, u32 y, u32) noexcept -> void {
    if (y >= ctx.size[1]) return;
    auto offset = y * ctx.size[0];
    ctx.row_avg[y] = build(ctx.table + ctx.size[1] + offset, ctx.weights + offset, ctx.size[0]);
}

[[mttr::kernel]] auto marginal(Marginal_Context& ctx, u32 i, u32) noexcept -> void {
    if (i != 0u) return;
    ctx.row_avg[0] = build(ctx.table, ctx.row_avg, ctx.height);
}

[[mttr::kernel]] auto scale(Scale_Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= ctx.size[0] || px[1] >= ctx.size[1]) return;
    auto idx = px[1] * ctx.size[0] + px[0];
    auto avg = ctx.total_avg[0];
    ctx.pdfs[idx] = avg > 0.f ? ctx.pdfs[idx] / avg : 1.f;
}

}

auto Piecewise_Distribution::update(recorder& recorder, std::span<f32 const> weights, uv2 extent) noexcept -> void {
    update(recorder, buf<f32>{weights}, extent);
}

auto Piecewise_Distribution::update(recorder& recorder, buf<f32> weights, uv2 extent) noexcept -> void {
    size = extent;
    auto count = usize(prod(size));
    auto total = size[1] + count;
    table = buf<Entry>{total};
    pdfs = std::move(weights);
    auto row_avg = buf<f32>{size[1]};

    auto enc = pipenc{recorder};
    auto rctx = Row_Context{table.ptr, pdfs.ptr, row_avg.ptr, size};
    enc.dispatch<row>(rctx, size[1]);
    enc.barrier();
    auto mctx = Marginal_Context{table.ptr, row_avg.ptr, size[1]};
    enc.dispatch<marginal>(mctx, 1u);
    enc.barrier();
    auto sctx = Scale_Context{pdfs.ptr, row_avg.ptr, size};
    enc.dispatch<scale>(sctx, size);
    recorder.retain(std::move(row_avg));
}

auto Piecewise_Distribution::sample(fv2 const& u) const noexcept -> fv2 {
    auto pick = [](Entry const* entries, u32 n, f32 x) noexcept -> std::pair<u32, f32> {
        auto scaled = x * f32(n);
        auto i = min(u32(scaled), n - 1u);
        auto t = clamp(scaled - f32(i), 0.f, 1.f);
        auto e = entries[i];
        if (e.prob >= 1.f || t < e.prob) return {i, t / e.prob};
        return {e.alias, (t - e.prob) / (1.f - e.prob)};
    };
    auto [iy, uy] = pick(table.ptr, size[1], u[1]);
    auto [ix, ux] = pick(table.ptr + size[1] + iy * size[0], size[0], u[0]);
    return fv2{f32(ix) + ux, f32(iy) + uy} / fv2{size};
}

auto Piecewise_Distribution::pdf(fv2 const& u) const noexcept -> f32 {
    auto px = min(uv2{u * fv2{size}}, size - 1u);
    return pdfs[px[1] * size[0] + px[0]];
}

}
