#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <metatron/core/math/ray.hpp>

namespace mtt::core {

using intrfn = auto (*)(Ray const& r, u32 prim, void const* data) noexcept -> fv4;

struct blas final {
    struct data;
    u32 idx = maxv<u32>;
    auto destroy() noexcept -> void;
    explicit operator bool() const noexcept;

    auto update(span<bufv<fv3>> vertices, span<bufv<uv3>> indices) noexcept -> void;
    auto update(span<bufv<Bounding_Box>> boxes) noexcept -> void;
};

inline blas::operator bool() const noexcept { return idx != maxv<u32>; }

struct tlas final {
    struct data;
    u32 idx = maxv<u32>;
    auto destroy() noexcept -> void;
    explicit operator bool() const noexcept;

    struct instance final {
        blas geometry;
        fm44 transform;
        u8 mask;
        intrfn intersect = nullptr;
        void const* data = nullptr;
    };

    struct hit final {
        u32 instance = maxv<u32>;
        u32 primitive = maxv<u32>;
        fv4 pos = fv4{high<f32>};
        explicit operator bool() const noexcept;
    };

    auto update(span<bufv<instance>> instances) noexcept -> void;
    auto operator()(Ray const& r, fv2 const& range, u8 mask = 0xffu, bool any_hit = false) const noexcept -> hit;
};

inline tlas::operator bool() const noexcept { return idx != maxv<u32>; }
inline tlas::hit::operator bool() const noexcept { return instance != maxv<u32>; }

struct accelenc final {
    struct contents;
    std::unique_ptr<contents> impl;

    accelenc(recorder& r) noexcept;
    ~accelenc() noexcept;

    auto build(blas target) noexcept -> void;
    auto build(tlas target) noexcept -> void;
};

}

#include <metatron/core/native/accel.hpp>
