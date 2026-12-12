#include <metatron/render/shape/mesh.hpp>
#include <metatron/core/distribution/linear.hpp>
#include <metatron/core/math/cmath.hpp>
#include <metatron/core/math/sphere.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <fstream>
#include <string>

namespace mtt::render {

Mesh::Mesh(Descriptor const& d) noexcept {
    auto file = core::filesystem::find(d.path);
    auto in = std::ifstream{file, std::ios::binary};
    if (!in) core::abort("ply error: cannot open {}", d.path);

    auto nverts = 0uz;
    auto nfaces = 0uz;
    auto line = std::string{};
    while (std::getline(in, line)) {
        if (line.starts_with("element position ")) nverts = std::stoull(line.substr(17));
        else if (line.starts_with("element index ")) nfaces = std::stoull(line.substr(14));
        else if (line == "end_header") break;
    }

    auto read = [&]<typename T>(buf<T>& target, usize n) {
        target = n;
        target.map();
        in.read((char*)target.ptr, i64(n * sizeof(T)));
        target.unmap();
    };

    num_prims = nfaces;
    read(vertices, nverts);
    read(normals, nverts);
    read(uvs, nverts);
    read(indices, nfaces);
    read(dpdu, nfaces);
    read(dpdv, nfaces);
    read(dndu, nfaces);
    read(dndv, nfaces);
}

auto Mesh::size() const noexcept -> usize {
    return num_prims;
}

auto Mesh::bounding_box(
    core::Transform const& t, usize idx
) const noexcept -> core::Bounding_Box {
    auto prim = indices[idx];
    auto v = core::vector<fv4, 3>{
        t | core::expand(vertices[prim[0]], 1.f),
        t | core::expand(vertices[prim[1]], 1.f),
        t | core::expand(vertices[prim[2]], 1.f)
    };
    auto p_min = core::min(v[0], v[1], v[2]);
    auto p_max = core::max(v[0], v[1], v[2]);
    return {p_min, p_max};
}

auto Mesh::operator()(
    core::Ray const& r, fv3 const& np,
    fv4 const& pos, usize idx
) const noexcept -> Shape_Interaction {
    auto bary = fv3{1.f - pos[0] - pos[1], pos[0], pos[1]};
    auto t = pos[3];
    auto pdf = this->pdf(r, np, idx);
    auto p = blerp(vertices.ptr, bary, idx);
    auto n = blerp(normals.ptr, bary, idx);
    auto tn = core::gram_schmidt(dpdu[idx], n);
    auto bn = core::cross(tn, n);
    auto uv = blerp(uvs.ptr, bary, idx);

    return {
        p,
        n,
        tn,
        bn,
        uv,
        t,
        pdf,
        dpdu[idx],
        dpdv[idx],
        dndu[idx],
        dndv[idx],
    };
}

auto Mesh::sample(
    core::Ray_Context const& ctx, fv2 const& u, usize idx
) const noexcept -> Shape_Interaction {
    auto prim = indices[idx];
    auto validate_vector = [](fv3 const& v) -> bool {
        return core::dot(v, v) >= core::epsilon<f32>;
    };

    auto a = core::normalize(vertices[prim[0]] - ctx.r.o);
    auto b = core::normalize(vertices[prim[1]] - ctx.r.o);
    auto c = core::normalize(vertices[prim[2]] - ctx.r.o);
    if (false
        || validate_vector(a)
        || validate_vector(b)
        || validate_vector(c)) return {};

    auto n_ab = core::normalize(core::cross(b, a));
    auto n_bc = core::normalize(core::cross(c, b));
    auto n_ca = core::normalize(core::cross(a, c));
    if (false
        || validate_vector(n_ab)
        || validate_vector(n_bc)
        || validate_vector(n_ca)) return {};

    auto alpha = core::angle(n_ab, -n_ca);
    auto beta = core::angle(n_bc, -n_ab);
    auto gamma = core::angle(n_ca, -n_bc);

    auto A_pi = alpha + beta + gamma;
    auto A_1_pi = core::lerp(core::pi, A_pi, u[0]);

    auto phi = A_1_pi - alpha;
    auto cos_a = core::cos(alpha);
    auto sin_a = core::sin(alpha);
    auto cos_p = core::cos(phi);
    auto sin_p = core::sin(phi);

    auto k_1 = cos_p + cos_a;
    auto k_2 = sin_p - sin_a * dot(a, b);
    auto cos_ac1 = core::guarded_div(
        k_2 + (k_2 * cos_p - k_1 * sin_p) * cos_a,
        (k_2 * sin_p + k_1 * cos_p) * sin_a
    );
    auto sin_ac1 = core::pow<1, 2>(1.f - cos_ac1 * cos_ac1);
    auto c_1 = cos_ac1 * a + sin_ac1 * core::normalize(core::gram_schmidt(c, a));

    auto cos_bc1 = core::dot(b, c_1);
    auto cos_bc2 = 1.f - u[1] * (1.f - cos_bc1);
    auto sin_bc2 = core::pow<1, 2>(1.f - cos_bc2 * cos_bc2);
    auto d = cos_bc2 * b + sin_bc2 * core::normalize(core::gram_schmidt(c_1, b));

    auto v = core::vector<fv3, 3>{
        vertices[prim[0]],
        vertices[prim[1]],
        vertices[prim[2]],
    };
    auto [t, b_1, b_2] = core::cramer(
        core::transpose(fm33{-d, v[1] - v[0], v[2] - v[0]}),
        ctx.r.o - v[0]
    );
    b_1 = core::clamp(b_1, 0.f, 1.f);
    b_2 = core::clamp(b_2, 0.f, 1.f);
    if (b_1 + b_2 > 1.f) {
        b_1 /= (b_1 + b_2);
        b_2 /= (b_1 + b_2);
    }
    auto bary = fv3{1.f - b_1 - b_2, b_1, b_2};

    auto pdf = this->pdf({ctx.r.o, d}, ctx.n, idx);
    auto p = ctx.r.o + t * d;
    auto n = blerp(normals.ptr, bary, idx);
    auto tn = core::gram_schmidt(dpdu[idx], n);
    auto bn = core::cross(tn, n);
    auto uv = blerp(uvs.ptr, bary, idx);

    return {
        p,
        n,
        tn,
        bn,
        uv,
        t,
        pdf,
        dpdu[idx],
        dpdv[idx],
        dndu[idx],
        dndv[idx],
    };
}

auto Mesh::pdf(
    core::Ray const& r, fv3 const& np, usize idx
) const noexcept -> f32 {
    auto prim = indices[idx];
    auto a = core::normalize(vertices[prim[0]] - r.o);
    auto b = core::normalize(vertices[prim[1]] - r.o);
    auto c = core::normalize(vertices[prim[2]] - r.o);

    auto n_ab = core::normalize(core::cross(b, a));
    auto n_bc = core::normalize(core::cross(c, b));
    auto n_ca = core::normalize(core::cross(a, c));

    auto alpha = core::angle(n_ab, -n_ca);
    auto beta = core::angle(n_bc, -n_ab);
    auto gamma = core::angle(n_ca, -n_bc);

    auto c_2 = core::normalize(r.d);
    auto c_1 = core::normalize(core::cross(core::cross(b, c_2), core::cross(c, a)));
    if (core::dot(c_1, a + c) < 0.f) c_1 *= -1.f;

    auto u = fv2{};
    auto pdf = 1.f;
    u[1] = core::guarded_div(1.f - core::dot(b, c_2), (1.f - core::dot(b, c_1)));
    pdf = core::guarded_div(pdf, 1.f - core::dot(b, c_1));
    if (core::dot(a, c_1) > 0.99999847691f) { // 0.1 degrees
        u[0] = 0.f;
    } else {
        auto n_bc1 = core::normalize(core::cross(c_1, b));
        auto n_c1a = core::normalize(core::cross(a, c_1));
        auto A = alpha + beta + gamma - core::pi;
        pdf = core::guarded_div(pdf, A);

        if (core::length(n_bc1) < core::epsilon<f32> || core::length(n_c1a) < core::epsilon<f32>) {
            u = {0.5f};
        } else {
            auto A_1 = alpha + core::angle(n_bc1, -n_ab) + core::angle(n_c1a, -n_bc1) - core::pi;
            u[1] = core::guarded_div(A_1, A);
        }
    }

    if (np != fv3{0.f}) {
        auto distr = core::Bilinear_Distribution{
            core::dot(np, b),
            core::dot(np, a),
            core::dot(np, b),
            core::dot(np, c),
        };
        pdf *= distr.pdf(u);
    }
    return pdf;
}

}
