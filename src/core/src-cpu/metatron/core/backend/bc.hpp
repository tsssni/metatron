#pragma once
#define BCDEC_BC4BC5_PRECISE
#include <bcdec.h>
#include <array>
#include <cstring>

namespace mttr::core::img::bc {

template<typename S, encoding E>
auto decode(auto& d, byte const* src, usize mip) noexcept -> void {
    if (!src || mip >= d.mips.size()) return;
    auto w = max(1uz, d.extent[0] >> mip);
    auto h = max(1uz, d.extent[1] >> mip);
    auto bw = (w + 3uz) / 4uz;
    auto bh = (h + 3uz) / 4uz;
    auto* dst = d.mips[mip].data();

    for (auto by = 0uz; by < bh; ++by) {
        for (auto bx = 0uz; bx < bw; ++bx) {
            auto* block = src + (by * bw + bx) * S::bytes;
            if constexpr (S::mode == 6) {
                auto tmp = std::array<u16, 4 * 4 * 3>{};
                bcdec_bc6h_half(block, tmp.data(), 4 * 3, E == encoding::sf ? 1 : 0);
                for (auto py = 0uz; py < 4uz && by * 4 + py < h; ++py)
                    for (auto px = 0uz; px < 4uz && bx * 4 + px < w; ++px) {
                        auto* p = tmp.data() + (py * 4 + px) * 3;
                        auto v = std::array<u16, 4>{p[0], p[1], p[2], 0x3c00u};
                        std::memcpy(dst + ((by * 4 + py) * w + (bx * 4 + px)) * 8uz, v.data(), 8uz);
                    }
            } else if constexpr (S::mode == 4 || S::mode == 5) {
                auto constexpr ch = S::mode == 4 ? 1uz : 2uz;
                auto tmp = std::array<u8, 4 * 4 * ch>{};
                auto constexpr sn = E == encoding::sn ? 1 : 0;
                if constexpr (S::mode == 4) bcdec_bc4(block, tmp.data(), 4, sn);
                else bcdec_bc5(block, tmp.data(), 4 * 2, sn);
                for (auto py = 0uz; py < 4uz && by * 4 + py < h; ++py)
                    for (auto px = 0uz; px < 4uz && bx * 4 + px < w; ++px)
                        std::memcpy(dst + ((by * 4 + py) * w + (bx * 4 + px)) * ch, tmp.data() + (py * 4 + px) * ch, ch);
            } else {
                auto tmp = std::array<u8, 4 * 4 * 4>{};
                if constexpr (S::mode == 1) bcdec_bc1(block, tmp.data(), 4 * 4);
                else if constexpr (S::mode == 2) bcdec_bc2(block, tmp.data(), 4 * 4);
                else if constexpr (S::mode == 3) bcdec_bc3(block, tmp.data(), 4 * 4);
                else bcdec_bc7(block, tmp.data(), 4 * 4);
                for (auto py = 0uz; py < 4uz && by * 4 + py < h; ++py)
                    for (auto px = 0uz; px < 4uz && bx * 4 + px < w; ++px)
                        std::memcpy(dst + ((by * 4 + py) * w + (bx * 4 + px)) * 4uz, tmp.data() + (py * 4 + px) * 4uz, 4uz);
            }
        }
    }
}

}
