#include <metatron/core/backend/accel.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <metatron/core/math/encode.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/stl/thread.hpp>
#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <ranges>
#include <tuple>
#include <vector>

namespace mtt::core {

namespace {

auto build(
    std::vector<Bounding_Box> const& boxes,
    std::vector<u8> const& masks = {},
    u32 num_guide_leaf_prims = 4u
) noexcept -> std::tuple<std::vector<u32>, std::vector<blas::data::node>> {
    struct node_t final {
        Bounding_Box bbox;
        std::unique_ptr<node_t> left;
        std::unique_ptr<node_t> right;
        u32 morton_code;
        u32 split_axis;
        u32 div_idx;
        u32 num_prims{0u};
        u8 mask{0xffu};
    };

    struct prim_t final {
        Bounding_Box bbox;
        u32 idx;
        u32 morton_code;
        u8 mask{0xffu};
    };

    if (boxes.empty()) return {};
    auto prims = std::vector<prim_t>(boxes.size());
    auto bvh = std::vector<blas::data::node>{};
    for (auto i = 0u; i < boxes.size(); ++i)
        prims[i] = {.bbox = boxes[i], .idx = i, .mask = masks.empty() ? u8(0xffu) : masks[i]};

    auto render_bbox = Bounding_Box{};
    for (auto& p : prims)
        render_bbox = merge(render_bbox, p.bbox);
    for (auto& p : prims) {
        auto extent = max(render_bbox.p_max - render_bbox.p_min, fv3{epsilon<f32>});
        auto pos = lerp(p.bbox.p_min, p.bbox.p_max, 0.5f) - render_bbox.p_min;
        auto voxel = uv3{min(pos / extent * 1024.f, fv3{1023.f})};
        p.morton_code = morton_encode(voxel);
    }
    std::ranges::sort(prims, [](auto& a, auto& b) {
        return a.morton_code < b.morton_code;
    });

    auto intervals = std::vector<uv2>{};
    for (auto start = 0u, end = 0u; end <= prims.size(); ++end) {
        auto constexpr mask = 0x3ffc0000;
        if (false
            || end == prims.size()
            || (prims[start].morton_code & mask) != (prims[end].morton_code & mask)) {
            intervals.push_back({start, end});
            start = end;
        }
    }

    auto morton_split = [&](this auto self, uv2 interval, i32 bit) -> std::unique_ptr<node_t> {
        auto [start, end] = interval;
        auto n = end - start;
        if (bit < 0 || n <= num_guide_leaf_prims) {
            auto node = std::make_unique<node_t>();
            node->div_idx = start;
            node->num_prims = n;
            node->bbox = Bounding_Box{};
            node->mask = 0u;
            for (auto i = start; i < end; ++i) {
                node->bbox = merge(node->bbox, prims[i].bbox);
                node->mask |= prims[i].mask;
            }
            return node;
        } else {
            auto mask = 1u << bit;
            auto start_split_bit = prims[start].morton_code & mask;
            auto split = start + 1;
            for (; split < end; ++split) {
                auto split_bit = prims[split].morton_code & mask;
                if (split_bit != start_split_bit) break;
            }
            if (split == end) return self(interval, bit - 1);

            auto node = std::make_unique<node_t>();
            node->left = self({start, split}, bit - 1);
            node->right = self({split, end}, bit - 1);
            node->bbox = merge(node->left->bbox, node->right->bbox);
            node->split_axis = bit % 3;
            node->mask = u8(node->left->mask | node->right->mask);
            return node;
        }
    };
    auto lbvh_nodes = std::vector<std::unique_ptr<node_t>>(intervals.size());
    scheduler::sync_parallel(
        uzv1{intervals.size()},
        [&](auto idx) {
            auto [i] = idx;
            lbvh_nodes[i] = morton_split(intervals[i], 29 - 12);
        }
    );

    auto area_split = [&](this auto self, std::vector<std::unique_ptr<node_t>>&& nodes) -> std::unique_ptr<node_t> {
        if (nodes.size() == 0) return nullptr;
        else if (nodes.size() == 1) return std::move(nodes.front());

        auto root = std::make_unique<node_t>();
        root->bbox = Bounding_Box{};
        for (auto& node : nodes)
            root->bbox = merge(root->bbox, node->bbox);

        auto cbox = Bounding_Box{};
        for (auto& node : nodes) {
            auto c = lerp(node->bbox.p_min, node->bbox.p_max, 0.5f);
            cbox = merge(cbox, {c, c});
        }
        root->split_axis = maxi(abs(cbox.p_max - cbox.p_min));

        auto constexpr num_buckets = 12;
        auto buckets = std::vector<std::tuple<Bounding_Box, i32>>(num_buckets);
        for (auto& node : nodes) {
            auto c = lerp(node->bbox.p_min, node->bbox.p_max, 0.5f);
            auto d = guarded_div(
                c[root->split_axis] - cbox.p_min[root->split_axis],
                cbox.p_max[root->split_axis] - cbox.p_min[root->split_axis]
            );
            auto b = min(num_buckets - 1, i32(num_buckets * d));
            auto& [bbox, count] = buckets[b];
            bbox = merge(bbox, node->bbox);
            ++count;
        }

        auto sah = std::vector<f32>(num_buckets - 1);
        for (auto i = 0; i < num_buckets - 1; ++i) {
            auto b = vector<Bounding_Box, 2>{};
            auto c = iv2{};
            for (auto j = 0; j <= i; ++j) {
                auto& [bbox, count] = buckets[j];
                b[0] = merge(b[0], bbox);
                c[0] += count;
            }
            for (auto j = i + 1; j < num_buckets; ++j) {
                auto& [bbox, count] = buckets[j];
                b[1] = merge(b[1], bbox);
                c[1] += count;
            }
            auto s = foreach([](auto& bbox, auto) { return area(bbox); }, b);
            sah[i] = 0.125f + sum(mul(s, c)) / area(root->bbox);
        }

        auto split_idx = std::ranges::distance(sah.begin(), std::ranges::min_element(sah)) + 1;
        auto splitted_iter = std::ranges::partition(nodes, [&](auto& node) {
            auto c = lerp(node->bbox.p_min, node->bbox.p_max, 0.5f);
            auto d = guarded_div(
                c[root->split_axis] - cbox.p_min[root->split_axis],
                cbox.p_max[root->split_axis] - cbox.p_min[root->split_axis]
            );
            auto b = min(num_buckets - 1, i32(num_buckets * d));
            return b < split_idx;
        });

        if (false
            || std::ranges::begin(splitted_iter) == std::ranges::begin(nodes)
            || std::ranges::begin(splitted_iter) == std::ranges::end(nodes)) {
            splitted_iter = std::ranges::subrange(std::ranges::begin(nodes) + 1, std::ranges::end(nodes));
        }

        auto range_split = [](auto&& begin, auto&& end) {
            return std::ranges::subrange(begin, end)
                | std::views::transform([](auto& n) { return std::move(n); })
                | std::ranges::to<std::vector<std::unique_ptr<node_t>>>();
        };
        auto left = range_split(std::ranges::begin(nodes), std::ranges::begin(splitted_iter));
        auto right = range_split(std::ranges::begin(splitted_iter), std::ranges::end(nodes));
        root->left = self(std::move(left));
        root->right = self(std::move(right));
        root->mask = u8(root->left->mask | root->right->mask);
        return root;
    };
    auto root = area_split(std::move(lbvh_nodes));

    auto traverse = [&bvh](this auto self, node_t const* node) -> void {
        if (node->num_prims > 0) {
            bvh.push_back({
                .bbox = node->bbox,
                .prim = node->div_idx,
                .num_prims = u16(node->num_prims),
                .axis = 0u,
                .mask = node->mask,
            });
        } else {
            bvh.push_back({
                .bbox = node->bbox,
                .right = 0u,
                .num_prims = 0u,
                .axis = u8(node->split_axis),
                .mask = node->mask,
            });
            auto idx = bvh.size() - 1;
            self(node->left.get());
            bvh[idx].right = u32(bvh.size());
            self(node->right.get());
        }
    };
    traverse(root.get());

    auto order = prims
        | std::views::transform([](auto& p) { return p.idx; })
        | std::ranges::to<std::vector<u32>>();
    return {std::move(order), std::move(bvh)};
}

auto align(fm44 const& m, Bounding_Box const& b) noexcept -> Bounding_Box {
    auto out = Bounding_Box{};
    for (auto i = 0; i < 8; ++i) {
        auto p = fv4{
            (i & 1) ? b.p_max[0] : b.p_min[0],
            (i & 2) ? b.p_max[1] : b.p_min[1],
            (i & 4) ? b.p_max[2] : b.p_min[2],
            1.f,
        };
        auto q = m | p;
        auto v = fv3{q[0], q[1], q[2]};
        out = merge(out, {v, v});
    }
    return out;
}

}

auto blas::data::operator()(Ray const& r, u32 prim_idx) const noexcept -> fv4 {
    auto rs = r.d;
    auto ri = maxi(abs(rs));
    std::swap(rs[2], rs[ri]);
    auto rt = fv3{-rs[0], -rs[1], 1.f} / rs[2];

    auto local_to_shear = [&](auto&& x) {
        auto y = x - r.o;
        std::swap(y[2], y[ri]);
        auto z = y[2] * rt;
        y[2] = 0.f;
        return y + z;
    };

    auto i0 = indices[prim_idx * 3 + 0];
    auto i1 = indices[prim_idx * 3 + 1];
    auto i2 = indices[prim_idx * 3 + 2];
    auto v = vector<fv3, 3>{
        local_to_shear(vertices[i0]),
        local_to_shear(vertices[i1]),
        local_to_shear(vertices[i2]),
    };

    auto ef = [](fv2 p, fv2 v0, fv2 v1) -> f32 {
        return determinant(fm22{v1 - v0, p - v0});
    };
    auto e = fv3{
        ef({0.f}, v[1], v[2]),
        ef({0.f}, v[2], v[0]),
        ef({0.f}, v[0], v[1]),
    };
    auto det = sum(e);

    if (false
        || abs(det) < epsilon<f32>
        || signbit(e[0]) != signbit(e[1])
        || signbit(e[1]) != signbit(e[2])) return fv4{inf<f32>};

    auto bary = e / det;
    auto t = blerp(v, bary)[2];
    if (!(t >= epsilon<f32>)) return fv4{inf<f32>};

    auto ng = cross(vertices[i1] - vertices[i0], vertices[i2] - vertices[i0]);
    auto face = dot(ng, r.d) < 0.f ? 1.f : -1.f;
    return fv4{bary[1], bary[2], face, t};
}

auto blas::destroy() noexcept -> void {
    if (idx == maxv<u32>) return;
    auto lock = std::lock_guard{context::instance().impl->mutex};
    if (idx < context::instance().impl->blas_pool.size())
        context::instance().impl->blas_pool[idx].reset();
    idx = maxv<u32>;
}

auto blas::update(span<fv3> vertices, span<u32> indices) noexcept -> void {
    auto lock = std::lock_guard{context::instance().impl->mutex};
    if (idx == maxv<u32>) {
        idx = u32(context::instance().impl->blas_pool.size());
        context::instance().impl->blas_pool.emplace_back(std::make_unique<blas::data>());
    }
    auto* data = context::instance().impl->blas_pool[idx].get();
    data->vertices.assign(vertices.buffer.ptr, vertices.buffer.ptr + vertices.size);
    data->indices.assign(indices.buffer.ptr, indices.buffer.ptr + indices.size);
    data->boxes.clear();
}

auto blas::update(span<Bounding_Box> boxes) noexcept -> void {
    auto lock = std::lock_guard{context::instance().impl->mutex};
    if (idx == maxv<u32>) {
        idx = u32(context::instance().impl->blas_pool.size());
        context::instance().impl->blas_pool.emplace_back(std::make_unique<blas::data>());
    }
    auto* data = context::instance().impl->blas_pool[idx].get();
    data->vertices.clear();
    data->indices.clear();
    data->boxes.assign(boxes.buffer.ptr, boxes.buffer.ptr + boxes.size);
}

auto tlas::destroy() noexcept -> void {
    if (idx == maxv<u32>) return;
    auto lock = std::lock_guard{context::instance().impl->mutex};
    if (idx < context::instance().impl->tlas_pool.size())
        context::instance().impl->tlas_pool[idx].reset();
    idx = maxv<u32>;
}

auto tlas::update(span<instance> instances) noexcept -> void {
    auto lock = std::lock_guard{context::instance().impl->mutex};
    if (idx == maxv<u32>) {
        idx = u32(context::instance().impl->tlas_pool.size());
        context::instance().impl->tlas_pool.emplace_back(std::make_unique<tlas::data>());
    }
    auto* data = context::instance().impl->tlas_pool[idx].get();
    data->instances.assign(instances.buffer.ptr, instances.buffer.ptr + instances.size);
    data->inv_transforms.resize(data->instances.size());
    for (auto i = 0uz; i < data->instances.size(); ++i)
        data->inv_transforms[i] = inverse(data->instances[i].transform);
}

auto tlas::operator()(
    Ray const& r,
    fv2 const& range, u8 mask, bool any_hit
) const noexcept -> hit {
    if (idx == maxv<u32>) return {};
    auto* td = context::instance().impl->tlas_pool[idx].get();
    if (!td || td->nodes.empty() || (td->nodes[0].mask & mask) == 0) return {};

    auto best = hit{};
    best.pos[3] = range[1];

    auto inv_d = 1.f / r.d;
    auto stack = std::array<u32, 64>{};
    auto top = 0uz;
    stack[top++] = 0u;

    while (top > 0) {
        auto node_idx = stack[--top];
        auto* node = &td->nodes[node_idx];
        if ((node->mask & mask) == 0) continue;
        auto b = core::hit(r, inv_d, node->bbox);
        if (b[1] < range[0] - epsilon<f32> || b[0] > b[1] + epsilon<f32> || best.pos[3] < b[0]) continue;

        if (node->num_prims == 0) {
            if (r.d[node->axis] < 0.f) {
                stack[top++] = node_idx + 1;
                stack[top++] = node->right;
            } else {
                stack[top++] = node->right;
                stack[top++] = node_idx + 1;
            }
            continue;
        }

        for (auto i = node->prim; i < node->prim + u32(node->num_prims); ++i) {
            auto inst_idx = td->order[i];
            auto& inst = td->instances[inst_idx];
            if ((inst.mask & mask) == 0 || inst.geometry.idx == maxv<u32>) continue;

            auto* bd = context::instance().impl->blas_pool[inst.geometry.idx].get();
            if (!bd || bd->nodes.empty()) continue;

            auto& inv_m = td->inv_transforms[inst_idx];
            auto lo4 = inv_m | fv4{r.o[0], r.o[1], r.o[2], 1.f};
            auto ld4 = inv_m | fv4{r.d[0], r.d[1], r.d[2], 0.f};
            auto lo = fv3{lo4[0], lo4[1], lo4[2]};
            auto ld = fv3{ld4[0], ld4[1], ld4[2]};
            auto lray = Ray{lo, ld};
            auto linv_d = 1.f / ld;

            auto bstack = std::array<u32, 64>{};
            auto btop = 0uz;
            bstack[btop++] = 0u;

            while (btop > 0) {
                auto bidx = bstack[--btop];
                auto* bnode = &bd->nodes[bidx];
                auto bb = core::hit(lray, linv_d, bnode->bbox);
                if (bb[1] < range[0] - epsilon<f32> || bb[0] > bb[1] + epsilon<f32> || best.pos[3] < bb[0]) continue;

                if (bnode->num_prims == 0) {
                    if (ld[bnode->axis] < 0.f) {
                        bstack[btop++] = bidx + 1;
                        bstack[btop++] = bnode->right;
                    } else {
                        bstack[btop++] = bnode->right;
                        bstack[btop++] = bidx + 1;
                    }
                    continue;
                }

                for (auto j = bnode->prim; j < bnode->prim + u32(bnode->num_prims); ++j) {
                    auto prim_idx = bd->prims[j];
                    auto pos = inst.intersect ? inst.intersect(lray, prim_idx, inst.data) : (*bd)(lray, prim_idx);
                    if (!(pos[3] >= range[0] && pos[3] < best.pos[3])) continue;
                    best = {.instance = inst_idx, .primitive = prim_idx, .pos = pos};
                    if (any_hit) return best;
                }
            }
        }
    }

    if (best.instance == maxv<u32>) return {};
    return best;
}

struct accelenc::contents final {
    recorder* r;
};

accelenc::accelenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

accelenc::~accelenc() noexcept = default;

auto blas::data::build() noexcept -> void {
    if (!boxes.empty()) {
        auto [o, n] = core::build(boxes);
        prims = std::move(o);
        nodes = std::move(n);
        return;
    }

    auto num_prims = indices.size() / 3;
    auto tri_boxes = std::vector<Bounding_Box>(num_prims);
    for (auto i = 0uz; i < num_prims; ++i) {
        auto& v0 = vertices[indices[i * 3 + 0]];
        auto& v1 = vertices[indices[i * 3 + 1]];
        auto& v2 = vertices[indices[i * 3 + 2]];
        tri_boxes[i] = {min(v0, v1, v2), max(v0, v1, v2)};
    }
    auto [o, n] = core::build(tri_boxes);
    prims = std::move(o);
    nodes = std::move(n);
}

auto tlas::data::build() noexcept -> void {
    auto boxes = std::vector<Bounding_Box>(instances.size());
    auto masks = std::vector<u8>(instances.size(), 0u);
    for (auto i = 0uz; i < instances.size(); ++i) {
        auto& inst = instances[i];
        if (inst.geometry.idx == maxv<u32>) continue;
        auto* bd = context::instance().impl->blas_pool[inst.geometry.idx].get();
        if (!bd || bd->nodes.empty()) continue;
        boxes[i] = align(inst.transform, bd->nodes[0].bbox);
        masks[i] = inst.mask;
    }
    auto [o, n] = core::build(boxes, masks);
    order = std::move(o);
    nodes = std::move(n);
}

auto accelenc::build(blas target) noexcept -> void {
    impl->r->impl->commands.emplace_back([target]() noexcept {
        if (target.idx == maxv<u32>) return;
        auto* bd = context::instance().impl->blas_pool[target.idx].get();
        if (bd) bd->build();
    });
}

auto accelenc::build(tlas target) noexcept -> void {
    impl->r->impl->commands.emplace_back([target]() noexcept {
        if (target.idx == maxv<u32>) return;
        auto* td = context::instance().impl->tlas_pool[target.idx].get();
        if (td) td->build();
    });
}

}
