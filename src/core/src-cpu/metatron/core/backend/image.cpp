#include <metatron/core/infra/image.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/backend/ordinary.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <array>
#include <bit>
#include <type_traits>

namespace mttr::core {

namespace {

auto extent(img::data const& data, usize mip) noexcept -> uzv3 {
    auto w = max(1uz, data.extent[0] >> mip);
    auto h = max(1uz, data.extent[1] >> mip);
    auto d = data.dims == 3 ? max(1uz, data.extent[2] >> mip) : 1uz;
    return {w, h, d};
}

auto fetch(img::data const& data, usize mip, usize x, usize y, usize z) noexcept -> fv4 {
    auto v = fv4{};
    data.load(data, {u32(x), u32(y), u32(z), u32(mip)}, (void*)&v);
    return v;
}

auto sample(img::data const& data, usize mip, fv2 uv) noexcept -> fv4 {
    auto e = extent(data, mip);
    auto fx = uv[0] * f32(e[0]) - 0.5f;
    auto fy = uv[1] * f32(e[1]) - 0.5f;
    auto x0 = i64(floor(fx));
    auto y0 = i64(floor(fy));
    auto tx = fx - f32(x0);
    auto ty = fy - f32(y0);

    auto wx0 = usize(pmod(x0, i64(e[0])));
    auto wx1 = usize(pmod(x0 + 1, i64(e[0])));
    auto wy0 = usize(pmod(y0, i64(e[1])));
    auto wy1 = usize(pmod(y0 + 1, i64(e[1])));

    auto c00 = fetch(data, mip, wx0, wy0, 0);
    auto c10 = fetch(data, mip, wx1, wy0, 0);
    auto c01 = fetch(data, mip, wx0, wy1, 0);
    auto c11 = fetch(data, mip, wx1, wy1, 0);
    return lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), ty);
}

auto sample(img::data const& data, usize mip, fv3 uvw) noexcept -> fv4 {
    auto e = extent(data, mip);
    auto fx = uvw[0] * f32(e[0]) - 0.5f;
    auto fy = uvw[1] * f32(e[1]) - 0.5f;
    auto fz = uvw[2] * f32(e[2]) - 0.5f;
    auto x0 = i64(floor(fx));
    auto y0 = i64(floor(fy));
    auto z0 = i64(floor(fz));
    auto tx = fx - f32(x0);
    auto ty = fy - f32(y0);
    auto tz = fz - f32(z0);

    auto wx0 = usize(pmod(x0, i64(e[0])));
    auto wx1 = usize(pmod(x0 + 1, i64(e[0])));
    auto wy0 = usize(pmod(y0, i64(e[1])));
    auto wy1 = usize(pmod(y0 + 1, i64(e[1])));
    auto wz0 = usize(pmod(z0, i64(e[2])));
    auto wz1 = usize(pmod(z0 + 1, i64(e[2])));

    auto c000 = fetch(data, mip, wx0, wy0, wz0);
    auto c100 = fetch(data, mip, wx1, wy0, wz0);
    auto c010 = fetch(data, mip, wx0, wy1, wz0);
    auto c110 = fetch(data, mip, wx1, wy1, wz0);
    auto c001 = fetch(data, mip, wx0, wy0, wz1);
    auto c101 = fetch(data, mip, wx1, wy0, wz1);
    auto c011 = fetch(data, mip, wx0, wy1, wz1);
    auto c111 = fetch(data, mip, wx1, wy1, wz1);

    auto c0 = lerp(lerp(c000, c100, tx), lerp(c010, c110, tx), ty);
    auto c1 = lerp(lerp(c001, c101, tx), lerp(c011, c111, tx), ty);
    return lerp(c0, c1, tz);
}

auto sample(img::data const& data, fv2 uv, fv4 duvdxy) noexcept -> fv4 {
    if (data.mips.empty()) return {};

    auto width = data.extent[0];
    auto height = data.extent[1];
    auto size = fv2{f32(width), f32(height)};
    auto dst0 = fv2{duvdxy[0], duvdxy[1]};
    auto dst1 = fv2{duvdxy[2], duvdxy[3]};
    auto l0 = length(dst0 * size);
    auto l1 = length(dst1 * size);
    auto sl = min(l0, l1);
    auto ll = max(l0, l1);

    if (ll == 0.f) {
        auto p = iv2{round(uv * size - 0.5f)};
        auto x = usize(pmod(p[0], i32(width)));
        auto y = usize(pmod(p[1], i32(height)));
        return fetch(data, 0, x, y, 0);
    }

    auto constexpr anisotropy = 16.f;
    if (sl * anisotropy < ll) {
        if (sl > 0.f) {
            auto s = ll / (sl * anisotropy);
            if (l0 < l1) dst0 *= s;
            else dst1 *= s;
        }
        sl = ll / anisotropy;
    }

    auto lodm = f32(data.mips.size() - 1);
    auto lod = clamp(log2(sl), 0.f, lodm);

    auto constexpr ewa_lut = std::to_array({
        0.864664733f,
        0.849040031f,
        0.83365953f,
        0.818519294f,
        0.80361563f,
        0.788944781f,
        0.774503231f,
        0.760287285f,
        0.746293485f,
        0.732518315f,
        0.718958378f,
        0.705610275f,
        0.692470789f,
        0.679536581f,
        0.666804492f,
        0.654271305f,
        0.641933978f,
        0.629789352f,
        0.617834508f,
        0.606066525f,
        0.594482362f,
        0.583079159f,
        0.571854174f,
        0.560804546f,
        0.549927592f,
        0.539220572f,
        0.528680861f,
        0.518305838f,
        0.50809288f,
        0.498039544f,
        0.488143265f,
        0.478401601f,
        0.468812168f,
        0.45937258f,
        0.450080454f,
        0.440933526f,
        0.431929469f,
        0.423066139f,
        0.414341331f,
        0.405752778f,
        0.397298455f,
        0.388976216f,
        0.380784035f,
        0.372719884f,
        0.364781618f,
        0.356967449f,
        0.34927541f,
        0.341703475f,
        0.334249914f,
        0.32691282f,
        0.319690347f,
        0.312580705f,
        0.305582166f,
        0.298692942f,
        0.291911423f,
        0.285235822f,
        0.278664529f,
        0.272195935f,
        0.265828371f,
        0.259560347f,
        0.253390193f,
        0.247316495f,
        0.241337672f,
        0.235452279f,
        0.229658857f,
        0.223955944f,
        0.21834214f,
        0.212816045f,
        0.207376286f,
        0.202021524f,
        0.196750447f,
        0.191561714f,
        0.186454013f,
        0.181426153f,
        0.176476851f,
        0.171604887f,
        0.166809067f,
        0.162088141f,
        0.157441005f,
        0.152866468f,
        0.148363426f,
        0.143930718f,
        0.139567271f,
        0.135272011f,
        0.131043866f,
        0.126881793f,
        0.122784719f,
        0.11875169f,
        0.114781633f,
        0.11087364f,
        0.107026696f,
        0.103239879f,
        0.0995122194f,
        0.0958427936f,
        0.0922307223f,
        0.0886750817f,
        0.0851749927f,
        0.0817295909f,
        0.0783380121f,
        0.0749994367f,
        0.0717130303f,
        0.0684779733f,
        0.0652934611f,
        0.0621587038f,
        0.0590728968f,
        0.0560353249f,
        0.0530452281f,
        0.0501018465f,
        0.0472044498f,
        0.0443523228f,
        0.0415447652f,
        0.0387810767f,
        0.0360605568f,
        0.0333825648f,
        0.0307464004f,
        0.0281514227f,
        0.0255970061f,
        0.0230824798f,
        0.0206072628f,
        0.0181707144f,
        0.0157722086f,
        0.013411209f,
        0.0110870898f,
        0.0087992847f,
        0.0065472275f,
        0.00433036685f,
        0.0021481365f,
        0.f,
    });

    auto filter = [&](i32 level) -> fv4 {
        auto e = extent(data, usize(level));
        auto w = e[0];
        auto h = e[1];
        auto st = uv * fv2{f32(w), f32(h)} - 0.5f;
        auto ds0 = dst0[0] * f32(w);
        auto dt0 = dst0[1] * f32(h);
        auto ds1 = dst1[0] * f32(w);
        auto dt1 = dst1[1] * f32(h);

        auto A = dt0 * dt0 + dt1 * dt1 + 1.f;
        auto B = -2.f * (ds0 * dt0 + ds1 * dt1);
        auto C = ds0 * ds0 + ds1 * ds1 + 1.f;
        auto F = A * C - B * B / 4.f;
        A = guarded_div(A, F);
        B = guarded_div(B, F);
        C = guarded_div(C, F);

        auto det = -B * B + 4.f * A * C;
        auto u_tan = 2.f * guarded_div(pow<1, 2, true>(det * C), det);
        auto v_tan = 2.f * guarded_div(pow<1, 2, true>(det * A), det);
        auto u_range = iv2{i32(ceil(st[0] - u_tan)), i32(floor(st[0] + u_tan))};
        auto v_range = iv2{i32(ceil(st[1] - v_tan)), i32(floor(st[1] + v_tan))};

        auto sum_t = fv4{0.f};
        auto sum_w = 0.f;
        for (auto j = v_range[0]; j <= v_range[1]; ++j) {
            auto td = f32(j) - st[1];
            for (auto i = u_range[0]; i <= u_range[1]; ++i) {
                auto sd = f32(i) - st[0];
                auto r2 = A * sd * sd + B * sd * td + C * td * td;
                if (r2 >= 1.f) continue;

                auto lut_idx = min<usize>(usize(max(0.f, r2) * f32(ewa_lut.size())), ewa_lut.size() - 1);
                auto weight = ewa_lut[lut_idx];
                auto wi = usize(pmod(i, i32(w)));
                auto wj = usize(pmod(j, i32(h)));
                sum_t += weight * fetch(data, usize(level), wi, wj, 0);
                sum_w += weight;
            }
        }
        if (sum_w == 0.f) {
            auto wi = usize(pmod(i32(round(st[0])), i32(w)));
            auto wj = usize(pmod(i32(round(st[1])), i32(h)));
            return fetch(data, usize(level), wi, wj, 0);
        }
        return sum_t / sum_w;
    };

    if (lod >= lodm) return filter(i32(lodm));
    auto lodi = i32(lod);
    return lerp(filter(lodi), filter(lodi + 1), lod - f32(lodi));
}

}

namespace img {

auto support(VkFormat fmt) noexcept -> bool {
    switch (fmt) {
    case VK_FORMAT_R8_UNORM:
    case VK_FORMAT_R8_SNORM:
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8_SINT:
    case VK_FORMAT_R8_SRGB:
    case VK_FORMAT_R8G8_UNORM:
    case VK_FORMAT_R8G8_SNORM:
    case VK_FORMAT_R8G8_UINT:
    case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R8G8_SRGB:
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SNORM:
    case VK_FORMAT_R8G8B8A8_UINT:
    case VK_FORMAT_R8G8B8A8_SINT:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_R16_UNORM:
    case VK_FORMAT_R16_SNORM:
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16_SFLOAT:
    case VK_FORMAT_R16G16_UNORM:
    case VK_FORMAT_R16G16_SNORM:
    case VK_FORMAT_R16G16_UINT:
    case VK_FORMAT_R16G16_SINT:
    case VK_FORMAT_R16G16_SFLOAT:
    case VK_FORMAT_R16G16B16A16_UNORM:
    case VK_FORMAT_R16G16B16A16_SNORM:
    case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R16G16B16A16_SINT:
    case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R32_UINT:
    case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R32_SFLOAT:
    case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32_SFLOAT:
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_R32G32B32A32_SFLOAT:
    case VK_FORMAT_R5G6B5_UNORM_PACK16:
    case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
    case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
    case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32:
        return true;
    default:
        return false;
    }
}

auto data::size(i32 mip) const noexcept -> uv3 {
    auto e = mip < 0 ? uzv3{extent[0], extent[1], extent[2]} : core::extent(*this, usize(mip));
    if (dims == 2) return {u32(e[0]), u32(e[1]), u32(extent[3])};
    return uv3{e};
}

auto data::sample(fv2 uv, fv4 duvdxy) const noexcept -> fv4 {
    return core::sample(*this, uv, duvdxy);
}

auto data::sample(fv3 uvw, usize d) const noexcept -> fv4 {
    if (mips.empty()) return {};
    if (d == 2) return core::sample(*this, 0, fv2{uvw[0], uvw[1]});
    return core::sample(*this, 0, uvw);
}

auto at(handle idx) noexcept -> data* {
    return context::instance().impl->image_pool[u32(idx.sampled)];
}

auto destroy(handle& idx) noexcept -> void {
    if (!idx) return;
    auto id = u32(idx.sampled);
    context::instance().impl->image_pool.destroy(id);
    idx = {};
}

auto update(handle& idx, VkFormat fmt, uv3 size, usize dims, u32 elem) noexcept -> void {
    auto setup = [&]<typename S, ordinary::enc E>() {
        auto constexpr expected = E == ordinary::enc::si ? 1u : (E == ordinary::enc::ui ? 2u : 0u);
        if (elem != expected) abort("incompatible cpu image element type for format {}", u32(fmt));
        using R = std::conditional_t<expected == 1u, iv4, std::conditional_t<expected == 2u, uv4, fv4>>;
        auto d = std::make_unique<data>();
        auto w = max(1u, size[0]);
        auto h = max(1u, size[1]);
        auto dp = dims == 3 ? max(1u, size[2]) : 1u;
        auto n = dims == 2 ? (size[2] == 0 ? u32(std::bit_width(max(w, h))) : size[2]) : 1u;
        d->extent = {w, h, dp, n};
        d->dims = dims;
        d->mips.resize(n);
        for (auto m = 0u; m < n; ++m) {
            auto mw = max(1uz, usize(w) >> m);
            auto mh = max(1uz, usize(h) >> m);
            auto md = dims == 3 ? max(1uz, usize(dp) >> m) : 1uz;
            d->mips[m].resize(mw * mh * md * S::bytes);
        }
        d->load = &ordinary::load<S, E, R>;
        d->store = &ordinary::store<S, E, R>;
        auto id = idx ? u32(idx.sampled) : maxv<u32>;
        context::instance().impl->image_pool.update(id, std::move(d));
        if (id >= maxv<u16>) abort("cpu image capacity exceeded");
        idx = {u16(id), u16(id)};
    };

    using ordinary::enc;
    using ordinary::layout;
    switch (fmt) {
    case VK_FORMAT_R8_UNORM:
        setup.template operator()<layout<8>, enc::un>();
        break;
    case VK_FORMAT_R8_SNORM:
        setup.template operator()<layout<8>, enc::sn>();
        break;
    case VK_FORMAT_R8_UINT:
        setup.template operator()<layout<8>, enc::ui>();
        break;
    case VK_FORMAT_R8_SINT:
        setup.template operator()<layout<8>, enc::si>();
        break;
    case VK_FORMAT_R8_SRGB:
        setup.template operator()<layout<8>, enc::srgb>();
        break;
    case VK_FORMAT_R8G8_UNORM:
        setup.template operator()<layout<8, 8>, enc::un>();
        break;
    case VK_FORMAT_R8G8_SNORM:
        setup.template operator()<layout<8, 8>, enc::sn>();
        break;
    case VK_FORMAT_R8G8_UINT:
        setup.template operator()<layout<8, 8>, enc::ui>();
        break;
    case VK_FORMAT_R8G8_SINT:
        setup.template operator()<layout<8, 8>, enc::si>();
        break;
    case VK_FORMAT_R8G8_SRGB:
        setup.template operator()<layout<8, 8>, enc::srgb>();
        break;
    case VK_FORMAT_R8G8B8A8_UNORM:
        setup.template operator()<layout<8, 8, 8, 8>, enc::un>();
        break;
    case VK_FORMAT_R8G8B8A8_SNORM:
        setup.template operator()<layout<8, 8, 8, 8>, enc::sn>();
        break;
    case VK_FORMAT_R8G8B8A8_UINT:
        setup.template operator()<layout<8, 8, 8, 8>, enc::ui>();
        break;
    case VK_FORMAT_R8G8B8A8_SINT:
        setup.template operator()<layout<8, 8, 8, 8>, enc::si>();
        break;
    case VK_FORMAT_R8G8B8A8_SRGB:
        setup.template operator()<layout<8, 8, 8, 8>, enc::srgb>();
        break;
    case VK_FORMAT_R16_UNORM:
        setup.template operator()<layout<16>, enc::un>();
        break;
    case VK_FORMAT_R16_SNORM:
        setup.template operator()<layout<16>, enc::sn>();
        break;
    case VK_FORMAT_R16_UINT:
        setup.template operator()<layout<16>, enc::ui>();
        break;
    case VK_FORMAT_R16_SINT:
        setup.template operator()<layout<16>, enc::si>();
        break;
    case VK_FORMAT_R16_SFLOAT:
        setup.template operator()<layout<16>, enc::sf>();
        break;
    case VK_FORMAT_R16G16_UNORM:
        setup.template operator()<layout<16, 16>, enc::un>();
        break;
    case VK_FORMAT_R16G16_SNORM:
        setup.template operator()<layout<16, 16>, enc::sn>();
        break;
    case VK_FORMAT_R16G16_UINT:
        setup.template operator()<layout<16, 16>, enc::ui>();
        break;
    case VK_FORMAT_R16G16_SINT:
        setup.template operator()<layout<16, 16>, enc::si>();
        break;
    case VK_FORMAT_R16G16_SFLOAT:
        setup.template operator()<layout<16, 16>, enc::sf>();
        break;
    case VK_FORMAT_R16G16B16A16_UNORM:
        setup.template operator()<layout<16, 16, 16, 16>, enc::un>();
        break;
    case VK_FORMAT_R16G16B16A16_SNORM:
        setup.template operator()<layout<16, 16, 16, 16>, enc::sn>();
        break;
    case VK_FORMAT_R16G16B16A16_UINT:
        setup.template operator()<layout<16, 16, 16, 16>, enc::ui>();
        break;
    case VK_FORMAT_R16G16B16A16_SINT:
        setup.template operator()<layout<16, 16, 16, 16>, enc::si>();
        break;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        setup.template operator()<layout<16, 16, 16, 16>, enc::sf>();
        break;
    case VK_FORMAT_R32_UINT:
        setup.template operator()<layout<32>, enc::ui>();
        break;
    case VK_FORMAT_R32_SINT:
        setup.template operator()<layout<32>, enc::si>();
        break;
    case VK_FORMAT_R32_SFLOAT:
        setup.template operator()<layout<32>, enc::sf>();
        break;
    case VK_FORMAT_R32G32_UINT:
        setup.template operator()<layout<32, 32>, enc::ui>();
        break;
    case VK_FORMAT_R32G32_SINT:
        setup.template operator()<layout<32, 32>, enc::si>();
        break;
    case VK_FORMAT_R32G32_SFLOAT:
        setup.template operator()<layout<32, 32>, enc::sf>();
        break;
    case VK_FORMAT_R32G32B32A32_UINT:
        setup.template operator()<layout<32, 32, 32, 32>, enc::ui>();
        break;
    case VK_FORMAT_R32G32B32A32_SINT:
        setup.template operator()<layout<32, 32, 32, 32>, enc::si>();
        break;
    case VK_FORMAT_R32G32B32A32_SFLOAT:
        setup.template operator()<layout<32, 32, 32, 32>, enc::sf>();
        break;
    case VK_FORMAT_R5G6B5_UNORM_PACK16:
        setup.template operator()<layout<5, 6, 5>, enc::un>();
        break;
    case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
        setup.template operator()<layout<4, 4, 4, 4>, enc::un>();
        break;
    case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
        setup.template operator()<layout<5, 5, 5, 1>, enc::un>();
        break;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        setup.template operator()<layout<10, 10, 10, 2>, enc::un>();
        break;
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        setup.template operator()<layout<10, 10, 10, 2>, enc::ui>();
        break;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        setup.template operator()<layout<11, 11, 10>, enc::uf>();
        break;
    case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32:
        setup.template operator()<layout<9, 9, 9, 5>, enc::uf>();
        break;
    default:
        abort("unsupported cpu image format: {}", u32(fmt));
    }
}

}

}
