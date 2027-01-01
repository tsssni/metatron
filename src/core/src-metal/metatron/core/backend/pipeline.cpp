#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/infra/subgroup.hpp>
#include <algorithm>
#include <cstring>

namespace mttr::core {

auto subgroup::size() noexcept -> u32 {
    return std::max(1u, context::instance().impl->subgroup_size);
}

pipenc::pipenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r, nullptr)) {
    auto pool = mtl::autorelease{};
    impl->enc = mtl::check(r.impl->cmd->computeCommandEncoder(MTL::DispatchTypeConcurrent), "metal compute command encoder");
    impl->enc->retain();
    impl->enc->waitForFence(r.impl->fence);
    impl->enc->setBuffer(context::instance().impl->heap_buf, 0, 0);
}

pipenc::~pipenc() noexcept {
    if (!impl || !impl->enc) return;
    impl->enc->updateFence(impl->r->impl->fence);
    impl->enc->endEncoding();
    impl->enc->release();
}

auto pipenc::barrier() noexcept -> void {
    impl->enc->memoryBarrier(MTL::BarrierScopeBuffers | MTL::BarrierScopeTextures);
}

namespace mtlpip {

auto dispatch(pipenc::contents& p, std::string_view key, void const* data, usize size, usize align, uv3 count) noexcept -> void {
    if (count[0] == 0 || count[1] == 0 || count[2] == 0) return;
    auto& ctx = *context::instance().impl;
    auto* enc = p.enc;

    auto stage = mtlbuf::create(std::max(size, 16uz), std::max(align, 16uz), heap::coherent);
    if (size > 0) std::memcpy(stage.mapped, data, size);
    auto bda = stage.bda;
    mtlcmd::retain(*p.r, [bda]() noexcept { mtlbuf::free(bda); });
    enc->setBytes(&bda, sizeof(u64), 1);

    auto name = std::string{key};
    if (auto it = ctx.kernels.find(name); it != ctx.kernels.end()) {
        auto& [_, k] = *it;
        enc->setComputePipelineState(k.pipeline);
        auto gx = (count[0] + k.local_size[0] - 1u) / k.local_size[0];
        auto gy = (count[1] + k.local_size[1] - 1u) / k.local_size[1];
        auto gz = (count[2] + k.local_size[2] - 1u) / k.local_size[2];
        enc->dispatchThreadgroups(
            MTL::Size::Make(gx, gy, gz),
            MTL::Size::Make(k.local_size[0], k.local_size[1], k.local_size[2])
        );
        return;
    }

    if (auto it = ctx.raygens.find(name); it != ctx.raygens.end()) {
        auto& [_, rg] = *it;
        enc->setComputePipelineState(rg.pipeline);
        if (rg.vft) enc->setVisibleFunctionTable(rg.vft, 2);
        if (rg.ift) enc->setIntersectionFunctionTable(rg.ift, 3);
        enc->dispatchThreads(
            MTL::Size::Make(count[0], count[1], count[2]),
            MTL::Size::Make(rg.local_size[0], rg.local_size[1], rg.local_size[2])
        );
        return;
    }

    abort("unknown metal pipeline: {}", key);
}

}

}
