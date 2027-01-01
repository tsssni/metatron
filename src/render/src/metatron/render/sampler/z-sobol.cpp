#include <metatron/render/sampler/z-sobol.hpp>
#include <metatron/core/math/encode.hpp>
#include <metatron/core/math/low-discrepancy.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <array>
#include <bit>
#include <fstream>

namespace mttr::render {

namespace {

auto constexpr sobol_dimensions = 1024u;
auto constexpr sobol_matrix_size = 52u;
auto constexpr sobol_nibbles = sobol_matrix_size / 4u;
auto constexpr sobol_stride = sobol_nibbles * 16u;

auto permute(u64 morton_idx, u32 log2_spp, u32 base4_digits, u32 seed) noexcept -> u64 {
    auto constexpr table = std::array<u64, 3>{
        0xb1e19c6c78d8b4e4ull,
        0x72d236c68d2d39c9ull,
        0x93634b1b87271e4eull,
    };

    auto salt = u64(0x5555555555555555ull) * u64(seed + 1u);
    auto idx = 0ull;
    auto last_digit = i32(log2_spp & 1u);
    for (auto i = i32(base4_digits) - 1; i >= last_digit; --i) {
        auto shift = 2 * i - last_digit;
        auto digit = (morton_idx >> shift) & 3ull;
        auto higher_digits = morton_idx >> (shift + 2);
        auto h = core::mix_bits(higher_digits ^ salt);
        auto p = u32(((h >> 32) * 24ull) >> 32);
        auto word = table[2];
        if (p < 8u) word = table[0];
        else if (p < 16u) word = table[1];
        auto mapped = (word >> ((p & 7u) * 8u + digit * 2u)) & 3ull;
        idx |= mapped << shift;
    }

    if (last_digit == 1) {
        auto digit = morton_idx & 1ull;
        idx |= digit ^ (core::mix_bits((morton_idx >> 1) ^ salt) & 1ull);
    }
    return idx;
}

}

Z_Sobol_Sampler::Z_Sobol_Sampler() noexcept {
    auto file = std::ifstream{core::filesystem::find("sampler/sobol.bin"), std::ios::binary};
    auto size = 0ull;
    file.read((char*)&size, sizeof(size));
    matrices = size;
    matrices.map();
    file.read((char*)matrices.ptr, size * sizeof(u32));
    matrices.unmap();
    file.close();
}

auto Z_Sobol_Sampler::start(Sampler_Context& ctx, uv2 pixel, uv2 size, u32 idx, u32 spp) const noexcept -> void {
    auto log2_spp = u32(core::log2i(std::bit_ceil(core::max(1u, spp))));
    auto res = std::bit_ceil(u32(core::max(size)));
    auto log4_spp = (log2_spp + 1u) / 2u;
    auto base4_digits = u32(core::log2i(res)) + log4_spp;
    auto morton_idx = (u64(core::morton_encode(pixel)) << log2_spp) | u64(idx);
    auto shuffled = permute(morton_idx, log2_spp, base4_digits, ctx.seed) & ((1ull << sobol_matrix_size) - 1ull);

    ctx.data[0] = u32(shuffled);
    ctx.data[1] = u32(shuffled >> 32);
}

auto Z_Sobol_Sampler::generate_1d(Sampler_Context& ctx) const noexcept -> f32 {
    auto idx = u64(ctx.data[0]) | (u64(ctx.data[1]) << 32);
    auto dim = ctx.dim++;
    return sobol(idx, dim, u32(core::murmur_hash(dim, ctx.seed)));
}

auto Z_Sobol_Sampler::generate_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    auto idx = u64(ctx.data[0]) | (u64(ctx.data[1]) << 32);
    auto dim = ctx.dim;
    ctx.dim += 2u;
    auto bits = core::murmur_hash(dim, ctx.seed);
    auto x = 0u;
    auto y = 0u;
    auto* rx = matrices.ptr + (dim & (sobol_dimensions - 1u)) * sobol_stride;
    auto* ry = matrices.ptr + ((dim + 1u) & (sobol_dimensions - 1u)) * sobol_stride;
    while (idx != 0ull) {
        auto nibble = u32(idx) & 15u;
        x ^= rx[nibble];
        y ^= ry[nibble];
        idx >>= 4u;
        rx += 16;
        ry += 16;
    }
    x = core::fast_binary_owen_scramble(x, u32(bits));
    y = core::fast_binary_owen_scramble(y, u32(bits >> 32));
    return {
        core::saturate<true>(x * 0x1p-32f),
        core::saturate<true>(y * 0x1p-32f),
    };
}

auto Z_Sobol_Sampler::generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return generate_2d(ctx);
}

auto Z_Sobol_Sampler::sobol(u64 idx, u32 dim, u32 hash) const noexcept -> f32 {
    auto x = 0u;
    auto const* row = matrices.ptr + (dim & (sobol_dimensions - 1u)) * sobol_stride;
    while (idx != 0ull) {
        x ^= row[u32(idx) & 15u];
        idx >>= 4u;
        row += 16;
    }
    x = core::fast_binary_owen_scramble(x, hash);
    return core::saturate<true>(x * 0x1p-32f);
}

}
