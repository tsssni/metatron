#pragma once
#include <metatron/core/infra/cmath.hpp>
#include <array>
#include <bit>

namespace mttr::core::img::ordinary {

enum struct enc : u8 {
    sf,
    uf,
    un,
    sn,
    ui,
    si,
    srgb,
};

template<u8... bits>
struct layout final {
    using seq = std::integer_sequence<u8, bits...>;
    auto static constexpr channels = bv<sizeof...(bits)>{bits...};
    auto static constexpr bytes = (usize{bits} + ...) / 8;
};

auto inline srgb_lut(u8 x) noexcept -> f32 {
    auto static lut = [] {
        auto t = std::array<f32, 256>{};
        for (auto i = 0uz; i < 256uz; ++i) {
            auto f = f32(i) / 255.f;
            t[i] = f <= 0.04045f ? f / 12.92f : pow((f + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    return lut[x];
}

auto inline srgb_encode(f32 x) noexcept -> u8 {
    auto c = clamp(x, 0.f, 1.f);
    auto s = c <= 0.0031308f ? c * 12.92f : 1.055f * pow(c, 1.f / 2.4f) - 0.055f;
    return u8(round(clamp(s, 0.f, 1.f) * 255.f));
}

auto inline unpack_uf(u32 bits, u32 m) noexcept -> f32 {
    auto exp = bits >> m;
    auto man = bits & ((1u << m) - 1u);
    if (exp == 0u) return f32(man) * std::bit_cast<f32>((127u - 14u - m) << 23);
    if (exp == 31u) return std::bit_cast<f32>(0x7f800000u | (man << (23u - m)));
    return std::bit_cast<f32>(((exp + 112u) << 23) | (man << (23u - m)));
}

template<typename S, enc E, typename R>
auto load(auto const& d, uv4 xyzw, void* out) noexcept -> void {
    auto mip = xyzw[3];
    auto w = max(1uz, d.extent[0] >> mip);
    auto h = max(1uz, d.extent[1] >> mip);
    auto* ptr = d.mips[mip].data() + ((xyzw[2] * h + xyzw[1]) * w + xyzw[0]) * S::bytes;

    if constexpr (std::same_as<R, fv4>) {
        auto v = fv4{0.f, 0.f, 0.f, 1.f};
        auto constexpr nch = S::channels.size();
        auto constexpr bits = S::channels[0];
        if constexpr (bits % 8 == 0 && (nch == 1 || S::channels[1] == bits)) {
            auto constexpr step = bits / 8;
            for (auto c = 0uz; c < nch; ++c) {
                auto* p = ptr + c * step;
                if constexpr (E == enc::sf && bits == 32) v[c] = *(f32 const*)p;
                else if constexpr (E == enc::sf && bits == 16) v[c] = f32(*(f16 const*)p);
                else if constexpr (E == enc::un && bits == 8) v[c] = f32(*(u8 const*)p) / 255.f;
                else if constexpr (E == enc::un && bits == 16) v[c] = f32(*(u16 const*)p) / 65535.f;
                else if constexpr (E == enc::sn && bits == 8) v[c] = max(-1.f, f32(*(i8 const*)p) / 127.f);
                else if constexpr (E == enc::sn && bits == 16) v[c] = max(-1.f, f32(*(i16 const*)p) / 32767.f);
                else if constexpr (E == enc::srgb && bits == 8) v[c] = c < 3 ? srgb_lut(*(u8 const*)p) : f32(*(u8 const*)p) / 255.f;
            }
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 5, 6, 5>>) {
            auto x = *(u16 const*)ptr;
            v[0] = f32(x & 31u) / 31.f;
            v[1] = f32((x >> 5) & 63u) / 63.f;
            v[2] = f32((x >> 11) & 31u) / 31.f;
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 4, 4, 4, 4>>) {
            auto x = *(u16 const*)ptr;
            v[0] = f32(x & 15u) / 15.f;
            v[1] = f32((x >> 4) & 15u) / 15.f;
            v[2] = f32((x >> 8) & 15u) / 15.f;
            v[3] = f32((x >> 12) & 15u) / 15.f;
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 5, 5, 5, 1>>) {
            auto x = *(u16 const*)ptr;
            v[0] = f32(x & 31u) / 31.f;
            v[1] = f32((x >> 5) & 31u) / 31.f;
            v[2] = f32((x >> 10) & 31u) / 31.f;
            v[3] = f32((x >> 15) & 1u);
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 10, 10, 10, 2>>) {
            auto x = *(u32 const*)ptr;
            v[0] = f32(x & 1023u) / 1023.f;
            v[1] = f32((x >> 10) & 1023u) / 1023.f;
            v[2] = f32((x >> 20) & 1023u) / 1023.f;
            v[3] = f32((x >> 30) & 3u) / 3.f;
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 11, 11, 10>>) {
            auto x = *(u32 const*)ptr;
            v[0] = unpack_uf(x & 2047u, 6u);
            v[1] = unpack_uf((x >> 11) & 2047u, 6u);
            v[2] = unpack_uf((x >> 22) & 1023u, 5u);
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 9, 9, 9, 5>>) {
            auto x = *(u32 const*)ptr;
            auto scale = std::bit_cast<f32>((((x >> 27) & 31u) + 103u) << 23);
            v[0] = f32(x & 511u) * scale;
            v[1] = f32((x >> 9) & 511u) * scale;
            v[2] = f32((x >> 18) & 511u) * scale;
        }
        *(fv4*)out = v;
    } else if constexpr (std::same_as<R, iv4>) {
        auto v = iv4{0, 0, 0, 1};
        auto constexpr nch = S::channels.size();
        auto constexpr bits = S::channels[0];
        auto constexpr step = bits / 8;
        for (auto c = 0uz; c < nch; ++c) {
            auto* p = ptr + c * step;
            if constexpr (bits == 8) v[c] = i32(*(i8 const*)p);
            else if constexpr (bits == 16) v[c] = i32(*(i16 const*)p);
            else if constexpr (bits == 32) v[c] = *(i32 const*)p;
        }
        *(iv4*)out = v;
    } else if constexpr (std::same_as<R, uv4>) {
        auto v = uv4{0, 0, 0, 1};
        auto constexpr nch = S::channels.size();
        auto constexpr bits = S::channels[0];
        if constexpr (bits % 8 == 0 && (nch == 1 || S::channels[1] == bits)) {
            auto constexpr step = bits / 8;
            for (auto c = 0uz; c < nch; ++c) {
                auto* p = ptr + c * step;
                if constexpr (bits == 8) v[c] = u32(*(u8 const*)p);
                else if constexpr (bits == 16) v[c] = u32(*(u16 const*)p);
                else if constexpr (bits == 32) v[c] = *(u32 const*)p;
            }
        } else if constexpr (std::same_as<typename S::seq, std::integer_sequence<u8, 10, 10, 10, 2>>) {
            auto x = *(u32 const*)ptr;
            v[0] = x & 1023u;
            v[1] = (x >> 10) & 1023u;
            v[2] = (x >> 20) & 1023u;
            v[3] = (x >> 30) & 3u;
        }
        *(uv4*)out = v;
    }
}

template<typename S, enc E, typename R>
auto store(auto& d, uv4 xyzw, void const* in) noexcept -> void {
    auto mip = xyzw[3];
    auto w = max(1uz, d.extent[0] >> mip);
    auto h = max(1uz, d.extent[1] >> mip);
    auto* ptr = d.mips[mip].data() + ((xyzw[2] * h + xyzw[1]) * w + xyzw[0]) * S::bytes;

    auto constexpr nch = S::channels.size();
    auto constexpr bits = S::channels[0];
    if constexpr (bits % 8 == 0 && (nch == 1 || S::channels[1] == bits)) {
        auto constexpr step = bits / 8;
        if constexpr (std::same_as<R, fv4>) {
            auto v = *(fv4 const*)in;
            for (auto c = 0uz; c < nch; ++c) {
                auto* p = ptr + c * step;
                if constexpr (E == enc::sf && bits == 32) *(f32*)p = v[c];
                else if constexpr (E == enc::sf && bits == 16) *(f16*)p = f16(v[c]);
                else if constexpr (E == enc::un && bits == 8) *(u8*)p = u8(clamp(v[c], 0.f, 1.f) * 255.f + 0.5f);
                else if constexpr (E == enc::un && bits == 16) *(u16*)p = u16(clamp(v[c], 0.f, 1.f) * 65535.f + 0.5f);
                else if constexpr (E == enc::sn && bits == 8) *(i8*)p = i8(round(clamp(v[c], -1.f, 1.f) * 127.f));
                else if constexpr (E == enc::sn && bits == 16) *(i16*)p = i16(round(clamp(v[c], -1.f, 1.f) * 32767.f));
                else if constexpr (E == enc::srgb && bits == 8) *(u8*)p = c < 3 ? srgb_encode(v[c]) : u8(clamp(v[c], 0.f, 1.f) * 255.f + 0.5f);
            }
        } else if constexpr (std::same_as<R, iv4>) {
            auto v = *(iv4 const*)in;
            for (auto c = 0uz; c < nch; ++c) {
                auto* p = ptr + c * step;
                if constexpr (bits == 8) *(i8*)p = i8(v[c]);
                else if constexpr (bits == 16) *(i16*)p = i16(v[c]);
                else if constexpr (bits == 32) *(i32*)p = v[c];
            }
        } else if constexpr (std::same_as<R, uv4>) {
            auto v = *(uv4 const*)in;
            for (auto c = 0uz; c < nch; ++c) {
                auto* p = ptr + c * step;
                if constexpr (bits == 8) *(u8*)p = u8(v[c]);
                else if constexpr (bits == 16) *(u16*)p = u16(v[c]);
                else if constexpr (bits == 32) *(u32*)p = v[c];
            }
        }
    }
}

}
