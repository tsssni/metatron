#include <metatron/render/sampler/z-sobol.hpp>
#include <metatron/core/math/encode.hpp>
#include <metatron/core/math/low-discrepancy.hpp>
#include <array>
#include <bit>

namespace mttr::render {

auto Z_Sobol_Sampler::start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void {
    auto log2_spp = u32(core::log2i(std::bit_ceil(core::max(1u, spp))));
    auto res = std::bit_ceil(u32(core::max(size)));
    auto log4_spp = (log2_spp + 1) / 2;
    auto base4_digits = core::log2i(res) + log4_spp;
    auto morton_idx = (u64(core::morton_encode(pixel)) << log2_spp) | u64(idx);

    ctx.data[0] = log2_spp;
    ctx.data[1] = base4_digits;
    ctx.data[2] = u32(morton_idx);
    ctx.data[3] = u32(morton_idx >> 32);
}

auto Z_Sobol_Sampler::generate_1d(Sampler_Context& ctx) const noexcept -> f32 {
    auto idx = permute_idx(ctx);
    ++ctx.dim;
    return sobol(idx, 0, u32(core::murmur_hash(ctx.dim, ctx.seed)));
}

auto Z_Sobol_Sampler::generate_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    auto idx = permute_idx(ctx);
    ctx.dim += 2;
    auto bits = core::murmur_hash(ctx.dim, ctx.seed);
    return {
        sobol(idx, 0, u32(bits)),
        sobol(idx, 1, u32(bits >> 32)),
    };
}

auto Z_Sobol_Sampler::generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return generate_2d(ctx);
}

auto Z_Sobol_Sampler::permute_idx(Sampler_Context const& ctx) const noexcept -> u64 {
    // 24 permutations of {0, 1, 2, 3}, 2 bits per element, 8 permutations per u64
    auto constexpr table = std::array<u64, 3>{
        0xb1e19c6c78d8b4e4ull,
        0x72d236c68d2d39c9ull,
        0x93634b1b87271e4eull,
    };

    auto log2_spp = ctx.data[0];
    auto base4_digits = ctx.data[1];
    auto morton_idx = u64(ctx.data[2]) | (u64(ctx.data[3]) << 32);

    // apply random permutations to full base-4 digits
    auto idx = 0ull;
    auto last_digit = i32(log2_spp & 1);
    for (auto i = i32(base4_digits) - 1; i >= last_digit; --i) {
        auto shift = 2 * i - last_digit;
        auto digit = (morton_idx >> shift) & 3ull;
        auto higher_digits = morton_idx >> (shift + 2);
        auto h = core::mix_bits(higher_digits ^ (u64(0x5555555555555555) * u64(ctx.dim)));
        auto p = u32(((h >> 32) * 24ull) >> 32);
        auto word = table[2];
        if (p < 8u) word = table[0];
        else if (p < 16u) word = table[1];
        auto mapped = (word >> ((p & 7u) * 8u + digit * 2u)) & 3ull;
        idx |= mapped << shift;
    }

    // handle power-of-2 (but not 4) spp
    if (last_digit == 1) {
        auto digit = morton_idx & 1ull;
        idx |= digit ^ (core::mix_bits((morton_idx >> 1) ^ (u64(0x5555555555555555) * u64(ctx.dim))) & 1ull);
    }
    return idx;
}

auto Z_Sobol_Sampler::sobol(u64 idx, i32 dim, u32 hash) const noexcept -> f32 {
    auto v = u32(idx);
    if (dim == 1) {
        v ^= u32(idx >> 32);
        v ^= (v & 0xaaaaaaaau) >> 1;
        v ^= (v & 0xccccccccu) >> 2;
        v ^= (v & 0xf0f0f0f0u) >> 4;
        v ^= (v & 0xff00ff00u) >> 8;
        v ^= (v & 0xffff0000u) >> 16;
    }
    auto x = core::fast_binary_owen_scramble(core::bit_reverse(v), hash);
    return core::saturate<true>(x * 0x1p-32f);
}

}
