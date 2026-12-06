#pragma once
#include <metatron/core/backend/astc.hpp>
#include <metatron/core/backend/bc.hpp>
#include <metatron/core/backend/ordinary.hpp>
#include <bit>
#include <memory>
#include <vector>

namespace mtt::core {

namespace img {

struct data final {
    uzv4 extent{0, 0, 1, 1};
    usize dims = 2;
    std::vector<std::vector<byte>> mips;

    auto (*load)(data const&, uzv4 xyzw, void* out) noexcept -> void = nullptr;
    auto (*store)(data&, uzv4 xyzw, void const* in) noexcept -> void = nullptr;
    auto (*decode)(data&, byte const* src, usize mip) noexcept -> void = nullptr;

    auto size(i32 mip) const noexcept -> uzv3;
    auto sample(fv2 uv, fv4 duvdxy) const noexcept -> fv4;
    auto sample(fv3 uvw, usize dims) const noexcept -> fv4;
};

auto at(u32 idx) noexcept -> data*;
auto destroy(u32& idx) noexcept -> void;
auto update(u32& idx, std::unique_ptr<data> next) noexcept -> void;

}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
struct image<R, dims, usage, unique>::pixel final {
    u32 idx;
    uzv4 xyzw;

    operator R() const noexcept {
        auto v = R{};
        auto* d = img::at(idx);
        d->load(*d, xyzw, (void*)&v);
        return v;
    }

    auto operator=(R const& v) noexcept -> pixel& requires((usage & storage) != 0) {
        auto* d = img::at(idx);
        d->store(*d, xyzw, (void const*)&v);
        return *this;
    }
};

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::destroy() noexcept -> void requires(unique) {
    img::destroy(idx);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
template<typename S, encoding E>
auto image<R, dims, usage, unique>::update(uzv3 size) noexcept -> void requires encodable<S, E, R, dims, usage, unique> {
    auto d = std::make_unique<img::data>();
    auto w = max(1uz, size[0]);
    auto h = max(1uz, size[1]);
    auto dp = dims == 3 ? max(1uz, size[2]) : 1uz;
    auto n = dims == 2 ? (size[2] == 0 ? usize(std::bit_width(max(w, h))) : size[2]) : 1uz;
    d->extent = {w, h, dp, n};
    d->dims = dims;

    auto alloc = [&](usize pixel_bytes) {
        d->mips.resize(n);
        for (auto m = 0uz; m < n; ++m) {
            auto mw = max(1uz, w >> m);
            auto mh = max(1uz, h >> m);
            auto md = dims == 3 ? max(1uz, dp >> m) : 1uz;
            d->mips[m].resize(mw * mh * md * pixel_bytes);
        }
    };

    if constexpr (requires { S::channels; }) {
        alloc(S::bytes);
        d->load = &img::ordinary::load<S, E, R>;
        d->store = &img::ordinary::store<S, E, R>;
        d->decode = &img::ordinary::decode<img::data>;
    } else if constexpr (requires { S::mode; }) {
        if constexpr (S::mode == 4) {
            alloc(1uz);
            d->load = &img::ordinary::load<ordinary<8>, E, fv4>;
        } else if constexpr (S::mode == 5) {
            alloc(2uz);
            d->load = &img::ordinary::load<ordinary<8, 8>, E, fv4>;
        } else if constexpr (S::mode == 6) {
            alloc(8uz);
            d->load = &img::ordinary::load<ordinary<16, 16, 16, 16>, encoding::sf, fv4>;
        } else {
            alloc(4uz);
            d->load = &img::ordinary::load<ordinary<8, 8, 8, 8>, E, fv4>;
        }
        d->decode = &img::bc::decode<S, E, img::data>;
    } else {
        if constexpr (E == encoding::hdr) {
            alloc(8uz);
            d->load = &img::ordinary::load<ordinary<16, 16, 16, 16>, encoding::sf, fv4>;
        } else {
            alloc(4uz);
            auto constexpr enc_out = E == encoding::srgb ? encoding::srgb : encoding::un;
            d->load = &img::ordinary::load<ordinary<8, 8, 8, 8>, enc_out, fv4>;
        }
        d->decode = &img::astc::decode<S, E, img::data>;
    }

    img::update(idx, std::move(d));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32 mip) const noexcept -> uzv3 {
    return img::at(idx)->size(mip);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2 uv, fv4 duvdxy) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    return img::at(idx)->sample(uv, duvdxy);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3 uvw) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    return img::at(idx)->sample(uvw, dims);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uzv3 xyz) noexcept -> pixel requires((usage & storage) != 0) {
    auto xyzw = dims == 2 ? uzv4{xyz[0], xyz[1], 0, xyz[2]} : uzv4{xyz[0], xyz[1], xyz[2], 0};
    return {idx, xyzw};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uzv3 xyz) const noexcept -> R {
    auto v = R{};
    auto* d = img::at(idx);
    auto xyzw = dims == 2 ? uzv4{xyz[0], xyz[1], 0, xyz[2]} : uzv4{xyz[0], xyz[1], xyz[2], 0};
    d->load(*d, xyzw, (void*)&v);
    return v;
}

}
