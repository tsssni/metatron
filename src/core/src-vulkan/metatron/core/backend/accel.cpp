#include <metatron/core/infra/accel.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/bitset.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace mttr::core {

struct omm_data final {
    VkMicromapEXT handle = VK_NULL_HANDLE;
    u64 storage_bda = 0;
    usize scratch_size = 0;
    std::vector<VkMicromapUsageEXT> build_usages{};
    std::vector<VkMicromapUsageEXT> link_usages{};
    VkMicromapBuildInfoEXT build{};
    VkAccelerationStructureTrianglesOpacityMicromapEXT link{};

    auto static create(vkctx& ctx, omm::map const& map, usize tri_count) noexcept -> std::unique_ptr<omm_data>;
    auto release(vkctx& ctx) noexcept -> void;
};

struct blas::data final {
    VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
    u64 storage_bda = 0;
    u64 device_addr = 0;
    usize scratch_size = 0;

    std::unique_ptr<omm_data> omm{};

    VkAccelerationStructureGeometryKHR geometry{};
    VkAccelerationStructureBuildRangeInfoKHR range{};

    auto allocate(vkctx& ctx, u32 prim_count) noexcept -> void;
    auto release(vkctx& ctx) noexcept -> void;
};

struct tlas::data final {
    VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
    u64 storage_bda = 0;
    u64 inst_bda = 0;
    u64 records_bda = 0;
    usize scratch_size = 0;

    VkAccelerationStructureGeometryKHR geometry{};
    VkAccelerationStructureBuildRangeInfoKHR range{};

    auto release(vkctx& ctx) noexcept -> void;
};

auto omm_data::release(vkctx& ctx) noexcept -> void {
    if (handle) vkDestroyMicromapEXT(ctx.device, handle, nullptr);
    if (storage_bda) vkbuf::free(storage_bda);
    handle = VK_NULL_HANDLE;
    storage_bda = 0;
}

auto omm_data::create(vkctx& ctx, omm::map const& map, usize tri_count) noexcept -> std::unique_ptr<omm_data> {
    if (!map || !ctx.omm_supported) return nullptr;
    auto base = u64(map.data);
    auto out = std::make_unique<omm_data>();
    auto collect = [](std::array<u32, 13> const& counts, std::vector<VkMicromapUsageEXT>& usages) {
        for (auto l = 0u; l < u32(counts.size()); ++l)
            if (counts[l] > 0)
                usages.push_back({
                    .count = counts[l],
                    .subdivisionLevel = l,
                    .format = VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT,
                });
    };
    collect(map.header.ntri, out->build_usages);
    collect(map.header.nidx, out->link_usages);
    if (out->build_usages.empty() || out->link_usages.empty()) return nullptr;

    out->build = {
        .sType = VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT,
        .type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT,
        .flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT,
        .mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT,
        .usageCountsCount = u32(out->build_usages.size()),
        .pUsageCounts = out->build_usages.data(),
        .data = {.deviceAddress = base + map.header.states.offset},
        .triangleArray = {.deviceAddress = base + map.header.triangles.offset},
        .triangleArrayStride = sizeof(VkMicromapTriangleEXT),
    };
    auto sizes = VkMicromapBuildSizesInfoEXT{
        .sType = VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT,
    };
    vkGetMicromapBuildSizesEXT(ctx.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &out->build, &sizes);

    auto mem = vkbuf::create(sizes.micromapSize, 256uz, heap::device);
    out->storage_bda = mem.bda;
    out->scratch_size = sizes.buildScratchSize;

    auto ci = VkMicromapCreateInfoEXT{
        .sType = VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT,
        .buffer = mem.device,
        .offset = mem.offset,
        .size = sizes.micromapSize,
        .type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT,
    };
    check(vkCreateMicromapEXT(ctx.device, &ci, nullptr, &out->handle));
    out->build.dstMicromap = out->handle;

    auto idx16 = map.header.indices.size == tri_count * sizeof(u16);
    out->link = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT,
        .indexType = idx16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32,
        .indexBuffer = {.deviceAddress = base + map.header.indices.offset},
        .indexStride = idx16 ? sizeof(u16) : sizeof(u32),
        .usageCountsCount = u32(out->link_usages.size()),
        .pUsageCounts = out->link_usages.data(),
        .micromap = out->handle,
    };
    return out;
}

auto blas::data::release(vkctx& ctx) noexcept -> void {
    if (handle) vkDestroyAccelerationStructureKHR(ctx.device, handle, nullptr);
    if (storage_bda) vkbuf::free(storage_bda);
    if (omm) {
        omm->release(ctx);
        omm.reset();
    }
    handle = VK_NULL_HANDLE;
    storage_bda = 0;
}

auto blas::data::allocate(vkctx& ctx, u32 prim_count) noexcept -> void {
    auto bi = VkAccelerationStructureBuildGeometryInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
        .flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
        .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
        .geometryCount = 1,
        .pGeometries = &geometry,
    };
    auto sizes = VkAccelerationStructureBuildSizesInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR,
    };
    vkGetAccelerationStructureBuildSizesKHR(
        ctx.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
        &bi, &prim_count, &sizes
    );

    auto mem = vkbuf::create(sizes.accelerationStructureSize, 256uz, heap::device);
    storage_bda = mem.bda;
    scratch_size = sizes.buildScratchSize;

    auto ci = VkAccelerationStructureCreateInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
        .buffer = mem.device,
        .offset = mem.offset,
        .size = sizes.accelerationStructureSize,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
    };
    check(vkCreateAccelerationStructureKHR(ctx.device, &ci, nullptr, &handle));

    auto dai = VkAccelerationStructureDeviceAddressInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,
        .accelerationStructure = handle,
    };
    device_addr = vkGetAccelerationStructureDeviceAddressKHR(ctx.device, &dai);
    range = {.primitiveCount = prim_count};
}

auto tlas::data::release(vkctx& ctx) noexcept -> void {
    if (handle) vkDestroyAccelerationStructureKHR(ctx.device, handle, nullptr);
    if (storage_bda) vkbuf::free(storage_bda);
    if (inst_bda) vkbuf::free(inst_bda);
    if (records_bda) vkbuf::free(records_bda);
    handle = VK_NULL_HANDLE;
    storage_bda = 0;
    inst_bda = 0;
    records_bda = 0;
}

namespace vkacc {

struct blas_pool final {
    auto static constexpr cap = 65536uz;
    std::array<std::unique_ptr<blas::data>, cap> slots{};
    bitset<cap> bits{};

    auto get(u32 idx) noexcept -> blas::data*;
    auto publish(vkctx& ctx, u32& idx, std::unique_ptr<blas::data> next) noexcept -> void;
    auto destroy(vkctx& ctx, u32& idx) noexcept -> void;
    auto clear(vkctx& ctx) noexcept -> void;
};

struct tlas_pool final {
    auto static constexpr cap = 64uz;
    u64 records_bda = 0;
    u64* records = nullptr;
    std::array<std::unique_ptr<tlas::data>, cap> slots{};
    bitset<cap> bits{};

    auto init(vkctx& ctx) noexcept -> void;
    auto get(u32 idx) noexcept -> tlas::data*;
    auto destroy(vkctx& ctx, u32& idx) noexcept -> void;
    auto clear(vkctx& ctx) noexcept -> void;
};

struct pool final {
    blas_pool blas{};
    tlas_pool tlas{};
};

namespace {

auto storage = std::unique_ptr<pool>{};

}

auto blas_pool::get(u32 idx) noexcept -> blas::data* {
    if (idx >= cap || !slots[idx]) abort("invalid vulkan blas: {}", idx);
    return slots[idx].get();
}

auto blas_pool::publish(vkctx& ctx, u32& idx, std::unique_ptr<blas::data> next) noexcept -> void {
    if (idx == maxv<u32>) {
        idx = bits.take();
        slots[idx] = std::move(next);
        return;
    }
    if (idx >= cap) abort("updating invalid vulkan blas: {}", idx);
    auto old = std::exchange(slots[idx], std::move(next));
    if (!old) abort("updating invalid vulkan blas: {}", idx);
    old->release(ctx);
}

auto blas_pool::destroy(vkctx& ctx, u32& idx) noexcept -> void {
    if (idx == maxv<u32>) return;
    if (idx >= cap) abort("destroying invalid vulkan blas: {}", idx);
    auto dead = std::move(slots[idx]);
    if (!dead) abort("destroying invalid vulkan blas: {}", idx);
    dead->release(ctx);
    dead.reset();
    bits.put(idx);
    idx = maxv<u32>;
}

auto blas_pool::clear(vkctx& ctx) noexcept -> void {
    for (auto& e : slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
}

auto tlas_pool::init(vkctx& ctx) noexcept -> void {
    bits.limit = std::min(u32(cap), ctx.tlas_cap);
    auto align = std::max(16uz, usize(ctx.device_props.limits.minStorageBufferOffsetAlignment));
    auto size = cap * sizeof(u64);
    auto mem = vkbuf::create(ctx, size, align, heap::coherent);
    std::memset(mem.mapped, 0, size);
    records_bda = mem.bda;
    records = (u64*)mem.mapped;

    auto bi = VkDescriptorBufferInfo{
        .buffer = mem.device,
        .offset = mem.offset,
        .range = size,
    };
    auto write = VkWriteDescriptorSet{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = ctx.descriptor_set,
        .dstBinding = 4,
        .dstArrayElement = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &bi,
    };
    vkUpdateDescriptorSets(ctx.device, 1, &write, 0, nullptr);
}

auto tlas_pool::get(u32 idx) noexcept -> tlas::data* {
    if (idx >= cap || !slots[idx]) abort("invalid vulkan tlas: {}", idx);
    return slots[idx].get();
}

auto tlas_pool::destroy(vkctx& ctx, u32& idx) noexcept -> void {
    if (idx == maxv<u32>) return;
    if (idx >= cap) abort("destroying invalid vulkan tlas: {}", idx);
    auto dead = std::move(slots[idx]);
    if (!dead) abort("destroying invalid vulkan tlas: {}", idx);
    records[idx] = 0;
    dead->release(ctx);
    dead.reset();
    bits.put(idx);
    idx = maxv<u32>;
}

auto tlas_pool::clear(vkctx& ctx) noexcept -> void {
    for (auto& e : slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
    if (records_bda) vkbuf::free(records_bda);
    records_bda = 0;
    records = nullptr;
}

}

namespace omm {

auto support() noexcept -> bool {
    return context::instance().impl->omm_supported;
}

}

namespace vkacc {

auto init(vkctx& ctx) noexcept -> void {
    storage = std::make_unique<pool>();
    storage->tlas.init(ctx);
    ctx.accels = storage.get();
}

auto hit_group(std::string_view key) noexcept -> uptr {
    auto& groups = context::instance().impl->hit_groups;
    auto it = groups.find(std::string{key});
    if (it == groups.end()) abort("unknown vulkan hit group: {}", key);
    return uptr(it->second);
}

auto clear(vkctx& ctx) noexcept -> void {
    if (!ctx.accels) return;
    ctx.accels->tlas.clear(ctx);
    ctx.accels->blas.clear(ctx);
    storage.reset();
    ctx.accels = nullptr;
}

}

struct accelenc::contents final {
    recorder* r;
};

auto blas::destroy() noexcept -> void {
    auto& ctx = *context::instance().impl;
    ctx.accels->blas.destroy(ctx, idx);
}

auto blas::update(span<bufv<fv3>> vertices, span<bufv<uv3>> indices, omm::map const& micromap) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto next = std::make_unique<blas::data>();

    next->geometry = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR,
        .geometry = {
            .triangles = {
                .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR,
                .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT,
                .vertexData = {.deviceAddress = u64(vertices.buffer)},
                .vertexStride = sizeof(fv3),
                .maxVertex = vertices.size > 0 ? u32(vertices.size - 1) : 0u,
                .indexType = VK_INDEX_TYPE_UINT32,
                .indexData = {.deviceAddress = u64(indices.buffer)},
            },
        },
        .flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR,
    };

    if (auto omm = omm_data::create(ctx, micromap, indices.size)) {
        next->geometry.geometry.triangles.pNext = &omm->link;
        next->omm = std::move(omm);
    }
    next->allocate(ctx, u32(indices.size));
    ctx.accels->blas.publish(ctx, idx, std::move(next));
}

auto blas::update(span<bufv<Bounding_Box>> boxes) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto next = std::make_unique<blas::data>();

    next->geometry = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_AABBS_KHR,
        .geometry = {
            .aabbs = {
                .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR,
                .data = {.deviceAddress = u64(boxes.buffer)},
                .stride = sizeof(Bounding_Box),
            },
        },
        .flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR,
    };

    next->allocate(ctx, u32(boxes.size));
    ctx.accels->blas.publish(ctx, idx, std::move(next));
}

auto tlas::destroy() noexcept -> void {
    auto& ctx = *context::instance().impl;
    ctx.accels->tlas.destroy(ctx, idx);
}

auto tlas::update(std::span<instance const> instances) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.accels;
    auto count = instances.size();
    if (count == 0) return;

    auto slot = idx;
    if (slot == maxv<u32>) {
        slot = p.tlas.bits.take();
    } else if (slot >= vkacc::tlas_pool::cap || !p.tlas.slots[slot]) {
        abort("updating invalid vulkan tlas: {}", slot);
    }

    auto next = std::make_unique<tlas::data>();
    auto inst_mem = vkbuf::create(count * sizeof(VkAccelerationStructureInstanceKHR), 16uz, heap::coherent);
    next->inst_bda = inst_mem.bda;
    auto* inst_dst = (VkAccelerationStructureInstanceKHR*)inst_mem.mapped;

    auto rec_mem = vkbuf::create(count * sizeof(u64), 16uz, heap::coherent);
    next->records_bda = rec_mem.bda;
    auto* rec_dst = (u64*)rec_mem.mapped;

    for (auto i = 0uz; i < count; ++i) {
        auto& in = instances[i];
        auto* be = p.blas.get(in.geometry.idx);
        auto flags = VkGeometryInstanceFlagsKHR(VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR);
        if (in.intersect == 0) flags |= VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
        auto inst = VkAccelerationStructureInstanceKHR{
            .instanceCustomIndex = slot & 0x00ffffffu,
            .mask = in.mask,
            .instanceShaderBindingTableRecordOffset = u32(in.intersect) & 0x00ffffffu,
            .flags = flags,
            .accelerationStructureReference = be->device_addr,
        };
        std::memcpy(inst.transform.matrix, &in.transform, sizeof(inst.transform.matrix));
        inst_dst[i] = inst;
        rec_dst[i] = u64(uptr(in.data));
    }

    next->geometry = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
        .geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR,
        .geometry = {
            .instances = {
                .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,
                .arrayOfPointers = VK_FALSE,
                .data = {.deviceAddress = inst_mem.bda},
            },
        },
    };
    auto bi = VkAccelerationStructureBuildGeometryInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
        .flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
        .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
        .geometryCount = 1,
        .pGeometries = &next->geometry,
    };
    auto prim_count = u32(count);
    auto sizes = VkAccelerationStructureBuildSizesInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR,
    };
    vkGetAccelerationStructureBuildSizesKHR(
        ctx.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
        &bi, &prim_count, &sizes
    );

    auto mem = vkbuf::create(sizes.accelerationStructureSize, 256uz, heap::device);
    next->storage_bda = mem.bda;
    next->scratch_size = sizes.buildScratchSize;
    next->range = {.primitiveCount = prim_count};

    auto ci = VkAccelerationStructureCreateInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
        .buffer = mem.device,
        .offset = mem.offset,
        .size = sizes.accelerationStructureSize,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
    };
    check(vkCreateAccelerationStructureKHR(ctx.device, &ci, nullptr, &next->handle));

    auto* raw = next.get();
    auto old = std::exchange(p.tlas.slots[slot], std::move(next));
    idx = slot;
    p.tlas.records[slot] = raw->records_bda;

    auto as_write = VkWriteDescriptorSetAccelerationStructureKHR{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
        .accelerationStructureCount = 1,
        .pAccelerationStructures = &raw->handle,
    };
    auto write = VkWriteDescriptorSet{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext = &as_write,
        .dstSet = ctx.descriptor_set,
        .dstBinding = 2,
        .dstArrayElement = idx,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
    };
    vkUpdateDescriptorSets(ctx.device, 1, &write, 0, nullptr);
    if (old) old->release(ctx);
}

auto tlas::operator()(Ray const&, fv2 const&, u8, bool) const noexcept -> hit {
    abort("vulkan tlas trace not supported on host");
    return {};
}

accelenc::accelenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

accelenc::~accelenc() noexcept {
    vkcmd::barrier(
        impl->r->impl->cmd,
        VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
        VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
        VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_MEMORY_READ_BIT
    );
}

auto accelenc::build(blas target) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.accels;
    auto cmd = impl->r->impl->cmd;
    auto scratch_align = std::max(256uz, usize(ctx.accel_props.minAccelerationStructureScratchOffsetAlignment));
    auto* e = p.blas.get(target.idx);

    if (e->omm) {
        auto omm_scratch = vkbuf::create(std::max(e->omm->scratch_size, 256uz), scratch_align, heap::device);
        auto bi = e->omm->build;
        bi.scratchData.deviceAddress = omm_scratch.bda;
        vkCmdBuildMicromapsEXT(cmd, 1, &bi);
        vkcmd::barrier(
            cmd,
            VK_PIPELINE_STAGE_2_MICROMAP_BUILD_BIT_EXT, VK_ACCESS_2_MICROMAP_WRITE_BIT_EXT,
            VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_MICROMAP_READ_BIT_EXT
        );
        auto sbda = omm_scratch.bda;
        vkcmd::retain(*impl->r, [sbda]() noexcept { vkbuf::free(sbda); });
    }

    auto scratch = vkbuf::create(std::max(e->scratch_size, 256uz), scratch_align, heap::device);
    auto bi = VkAccelerationStructureBuildGeometryInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
        .flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
        .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
        .dstAccelerationStructure = e->handle,
        .geometryCount = 1,
        .pGeometries = &e->geometry,
        .scratchData = {.deviceAddress = scratch.bda},
    };
    auto* range_ptr = &e->range;
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bi, &range_ptr);
    auto sbda = scratch.bda;
    vkcmd::retain(*impl->r, [sbda]() noexcept { vkbuf::free(sbda); });
}

auto accelenc::build(tlas target) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.accels;
    auto cmd = impl->r->impl->cmd;
    auto scratch_align = std::max(256uz, usize(ctx.accel_props.minAccelerationStructureScratchOffsetAlignment));
    auto* e = p.tlas.get(target.idx);

    auto scratch = vkbuf::create(std::max(e->scratch_size, 256uz), scratch_align, heap::device);
    auto bi = VkAccelerationStructureBuildGeometryInfoKHR{
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
        .type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
        .flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
        .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
        .dstAccelerationStructure = e->handle,
        .geometryCount = 1,
        .pGeometries = &e->geometry,
        .scratchData = {.deviceAddress = scratch.bda},
    };
    auto* range_ptr = &e->range;
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bi, &range_ptr);
    auto sbda = scratch.bda;
    vkcmd::retain(*impl->r, [sbda]() noexcept { vkbuf::free(sbda); });
}

}
