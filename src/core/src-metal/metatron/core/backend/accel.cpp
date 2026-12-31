#include <metatron/core/infra/accel.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/bitset.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mttr::core {

struct blas::data final {
    MTL::AccelerationStructure* handle = nullptr;
    MTL::PrimitiveAccelerationStructureDescriptor* desc = nullptr;
    usize scratch_size = 0;

    auto allocate(mtlctx& ctx) noexcept -> void;
    auto release(mtlctx& ctx) noexcept -> void;
};

struct tlas::data final {
    MTL::AccelerationStructure* handle = nullptr;
    MTL::InstanceAccelerationStructureDescriptor* desc = nullptr;
    u64 inst_bda = 0;
    u64 records_bda = 0;
    usize scratch_size = 0;

    auto release(mtlctx& ctx) noexcept -> void;
};

auto blas::data::allocate(mtlctx& ctx) noexcept -> void {
    auto sizes = ctx.device->accelerationStructureSizes(desc);
    handle = mtl::check(ctx.device->newAccelerationStructure(sizes.accelerationStructureSize), "metal blas");
    ctx.add(handle);
    scratch_size = sizes.buildScratchBufferSize;
}

auto blas::data::release(mtlctx& ctx) noexcept -> void {
    if (handle) {
        ctx.remove(handle);
        handle->release();
        handle = nullptr;
    }
    if (desc) {
        desc->release();
        desc = nullptr;
    }
    scratch_size = 0;
}

auto tlas::data::release(mtlctx& ctx) noexcept -> void {
    if (handle) {
        ctx.remove(handle);
        handle->release();
        handle = nullptr;
    }
    if (desc) {
        desc->release();
        desc = nullptr;
    }
    if (inst_bda) mtlbuf::free(inst_bda);
    if (records_bda) mtlbuf::free(records_bda);
    inst_bda = 0;
    records_bda = 0;
    scratch_size = 0;
}

namespace mtlacc {

struct blas_pool final {
    auto static constexpr cap = 65536uz;
    std::array<std::unique_ptr<blas::data>, cap> slots{};
    bitset<cap> bits{};

    auto get(u32 idx) noexcept -> blas::data*;
    auto publish(mtlctx& ctx, u32& idx, std::unique_ptr<blas::data> next) noexcept -> void;
    auto destroy(mtlctx& ctx, u32& idx) noexcept -> void;
    auto clear(mtlctx& ctx) noexcept -> void;
};

struct tlas_pool final {
    auto static constexpr cap = 64uz;
    std::array<std::unique_ptr<tlas::data>, cap> slots{};
    bitset<cap> bits{};

    auto init(mtlctx& ctx) noexcept -> void;
    auto get(u32 idx) noexcept -> tlas::data*;
    auto destroy(mtlctx& ctx, u32& idx) noexcept -> void;
    auto clear(mtlctx& ctx) noexcept -> void;
};

struct pool final {
    blas_pool blas{};
    tlas_pool tlas{};
};

namespace {

auto storage = std::unique_ptr<pool>{};

}

auto blas_pool::get(u32 idx) noexcept -> blas::data* {
    if (idx >= cap || !slots[idx]) abort("invalid metal blas: {}", idx);
    return slots[idx].get();
}

auto blas_pool::publish(mtlctx& ctx, u32& idx, std::unique_ptr<blas::data> next) noexcept -> void {
    if (idx == maxv<u32>) {
        idx = bits.take();
        slots[idx] = std::move(next);
        return;
    }
    if (idx >= cap) abort("updating invalid metal blas: {}", idx);
    auto old = std::exchange(slots[idx], std::move(next));
    if (!old) abort("updating invalid metal blas: {}", idx);
    old->release(ctx);
}

auto blas_pool::destroy(mtlctx& ctx, u32& idx) noexcept -> void {
    if (idx == maxv<u32>) return;
    if (idx >= cap) abort("destroying invalid metal blas: {}", idx);
    auto dead = std::move(slots[idx]);
    if (!dead) abort("destroying invalid metal blas: {}", idx);
    dead->release(ctx);
    dead.reset();
    bits.put(idx);
    idx = maxv<u32>;
}

auto blas_pool::clear(mtlctx& ctx) noexcept -> void {
    for (auto& e : slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
}

auto tlas_pool::init(mtlctx& ctx) noexcept -> void {
    bits.limit = std::min(u32(cap), ctx.tlas_cap);
}

auto tlas_pool::get(u32 idx) noexcept -> tlas::data* {
    if (idx >= cap || !slots[idx]) abort("invalid metal tlas: {}", idx);
    return slots[idx].get();
}

auto tlas_pool::destroy(mtlctx& ctx, u32& idx) noexcept -> void {
    if (idx == maxv<u32>) return;
    if (idx >= cap) abort("destroying invalid metal tlas: {}", idx);
    auto dead = std::move(slots[idx]);
    if (!dead) abort("destroying invalid metal tlas: {}", idx);
    ctx.tlas_ids[idx] = {};
    ctx.records[idx] = 0;
    dead->release(ctx);
    dead.reset();
    bits.put(idx);
    idx = maxv<u32>;
}

auto tlas_pool::clear(mtlctx& ctx) noexcept -> void {
    for (auto& e : slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
}

auto init(mtlctx& ctx) noexcept -> void {
    storage = std::make_unique<pool>();
    storage->tlas.init(ctx);
    ctx.accels = storage.get();
}

auto hit_group(std::string_view key) noexcept -> uptr {
    auto& groups = context::instance().impl->hit_groups;
    auto it = groups.find(std::string{key});
    if (it == groups.end()) abort("unknown metal hit group: {}", key);
    auto [_, id] = *it;
    return uptr(id);
}

auto clear(mtlctx& ctx) noexcept -> void {
    if (!ctx.accels) return;
    ctx.accels->tlas.clear(ctx);
    ctx.accels->blas.clear(ctx);
    storage.reset();
    ctx.accels = nullptr;
}

}

namespace omm {

auto support() noexcept -> bool { return false; }

}

struct accelenc::contents final {
    recorder* r = nullptr;
    MTL::AccelerationStructureCommandEncoder* enc = nullptr;
};

auto blas::destroy() noexcept -> void {
    auto& ctx = *context::instance().impl;
    ctx.accels->blas.destroy(ctx, idx);
}

auto blas::update(span<bufv<fv3>> vertices, span<bufv<uv3>> indices, omm::map const&) noexcept -> void {
    auto ap = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    auto vb = mtlbuf::locate(u64(vertices.buffer));
    auto ib = mtlbuf::locate(u64(indices.buffer));
    if (!vb || !ib) abort("unknown metal buffer in blas triangle update");

    auto* geom = MTL::AccelerationStructureTriangleGeometryDescriptor::alloc()->init();
    geom->setVertexBuffer(vb.device);
    geom->setVertexBufferOffset(vb.offset);
    geom->setVertexFormat(MTL::AttributeFormatFloat3);
    geom->setVertexStride(sizeof(fv3));
    geom->setIndexBuffer(ib.device);
    geom->setIndexBufferOffset(ib.offset);
    geom->setIndexType(MTL::IndexTypeUInt32);
    geom->setTriangleCount(indices.size);
    geom->setOpaque(false);
    geom->setAllowDuplicateIntersectionFunctionInvocation(false);

    auto* desc = MTL::PrimitiveAccelerationStructureDescriptor::alloc()->init();
    desc->setUsage(MTL::AccelerationStructureUsagePreferFastIntersection);
    desc->setGeometryDescriptors(NS::Array::array((NS::Object const* const*)&geom, 1));
    geom->release();

    auto next = std::make_unique<blas::data>();
    next->desc = desc;
    next->allocate(ctx);
    ctx.accels->blas.publish(ctx, idx, std::move(next));
}

auto blas::update(span<bufv<Bounding_Box>> boxes) noexcept -> void {
    auto ap = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    auto bb = mtlbuf::locate(u64(boxes.buffer));
    if (!bb) abort("unknown metal buffer in blas box update");

    auto* geom = MTL::AccelerationStructureBoundingBoxGeometryDescriptor::alloc()->init();
    geom->setBoundingBoxBuffer(bb.device);
    geom->setBoundingBoxBufferOffset(bb.offset);
    geom->setBoundingBoxStride(sizeof(Bounding_Box));
    geom->setBoundingBoxCount(boxes.size);
    geom->setOpaque(false);
    geom->setAllowDuplicateIntersectionFunctionInvocation(false);

    auto* desc = MTL::PrimitiveAccelerationStructureDescriptor::alloc()->init();
    desc->setUsage(MTL::AccelerationStructureUsagePreferFastIntersection);
    desc->setGeometryDescriptors(NS::Array::array((NS::Object const* const*)&geom, 1));
    geom->release();

    auto next = std::make_unique<blas::data>();
    next->desc = desc;
    next->allocate(ctx);
    ctx.accels->blas.publish(ctx, idx, std::move(next));
}

auto tlas::destroy() noexcept -> void {
    auto& ctx = *context::instance().impl;
    ctx.accels->tlas.destroy(ctx, idx);
}

auto tlas::update(std::span<instance const> instances) noexcept -> void {
    auto ap = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.accels;
    auto count = instances.size();
    if (count == 0) return;

    auto slot = idx;
    if (slot == maxv<u32>) {
        slot = p.tlas.bits.take();
    } else if (slot >= mtlacc::tlas_pool::cap || !p.tlas.slots[slot]) {
        abort("updating invalid metal tlas: {}", slot);
    }

    auto next = std::make_unique<tlas::data>();
    auto inst_mem = mtlbuf::create(count * sizeof(MTL::AccelerationStructureUserIDInstanceDescriptor), 16uz, heap::coherent);
    next->inst_bda = inst_mem.bda;
    auto* inst_dst = (MTL::AccelerationStructureUserIDInstanceDescriptor*)inst_mem.mapped;

    auto rec_mem = mtlbuf::create(count * sizeof(u64), 16uz, heap::coherent);
    next->records_bda = rec_mem.bda;
    auto* rec_dst = (u64*)rec_mem.mapped;

    auto blas_map = std::unordered_map<u32, u32>{};
    auto blas_list = std::vector<NS::Object const*>{};

    for (auto i = 0uz; i < count; ++i) {
        auto& in = instances[i];
        auto* be = p.blas.get(in.geometry.idx);
        auto [it, inserted] = blas_map.emplace(in.geometry.idx, u32(blas_list.size()));
        if (inserted) blas_list.push_back(be->handle);
        auto [_, blas_idx] = *it;

        auto opts = MTL::AccelerationStructureInstanceOptions{0}
            | MTL::AccelerationStructureInstanceOptionDisableTriangleCulling
            | MTL::AccelerationStructureInstanceOptionTriangleFrontFacingWindingCounterClockwise;
        opts |= in.intersect == 0
            ? MTL::AccelerationStructureInstanceOptionOpaque
            : MTL::AccelerationStructureInstanceOptionNonOpaque;

        auto m = transpose(matrix<f32, 3, 4>{in.transform});
        auto inst = MTL::AccelerationStructureUserIDInstanceDescriptor{
            .options = opts,
            .mask = in.mask,
            .intersectionFunctionTableOffset = u32(in.intersect),
            .accelerationStructureIndex = blas_idx,
            .userID = slot,
        };
        std::memcpy(&inst.transformationMatrix, &m, sizeof(inst.transformationMatrix));
        inst_dst[i] = inst;
        rec_dst[i] = u64(uptr(in.data));
    }

    auto* desc = MTL::InstanceAccelerationStructureDescriptor::alloc()->init();
    desc->setUsage(MTL::AccelerationStructureUsagePreferFastIntersection);
    desc->setInstanceDescriptorType(MTL::AccelerationStructureInstanceDescriptorTypeUserID);
    desc->setInstanceCount(count);
    desc->setInstanceDescriptorBuffer(inst_mem.device);
    desc->setInstanceDescriptorBufferOffset(inst_mem.offset);
    desc->setInstanceDescriptorStride(sizeof(MTL::AccelerationStructureUserIDInstanceDescriptor));
    desc->setInstancedAccelerationStructures(NS::Array::array(blas_list.data(), blas_list.size()));

    auto sizes = ctx.device->accelerationStructureSizes(desc);
    next->desc = desc;
    next->handle = mtl::check(ctx.device->newAccelerationStructure(sizes.accelerationStructureSize), "metal tlas");
    ctx.add(next->handle);
    next->scratch_size = sizes.buildScratchBufferSize;

    auto* raw = next.get();
    auto old = std::exchange(p.tlas.slots[slot], std::move(next));
    idx = slot;
    ctx.tlas_ids[slot] = raw->handle->gpuResourceID();
    ctx.records[slot] = raw->records_bda;
    if (old) old->release(ctx);
}

auto tlas::operator()(Ray const&, fv2 const&, u8, bool) const noexcept -> hit {
    abort("metal tlas trace not supported on host");
    return {};
}

accelenc::accelenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r, nullptr)) {
    auto pool = mtl::autorelease{};
    impl->enc = mtl::check(r.impl->cmd->accelerationStructureCommandEncoder(), "metal acceleration structure command encoder");
    impl->enc->retain();
}

accelenc::~accelenc() noexcept {
    if (impl && impl->enc) {
        impl->enc->endEncoding();
        impl->enc->release();
    }
}

auto accelenc::build(blas target) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto* e = ctx.accels->blas.get(target.idx);
    auto scratch = mtlbuf::create(std::max(e->scratch_size, 256uz), 256uz, heap::device);
    impl->enc->buildAccelerationStructure(e->handle, e->desc, scratch.device, scratch.offset);
    auto sbda = scratch.bda;
    mtlcmd::retain(*impl->r, [sbda]() noexcept { mtlbuf::free(sbda); });
}

auto accelenc::build(tlas target) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto* e = ctx.accels->tlas.get(target.idx);
    auto scratch = mtlbuf::create(std::max(e->scratch_size, 256uz), 256uz, heap::device);
    impl->enc->buildAccelerationStructure(e->handle, e->desc, scratch.device, scratch.offset);
    auto sbda = scratch.bda;
    mtlcmd::retain(*impl->r, [sbda]() noexcept { mtlbuf::free(sbda); });
}

}
