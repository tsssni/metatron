#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/infra/lib.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/stl/print.hpp>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace mttr::core {

struct context::contents final {
    MTL::Device* device = nullptr;
    MTL::ResidencySet* residency = nullptr;
    MTL::SamplerState* sampler = nullptr;
    MTL::BinaryArchive* cache = nullptr;

    MTL::Buffer* heap_buf = nullptr;
    MTL::Buffer* sampled_buf = nullptr;
    MTL::Buffer* storage_buf = nullptr;
    MTL::Buffer* tlas_buf = nullptr;
    MTL::Buffer* records_buf = nullptr;

    MTL::ResourceID* sampled_ids = nullptr;
    MTL::ResourceID* storage_ids = nullptr;
    MTL::ResourceID* tlas_ids = nullptr;
    u64* records = nullptr;

    u32 subgroup_size = 32;
    u32 sampled_cap = 65536;
    u32 storage_cap = 65536;
    u32 tlas_cap = 64;

    std::mutex mutex{};
    bool dirty = false;

    mtlbuf::pool* buffers = nullptr;
    mtlimg::pool* images = nullptr;
    mtlacc::pool* accels = nullptr;

    std::unordered_map<std::string, u32> hit_groups{};
    std::unordered_map<std::string, kernel> kernels{};
    std::unordered_map<std::string, raygen> raygens{};

    contents() noexcept;
    ~contents() noexcept;

    auto add(MTL::Allocation const* alloc) noexcept -> void;
    auto remove(MTL::Allocation const* alloc) noexcept -> void;
    auto commit() noexcept -> void;

private:
    auto init_device() noexcept -> void;
    auto init_heap() noexcept -> void;
    auto init_cache() noexcept -> void;
    auto init_pipelines() noexcept -> void;
};

}
