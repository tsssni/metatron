#pragma once
#include <metatron/core/stl/thread.hpp>
#include <cstring>

namespace mttr::core {

struct memonc::contents final {
    recorder* r;
};

auto memonc::copy(contiguous auto src, contiguous auto dst) noexcept -> void {
    using T = std::remove_pointer_t<decltype(src.buffer.ptr)>;
    using U = std::remove_pointer_t<decltype(dst.buffer.ptr)>;
    auto* s = (void const*)src.buffer.ptr;
    auto* d = (void*)dst.buffer.ptr;
    auto bytes = min(src.size * sizeof(T), dst.size * sizeof(U));
    impl->r->impl->commands.emplace_back([s, d, bytes]() noexcept {
        if (bytes > 0) std::memcpy(d, s, bytes);
    });
}

auto memonc::copy(contiguous auto src, tiled auto const& dst, u32 mip) noexcept -> void {
    using T = std::remove_pointer_t<decltype(src.buffer.ptr)>;
    auto* s = (void const*)src.buffer.ptr;
    auto cap = src.size * sizeof(T);
    auto idx = dst.idx;
    impl->r->impl->commands.emplace_back([s, cap, idx, mip]() noexcept {
        auto* d = img::at(idx);
        auto bytes = min(cap, d->mips[mip].size());
        if (bytes > 0) std::memcpy((void*)d->mips[mip].data(), s, bytes);
    });
}

auto memonc::copy(tiled auto const& src, contiguous auto dst, u32 mip) noexcept -> void {
    using T = std::remove_pointer_t<decltype(dst.buffer.ptr)>;
    auto idx = src.idx;
    auto* out = (void*)dst.buffer.ptr;
    auto cap = dst.size * sizeof(T);
    impl->r->impl->commands.emplace_back([idx, out, cap, mip]() noexcept {
        auto* d = img::at(idx);
        auto bytes = min(cap, d->mips[mip].size());
        if (bytes > 0) std::memcpy(out, (void const*)d->mips[mip].data(), bytes);
    });
}

auto memonc::copy(tiled auto const& src, tiled auto const& dst, u32 mip) noexcept -> void {
    auto sidx = src.idx;
    auto didx = dst.idx;
    impl->r->impl->commands.emplace_back([sidx, didx, mip]() noexcept {
        auto* s = img::at(sidx);
        auto* d = img::at(didx);
        auto bytes = min(s->mips[mip].size(), d->mips[mip].size());
        if (bytes > 0) std::memcpy((void*)d->mips[mip].data(), (void const*)s->mips[mip].data(), bytes);
    });
}

auto memonc::generate_mipmap(filterable auto const& img) noexcept -> void {
    auto idx = img.idx;
    impl->r->impl->commands.emplace_back([idx]() noexcept {
        auto* d = img::at(idx);
        if (!d || !d->store) return;
        for (auto m = 1uz; m < d->mips.size(); ++m) {
            auto pw = max(1uz, d->extent[0] >> (m - 1));
            auto ph = max(1uz, d->extent[1] >> (m - 1));
            auto pd = d->dims == 3 ? max(1uz, d->extent[2] >> (m - 1)) : 1uz;
            auto cw = max(1uz, d->extent[0] >> m);
            auto ch = max(1uz, d->extent[1] >> m);
            auto cd = d->dims == 3 ? max(1uz, d->extent[2] >> m) : 1uz;

            scheduler::sync_parallel(uzv3{cw, ch, cd}, [d, m, pw, ph, pd](uzv3 p) noexcept {
                auto sum = fv4{0.f};
                auto cnt = 0.f;
                for (auto dz = 0uz; dz < (d->dims == 3 ? 2uz : 1uz); ++dz)
                    for (auto dy = 0uz; dy < 2uz; ++dy)
                        for (auto dx = 0uz; dx < 2uz; ++dx) {
                            auto sx = min(p[0] * 2 + dx, pw - 1);
                            auto sy = min(p[1] * 2 + dy, ph - 1);
                            auto sz = min(p[2] * 2 + dz, pd - 1);
                            auto v = fv4{};
                            d->load(*d, {u32(sx), u32(sy), u32(sz), u32(m - 1)}, (void*)&v);
                            sum += v;
                            cnt += 1.f;
                        }
                auto avg = sum / cnt;
                d->store(*d, {u32(p[0]), u32(p[1]), u32(p[2]), u32(m)}, (void const*)&avg);
            });
        }
    });
}

template<heap dst>
auto memonc::synchronize(dual auto target) noexcept -> void requires(dst == heap::device || dst == heap::host) {}

}
