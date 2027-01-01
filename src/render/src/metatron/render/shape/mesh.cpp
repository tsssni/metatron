#include <metatron/render/shape/mesh.hpp>
#include <metatron/render/texture/image.hpp>
#include <metatron/core/distribution/linear.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/math/sphere.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <zstd.h>
#include <cstring>
#include <fstream>
#include <vector>

namespace mttr::render {

namespace {

[[mttr::anyhit]] auto intersect(core::Ray const& r, u32 prim, fv2 const& bary, void const* data) noexcept -> bool {
    auto* mesh = (Mesh const*)data;
    auto idx = mesh->indices[prim];
    auto uv = core::blerp<fv2>(
        {mesh->uvs[idx[0]], mesh->uvs[idx[1]], mesh->uvs[idx[2]]},
        fv3{1.f - bary[0] - bary[1], bary[0], bary[1]}
    );
    return mesh->opacity[fv3{uv, 0.f}][0] >= 0.5f;
}

auto decompress(std::string_view path) noexcept -> std::vector<char> {
    auto file = core::filesystem::find(path);
    auto in = std::ifstream{file, std::ios::binary | std::ios::ate};
    if (!in) core::abort("mesh error: cannot open {}", path);

    auto raw_size = usize(in.tellg());
    in.seekg(0);
    auto raw = std::vector<char>(raw_size);
    in.read(raw.data(), i64(raw_size));

    auto frame_size = ZSTD_getFrameContentSize(raw.data(), raw.size());
    if (frame_size == ZSTD_CONTENTSIZE_ERROR) return raw;
    if (frame_size == ZSTD_CONTENTSIZE_UNKNOWN) core::abort("mesh error: unknown zstd content size in {}", path);

    auto data = std::vector<char>(frame_size);
    auto res = ZSTD_decompress(data.data(), data.size(), raw.data(), raw.size());
    if (ZSTD_isError(res)) core::abort("mesh error: zstd decompress failed for {}: {}", path, ZSTD_getErrorName(res));
    return data;
}

}

Mesh::Mesh(Descriptor const& d, core::recorder& recorder) noexcept {
    auto data = decompress(d.path);

    auto offset = 0uz;
    auto read = [&]<typename T>(T* dst, usize n) {
        auto bytes = n * sizeof(T);
        std::memcpy(dst, data.data() + offset, bytes);
        offset += bytes;
    };
    auto load = [&]<typename T>(buf<T>& target, usize n) {
        target = std::span{(T*)(data.data() + offset), n};
        offset += n * sizeof(T);
    };
    auto span = [&]<typename T>(core::span<buf<T>>& target, usize n) {
        load(target.buffer, n);
        target.size = n;
    };

    auto nverts = u64{};
    auto nfaces = u64{};
    read(&nverts, 1);
    read(&nfaces, 1);

    span(indices, nfaces);
    span(vertices, nverts);
    load(normals, nverts);
    load(uvs, nverts);
    load(dpdu, nfaces);
    load(dpdv, nfaces);
    load(dndu, nfaces);
    load(dndv, nfaces);

    if (!d.opacity.empty()) opacity = Image_Vector_Texture{{d.opacity}, recorder}.texture;
    if (!d.micromap.empty() && core::omm::support()) {
        auto blob = decompress(d.micromap);
        std::memcpy(&micromap.header, blob.data(), sizeof(micromap.header));
        micromap.data = buf<byte>{
            std::span{(byte*)(blob.data() + sizeof(micromap.header)), blob.size() - sizeof(micromap.header)},
            std::align_val_t{core::omm::alignment},
        };
    }
}

auto Mesh::size() const noexcept -> usize {
    return indices.size;
}

auto Mesh::area(core::Transform const& t, usize idx) const noexcept -> f32 {
    auto prim = indices[idx];
    auto v0 = fv3{core::expand(vertices[prim[0]], 1.f) | t};
    auto v1 = fv3{core::expand(vertices[prim[1]], 1.f) | t};
    auto v2 = fv3{core::expand(vertices[prim[2]], 1.f) | t};
    return 0.5f * core::length(core::cross(v1 - v0, v2 - v0));
}

auto Mesh::bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box {
    auto prim = indices[idx];
    auto v = core::vector<fv4, 3>{
        core::expand(vertices[prim[0]], 1.f) | t,
        core::expand(vertices[prim[1]], 1.f) | t,
        core::expand(vertices[prim[2]], 1.f) | t
    };
    auto p_min = core::min(v[0], v[1], v[2]);
    auto p_max = core::max(v[0], v[1], v[2]);
    return {p_min, p_max};
}

auto Mesh::normal_cone(core::Transform const& t, usize idx) const noexcept -> core::Cone {
    auto prim = indices[idx];
    auto v0 = fv3{core::expand(vertices[prim[0]], 1.f) | t};
    auto v1 = fv3{core::expand(vertices[prim[1]], 1.f) | t};
    auto v2 = fv3{core::expand(vertices[prim[2]], 1.f) | t};
    auto gn = core::normalize<true>(core::cross(v1 - v0, v2 - v0));
    if (gn == fv3{0.f}) return {{0.f, 1.f, 0.f}, -1.f};
    return {gn, 1.f};
}

auto Mesh::uv_bounds(usize idx) const noexcept -> std::tuple<fv2, fv4> {
    auto prim = indices[idx];
    auto uv0 = uvs[prim[0]];
    auto uv1 = uvs[prim[1]];
    auto uv2 = uvs[prim[2]];
    auto uv_min = core::min(uv0, core::min(uv1, uv2));
    auto uv_max = core::max(uv0, core::max(uv1, uv2));
    auto c = 0.5f * (uv_min + uv_max);
    auto d = uv_max - uv_min;
    return {c, {d[0], 0.f, 0.f, d[1]}};
}

auto Mesh::operator()(core::Ray const& r, f32 t, usize idx) const noexcept -> std::tuple<fv3, fv3> {
    auto prim = indices[idx];
    auto v0 = vertices[prim[0]];
    auto v1 = vertices[prim[1]];
    auto v2 = vertices[prim[2]];
    auto gn = core::normalize<true>(core::cross(v1 - v0, v2 - v0));
    return {r.o + t * r.d, gn};
}

auto Mesh::operator()(core::Ray const& r, fv2 const& uv_bary, f32 t, usize idx) const noexcept -> Shape_Interaction {
    auto bary = fv3{1.f - uv_bary[0] - uv_bary[1], uv_bary[0], uv_bary[1]};
    auto prim = indices[idx];
    auto v0 = vertices[prim[0]];
    auto v1 = vertices[prim[1]];
    auto v2 = vertices[prim[2]];
    auto p = core::blerp<fv3>({v0, v1, v2}, bary);
    auto n = core::normalize<true>(blerp(normals.ptr, bary, idx));
    auto gn = core::normalize<true>(core::cross(v1 - v0, v2 - v0));
    if (n == fv3{0.f}) n = gn;
    auto tn = core::normalize<true>(core::gram_schmidt(dpdu[idx], n));
    if (tn == fv3{0.f}) tn = core::orthogonalize(n)[0];
    auto bn = core::cross(tn, n);
    auto uv = blerp(uvs.ptr, bary, idx);
    return {p, n, gn, tn, bn, uv, dpdu[idx], dpdv[idx], dndu[idx], dndv[idx]};
}

auto Mesh::sample(core::Ray_Context const& ctx, fv2 const& u, usize idx) const noexcept -> std::tuple<fv3, fv2, f32> {
    auto prim = indices[idx];
    auto v = core::vector<fv3, 3>{
        vertices[prim[0]],
        vertices[prim[1]],
        vertices[prim[2]],
    };
    auto gn = core::normalize<true>(core::cross(v[1] - v[0], v[2] - v[0]));
    if (gn == fv3{0.f} || core::dot(ctx.r.o - v[0], gn) <= core::epsilon<f32>) return {};

    auto validate_vector = [](fv3 const& v) -> bool {
        return core::dot(v, v) < core::epsilon<f32>;
    };

    auto a = core::normalize<true>(v[0] - ctx.r.o);
    auto b = core::normalize<true>(v[1] - ctx.r.o);
    auto c = core::normalize<true>(v[2] - ctx.r.o);
    if (validate_vector(a) || validate_vector(b) || validate_vector(c)) return {};

    auto n_ab = core::normalize<true>(core::cross(b, a));
    auto n_bc = core::normalize<true>(core::cross(c, b));
    auto n_ca = core::normalize<true>(core::cross(a, c));
    if (validate_vector(n_ab) || validate_vector(n_bc) || validate_vector(n_ca)) return {};

    auto alpha = core::angle(n_ab, -n_ca);
    auto beta = core::angle(n_bc, -n_ab);
    auto gamma = core::angle(n_ca, -n_bc);

    auto A = alpha + beta + gamma - core::pi;
    if (A <= 0.f) return {};
    auto pdf = core::guarded_div(1.f, A);
    auto u_w = u;
    if (ctx.n != fv3{0.f}) {
        auto wa = core::max(0.01f, core::abs(core::dot(ctx.n, a)));
        auto wb = core::max(0.01f, core::abs(core::dot(ctx.n, b)));
        auto wc = core::max(0.01f, core::abs(core::dot(ctx.n, c)));
        auto distr = core::Bilinear_Distribution{wb, wa, wb, wc};
        u_w = distr.sample(u_w);
        pdf *= distr.pdf(u_w);
    }

    auto A_pi = alpha + beta + gamma;
    auto A_1_pi = core::lerp(core::pi, A_pi, u_w[0]);

    auto phi = A_1_pi - alpha;
    auto cos_a = core::cos(alpha);
    auto sin_a = core::sin(alpha);
    auto cos_p = core::cos(phi);
    auto sin_p = core::sin(phi);

    auto k_1 = cos_p + cos_a;
    auto k_2 = sin_p - sin_a * dot(a, b);
    auto den = (k_2 * sin_p + k_1 * cos_p) * sin_a;
    auto cos_ac1 = den != 0.f ? core::clamp((k_2 + (k_2 * cos_p - k_1 * sin_p) * cos_a) / den, -1.f, 1.f) : 1.f;
    auto sin_ac1 = core::pow<1, 2, true>(1.f - cos_ac1 * cos_ac1);
    auto c_1 = cos_ac1 * a + sin_ac1 * core::normalize<true>(core::gram_schmidt(c, a));

    auto cos_bc1 = core::dot(b, c_1);
    auto cos_bc2 = 1.f - u_w[1] * (1.f - cos_bc1);
    auto sin_bc2 = core::pow<1, 2, true>(1.f - cos_bc2 * cos_bc2);
    auto d = cos_bc2 * b + sin_bc2 * core::normalize<true>(core::gram_schmidt(c_1, b));

    if (core::dot(d, gn) >= -core::epsilon<f32>) return {};
    auto [t, b_1, b_2] = core::cramer(fm33{-d, v[1] - v[0], v[2] - v[0]}, ctx.r.o - v[0]);
    if (t <= core::epsilon<f32>) return {};
    b_1 = core::clamp(b_1, 0.f, 1.f);
    b_2 = core::clamp(b_2, 0.f, 1.f);
    if (b_1 + b_2 > 1.f) {
        auto s = b_1 + b_2;
        b_1 /= s;
        b_2 /= s;
    }
    auto bary = fv3{1.f - b_1 - b_2, b_1, b_2};
    auto p = core::blerp<fv3>(v, bary);
    auto uv = blerp(uvs.ptr, bary, idx);
    return {p, uv, pdf};
}

auto Mesh::pdf(core::Ray const& r, fv3 const& np, usize idx) const noexcept -> f32 {
    auto prim = indices[idx];
    auto a = core::normalize<true>(vertices[prim[0]] - r.o);
    auto b = core::normalize<true>(vertices[prim[1]] - r.o);
    auto c = core::normalize<true>(vertices[prim[2]] - r.o);
    if (a == fv3{0.f} || b == fv3{0.f} || c == fv3{0.f}) return 0.f;

    auto n_ab = core::normalize<true>(core::cross(b, a));
    auto n_bc = core::normalize<true>(core::cross(c, b));
    auto n_ca = core::normalize<true>(core::cross(a, c));
    if (n_ab == fv3{0.f} || n_bc == fv3{0.f} || n_ca == fv3{0.f}) return 0.f;

    auto alpha = core::angle(n_ab, -n_ca);
    auto beta = core::angle(n_bc, -n_ab);
    auto gamma = core::angle(n_ca, -n_bc);

    auto A = alpha + beta + gamma - core::pi;
    if (A <= 0.f) return 0.f;
    auto pdf = core::guarded_div(1.f, A);
    if (np != fv3{0.f}) {
        auto c_2 = core::normalize(r.d);
        auto c_1 = core::normalize<true>(core::cross(core::cross(b, c_2), core::cross(c, a)));
        if (core::dot(c_1, a + c) < 0.f) c_1 *= -1.f;

        auto u = fv2{};
        u[1] = core::guarded_div(1.f - core::dot(b, c_2), 1.f - core::dot(b, c_1));
        if (core::dot(a, c_1) > 0.99999847691f) {
            u[0] = 0.f;
        } else {
            auto n_bc1 = core::normalize<true>(core::cross(c_1, b));
            auto n_c1a = core::normalize<true>(core::cross(a, c_1));
            if (n_bc1 == fv3{0.f} || n_c1a == fv3{0.f}) {
                u[0] = 0.5f;
            } else {
                auto A_1 = alpha + core::angle(n_bc1, -n_ab) + core::angle(n_c1a, -n_bc1) - core::pi;
                u[0] = core::guarded_div(A_1, A);
            }
        }
        u = core::saturate(u);
        auto wa = core::max(0.01f, core::abs(core::dot(np, a)));
        auto wb = core::max(0.01f, core::abs(core::dot(np, b)));
        auto wc = core::max(0.01f, core::abs(core::dot(np, c)));
        pdf *= core::Bilinear_Distribution{wb, wa, wb, wc}.pdf(u);
    }
    return pdf;
}

auto Mesh::intersect() const noexcept -> uptr {
    return opacity ? core::intersect<render::intersect>() : 0;
}

}
