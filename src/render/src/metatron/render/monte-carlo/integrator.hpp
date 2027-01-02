#pragma once
#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/core/infra/protocol.hpp>

namespace mttr::render {

struct Integrator final : core::protocol<Radiative_Integrator> {
    using protocol::protocol;

    auto render(Monte_Carlo_Context& ctx, core::queue& queue) noexcept -> void;
};

auto inline Integrator::render(Monte_Carlo_Context& ctx, core::queue& queue) noexcept -> void {
    return visit([&](auto* p) noexcept { return p->render(ctx, queue); });
}

}
