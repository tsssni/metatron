#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/print.hpp>
#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <vulkan/vulkan_core.h>

namespace mttr::core::mtl {

struct autorelease final {
    NS::AutoreleasePool* pool = NS::AutoreleasePool::alloc()->init();

    autorelease() noexcept = default;
    ~autorelease() noexcept;
    autorelease(autorelease const&) = delete;
    auto operator=(autorelease const&) -> autorelease& = delete;
};

inline autorelease::~autorelease() noexcept { pool->release(); }

struct alignas(8) heap_table final {
    u64 sampled = 0;
    u64 storage = 0;
    u64 tlas = 0;
    u64 records = 0;
    MTL::ResourceID sampler{};
};

auto inline check(NS::Error const* err, std::string_view what = "metal error") noexcept -> void {
    if (!err) return;
    auto* desc = err->localizedDescription();
    abort("{}: {}", what, desc ? desc->utf8String() : "unknown error");
}

template<typename T>
auto inline check(T* ptr, NS::Error const* err, std::string_view what = "metal error") noexcept -> T* {
    if (!ptr) {
        if (err) check(err, what);
        abort("{}: null object", what);
    }
    return ptr;
}

template<typename T>
auto inline check(T* ptr, std::string_view what = "metal error") noexcept -> T* {
    if (!ptr) abort("{}: null object", what);
    return ptr;
}

}
