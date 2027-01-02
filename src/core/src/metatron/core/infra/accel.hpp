#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <metatron/core/math/ray.hpp>
#include <array>
#include <source_location>
#include <span>

namespace mttr::core {

namespace ser {

auto reorder(u32 hint, u32 bits) noexcept -> void;

}

namespace omm {

auto constexpr alignment = 256uz;

struct map final {
    struct {
        u32 levels = 0;
        std::array<u32, 13> ntri{};
        std::array<u32, 13> nidx{};
        slice states{};
        slice triangles{};
        slice indices{};
    } header{};
    buf<byte> data{};

    explicit operator bool() const noexcept { return bool(data); }
};

auto support() noexcept -> bool;

}

struct blas final {
    struct data;
    struct hit final {
        fv2 bary{};
        f32 t = -1.f;
        bool front = true;
        explicit operator bool() const noexcept;
    };

    u32 idx = maxv<u32>;
    auto destroy() noexcept -> void;
    explicit operator bool() const noexcept;

    auto update(span<bufv<fv3>> vertices, span<bufv<uv3>> indices, omm::map const& micromap = {}) noexcept -> void;
    auto update(span<bufv<Bounding_Box>> boxes) noexcept -> void;
};

using intrfn = auto (*)(Ray const& r, u32 prim, void const* data) noexcept -> blas::hit;
using anyfn = auto (*)(Ray const& r, u32 prim, fv2 const& bary, void const* data) noexcept -> bool;
template<auto F>
auto intersect(std::source_location loc = std::source_location::current()) noexcept -> uptr requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn>;

inline blas::operator bool() const noexcept { return idx != maxv<u32>; }
inline blas::hit::operator bool() const noexcept { return t >= 0.f; }

struct tlas final {
    struct data;
    u32 idx = maxv<u32>;
    auto destroy() noexcept -> void;
    explicit operator bool() const noexcept;

    struct instance final {
        blas geometry;
        fm44 transform;
        u8 mask;
        uptr intersect = 0;
        void const* data = nullptr;
    };

    struct hit final {
        u32 instance = maxv<u32>;
        u32 primitive = maxv<u32>;
        fv2 bary{};
        f32 t = high<f32>;
        bool front = true;
        explicit operator bool() const noexcept;
    };

    auto update(std::span<instance const> instances) noexcept -> void;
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

#include <metatron/core/backend/accel.hpp>
#include <metatron/core/native/accel.hpp>
