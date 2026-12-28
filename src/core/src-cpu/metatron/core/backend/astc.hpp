#pragma once
#include <astcenc.h>

namespace mttr::core::img::astc {

template<typename S, encoding E>
auto decode(auto& d, byte const* src, usize mip) noexcept -> void {
    if (!src || mip >= d.mips.size()) return;
    auto w = max(1uz, d.extent[0] >> mip);
    auto h = max(1uz, d.extent[1] >> mip);
    auto bw = (w + usize(S::block[0]) - 1uz) / usize(S::block[0]);
    auto bh = (h + usize(S::block[1]) - 1uz) / usize(S::block[1]);

    auto constexpr profile = [] {
        if constexpr (E == encoding::hdr) return ASTCENC_PRF_HDR;
        else if constexpr (E == encoding::srgb) return ASTCENC_PRF_LDR_SRGB;
        else return ASTCENC_PRF_LDR;
    }();

    auto cfg = astcenc_config{};
    if (astcenc_config_init(profile, S::block[0], S::block[1], 1, ASTCENC_PRE_MEDIUM, ASTCENC_FLG_DECOMPRESS_ONLY, &cfg) != ASTCENC_SUCCESS) return;
    auto* ctx = (astcenc_context*)nullptr;
    if (astcenc_context_alloc(&cfg, 1, &ctx, nullptr) != ASTCENC_SUCCESS) return;

    auto* slice = (void*)d.mips[mip].data();
    auto img = astcenc_image{
        .dim_x = u32(w),
        .dim_y = u32(h),
        .dim_z = 1u,
        .data_type = E == encoding::hdr ? ASTCENC_TYPE_F16 : ASTCENC_TYPE_U8,
        .data = &slice,
    };
    auto swizzle = astcenc_swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    astcenc_decompress_image(ctx, (uint8_t const*)src, bw * bh * 16uz, &img, &swizzle, 0);
    astcenc_context_free(ctx);
}

}
