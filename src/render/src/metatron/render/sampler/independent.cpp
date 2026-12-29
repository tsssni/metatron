#include <metatron/render/sampler/independent.hpp>
#include <metatron/core/math/hash.hpp>

namespace mttr::render {

auto Independent_Sampler::start(Sampler_Context& ctx, uv2 pixel, uv2, u32 idx, u32) const noexcept -> void {
    auto seed = core::murmur_hash(pixel, idx, ctx.seed);
    auto inc = (core::murmur_hash(ctx.seed, pixel) << 1) | 1ull;
    auto state = 0ull;
    state = state * 6364136223846793005ull + inc;
    state += seed;
    state = state * 6364136223846793005ull + inc;
    ctx.data[0] = u32(state);
    ctx.data[1] = u32(state >> 32);
    ctx.data[2] = u32(inc);
    ctx.data[3] = u32(inc >> 32);
}

auto Independent_Sampler::generate_1d(Sampler_Context& ctx) const noexcept -> f32 {
    auto state = u64(ctx.data[0]) | (u64(ctx.data[1]) << 32);
    auto inc = u64(ctx.data[2]) | (u64(ctx.data[3]) << 32);
    auto old = state;
    state = old * 6364136223846793005ull + inc;
    ctx.data[0] = u32(state);
    ctx.data[1] = u32(state >> 32);
    auto xorshifted = u32(((old >> 18u) ^ old) >> 27u);
    auto rot = u32(old >> 59u);
    auto x = (xorshifted >> rot) | (xorshifted << ((-rot) & 31u));
    return core::saturate<true>(x * 0x1p-32f);
}

auto Independent_Sampler::generate_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return {generate_1d(ctx), generate_1d(ctx)};
}

auto Independent_Sampler::generate_pixel_2d(Sampler_Context& ctx) const noexcept -> fv2 {
    return generate_2d(ctx);
}

}
