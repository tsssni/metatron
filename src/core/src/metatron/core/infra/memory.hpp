#pragma once
#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>

namespace mttr::core {

struct memonc final {
    struct contents;
    std::unique_ptr<contents> impl;

    memonc(recorder& r) noexcept;
    ~memonc() noexcept;

    auto copy(contiguous auto src, contiguous auto dst) noexcept -> void;
    auto copy(contiguous auto src, tiled auto const& dst, u32 mip = 0) noexcept -> void;
    auto copy(tiled auto const& src, contiguous auto dst, u32 mip = 0) noexcept -> void;
    auto copy(tiled auto const& src, tiled auto const& dst, u32 mip = 0) noexcept -> void;

    auto generate_mipmap(filterable auto const& img) noexcept -> void;
    template<heap dst = heap::device>
    auto synchronize(dual auto target) noexcept -> void requires(dst == heap::device || dst == heap::host);
};

}

#include <metatron/core/backend/memory.hpp>
