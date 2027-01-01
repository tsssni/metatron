#pragma once
#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/infra/command.hpp>
#include <span>

namespace mttr::core {

struct Piecewise_Distribution final {
    struct Entry final {
        f32 prob = 1.f;
        u32 alias = 0u;
    };

    uv2 size{};
    buf<Entry> table;
    buf<f32> pdfs;

    auto update(recorder& recorder, std::span<f32 const> weights, uv2 extent) noexcept -> void;
    auto update(recorder& recorder, buf<f32> weights, uv2 extent) noexcept -> void;
    [[mttr::device]] auto sample(fv2 const& u) const noexcept -> fv2;
    [[mttr::device]] auto pdf(fv2 const& u) const noexcept -> f32;
};

}
