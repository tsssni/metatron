#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/backend/context.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mttr::core::vkbuf {

struct range final {
    usize offset = 0;
    usize size = 0;
};

struct chunk final {
    VkBuffer device = VK_NULL_HANDLE;
    VmaAllocation dalloc = VK_NULL_HANDLE;
    u64 bda = 0;

    VkBuffer host = VK_NULL_HANDLE;
    VmaAllocation halloc = VK_NULL_HANDLE;
    byte* mapped = nullptr;

    usize size = 0;
    heap kind = heap::device;
    bool dedicated = false;
    std::mutex mutex{};
    std::vector<range> free{};
    std::unordered_map<usize, usize> sizes{};

    auto take(usize n, usize alignment) noexcept -> std::optional<usize>;
    auto put(usize offset) noexcept -> void;
    auto offset(u64 addr, bool from_host) const noexcept -> std::optional<usize>;
    auto release(vkctx& ctx) noexcept -> void;
};

struct pool final {
    auto static constexpr cap = 1024uz;
    auto static constexpr chunk_size = 64uz * 1024 * 1024;
    std::mutex mutex{};
    std::array<std::atomic<chunk*>, cap> slots{};
    std::atomic<usize> count{0};
    std::vector<std::unique_ptr<chunk>> owned{};

    auto create(vkctx& ctx, usize size, heap h, bool dedicated, usize alloc_size) noexcept -> chunk*;
    auto find(u64 addr, bool host) const noexcept -> std::tuple<chunk*, usize, usize>;
};

namespace {

auto storage = std::unique_ptr<pool>{};

auto alignup(usize v, usize a) noexcept -> usize {
    return (v + a - 1) / a * a;
}

auto allocate(vkctx& ctx, usize size, heap h) noexcept -> std::tuple<VkBuffer, VmaAllocation, u64, byte*> {
    auto usage = VkBufferUsageFlags{0}
        | VK_BUFFER_USAGE_TRANSFER_SRC_BIT
        | VK_BUFFER_USAGE_TRANSFER_DST_BIT
        | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
        | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT
        | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR
        | VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR;
    if (ctx.omm_supported) usage |= VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT;
    if (h == heap::device) {
        usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
        if (ctx.omm_supported) usage |= VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT;
    }

    auto bi = VkBufferCreateInfo{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };

    auto ai = VmaAllocationCreateInfo{
        .minAlignment = 256uz,
    };
    switch (h) {
    case heap::device:
        ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        break;
    case heap::coherent:
        ai.flags = VmaAllocationCreateFlags{0}
            | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
            | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        ai.usage = ctx.rebar ? VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE : VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
        if (ctx.rebar)
            ai.preferredFlags = VkMemoryPropertyFlags{0}
                | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        break;
    case heap::host:
    case heap::readback:
        ai.flags = VmaAllocationCreateFlags{0}
            | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
            | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
        break;
    case heap::twin:
        abort("twin heap must be split into device and host allocations");
    }

    auto buf = VkBuffer{};
    auto alloc = VmaAllocation{};
    auto res = VmaAllocationInfo{};
    check(vmaCreateBuffer(ctx.allocator, &bi, &ai, &buf, &alloc, &res));

    auto dai = VkBufferDeviceAddressInfo{
        .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
        .buffer = buf,
    };
    return {buf, alloc, vkGetBufferDeviceAddress(ctx.device, &dai), (byte*)res.pMappedData};
}

}

auto chunk::take(usize n, usize alignment) noexcept -> std::optional<usize> {
    auto lock = std::scoped_lock{mutex};
    for (auto it = free.begin(); it != free.end(); ++it) {
        auto off = alignup(it->offset, alignment);
        auto pad = off - it->offset;
        if (it->size < pad + n) continue;
        auto tail = it->offset + it->size - (off + n);
        if (pad > 0 && tail > 0) {
            it->size = pad;
            free.insert(std::next(it), {off + n, tail});
        } else if (pad > 0) it->size = pad;
        else if (tail > 0) *it = {off + n, tail};
        else free.erase(it);
        sizes[off] = n;
        return off;
    }
    return std::nullopt;
}

auto chunk::put(usize offset) noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    auto sit = sizes.find(offset);
    if (sit == sizes.end()) abort("freeing unknown vulkan buffer: {:#x}", bda + offset);
    auto n = sit->second;
    sizes.erase(sit);
    auto it = std::ranges::lower_bound(free, offset, {}, &range::offset);
    if (it != free.begin() && std::prev(it)->offset + std::prev(it)->size == offset) {
        auto prev = std::prev(it);
        prev->size += n;
        if (it != free.end() && prev->offset + prev->size == it->offset) {
            prev->size += it->size;
            free.erase(it);
        }
        return;
    }
    if (it != free.end() && offset + n == it->offset) {
        it->offset = offset;
        it->size += n;
        return;
    }
    free.insert(it, {offset, n});
}

auto chunk::offset(u64 addr, bool from_host) const noexcept -> std::optional<usize> {
    if (from_host) {
        if (!mapped) return std::nullopt;
        auto base = u64(uptr(mapped));
        if (addr >= base && addr < base + size) return usize(addr - base);
        return std::nullopt;
    }
    if (addr >= bda && addr < bda + size) return usize(addr - bda);
    return std::nullopt;
}

auto chunk::release(vkctx& ctx) noexcept -> void {
    if (host && host != device) vmaDestroyBuffer(ctx.allocator, host, halloc);
    if (device) vmaDestroyBuffer(ctx.allocator, device, dalloc);
    device = VK_NULL_HANDLE;
    host = VK_NULL_HANDLE;
    dalloc = VK_NULL_HANDLE;
    halloc = VK_NULL_HANDLE;
}

auto pool::create(vkctx& ctx, usize size, heap h, bool dedicated, usize alloc_size) noexcept -> chunk* {
    auto c = std::make_unique<chunk>();
    c->size = size;
    c->kind = h;
    c->dedicated = dedicated;
    if (size > alloc_size) c->free = {{alloc_size, size - alloc_size}};
    c->sizes[0] = alloc_size;
    if (h == heap::twin) {
        auto* dm = (byte*)nullptr;
        std::tie(c->device, c->dalloc, c->bda, dm) = allocate(ctx, size, heap::device);
        auto hbda = u64{0};
        std::tie(c->host, c->halloc, hbda, c->mapped) = allocate(ctx, size, heap::host);
    } else {
        std::tie(c->device, c->dalloc, c->bda, c->mapped) = allocate(ctx, size, h);
        if (c->mapped) c->host = c->device;
    }
    auto* ptr = c.get();
    auto lock = std::scoped_lock{mutex};
    auto n = count.load(std::memory_order::relaxed);
    auto idx = n;
    for (auto i = 0uz; i < n; ++i)
        if (!slots[i].load(std::memory_order::relaxed)) {
            idx = i;
            break;
        }
    if (idx >= cap) abort("vulkan buffer chunk capacity exceeded");
    owned.push_back(std::move(c));
    slots[idx].store(ptr, std::memory_order::release);
    if (idx == n) count.store(n + 1, std::memory_order::release);
    return ptr;
}

auto pool::find(u64 addr, bool host) const noexcept -> std::tuple<chunk*, usize, usize> {
    auto n = count.load(std::memory_order::acquire);
    for (auto i = 0uz; i < n; ++i) {
        auto* c = slots[i].load(std::memory_order::acquire);
        if (!c) continue;
        if (auto off = c->offset(addr, host)) return {c, i, *off};
    }
    return {nullptr, maxv<usize>, 0};
}

auto init(vkctx& ctx) noexcept -> void {
    storage = std::make_unique<pool>();
    ctx.buffers = storage.get();
}

auto clear(vkctx& ctx) noexcept -> void {
    if (!ctx.buffers) return;
    auto* p = ctx.buffers;
    for (auto& c : p->owned) c->release(ctx);
    for (auto& s : p->slots) s.store(nullptr, std::memory_order::relaxed);
    p->count.store(0, std::memory_order::relaxed);
    storage.reset();
    ctx.buffers = nullptr;
}

auto create(vkctx& ctx, usize size, usize alignment, heap h) noexcept -> slice {
    if (size == 0) return {};
    auto& p = *ctx.buffers;
    alignment = std::max(alignment, 16uz);

    auto* c = (chunk*)nullptr;
    auto off = 0uz;
    if (size <= pool::chunk_size) {
        auto n = p.count.load(std::memory_order::acquire);
        for (auto i = 0uz; i < n; ++i) {
            auto* item = p.slots[i].load(std::memory_order::acquire);
            if (!item || item->dedicated || item->kind != h) continue;
            if (auto found = item->take(size, alignment)) {
                c = item;
                off = *found;
                break;
            }
        }
        if (!c) c = p.create(ctx, pool::chunk_size, h, false, size);
    } else {
        c = p.create(ctx, alignup(size, 4096uz), h, true, size);
    }

    return {c->device, c->host, off, c->bda + off, c->mapped ? c->mapped + off : nullptr};
}

auto create(usize size, usize alignment, heap h) noexcept -> slice {
    return create(*context::instance().impl, size, alignment, h);
}

auto alloc(usize size, usize alignment, heap h) noexcept -> void* {
    auto s = create(size, alignment, h);
    return h == heap::host ? (void*)s.mapped : (void*)uptr(s.bda);
}

auto map(u64 addr) noexcept -> void* {
    auto s = locate(addr);
    if (!s || !s.mapped) abort("vulkan buffer is not host mapped: {:#x}", addr);
    return (void*)s.mapped;
}

auto unmap(u64 addr) noexcept -> u64 {
    auto s = locate(addr, heap::host);
    if (!s) abort("unknown vulkan buffer address: {:#x}", addr);
    return s.bda;
}

auto free(u64 addr, heap h) noexcept -> void {
    if (addr == 0) return;
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.buffers;
    auto [c, idx, off] = p.find(addr, h == heap::host);
    if (!c) abort("freeing unknown vulkan buffer: {:#x}", addr);
    if (c->dedicated) {
        if (off != 0 || p.slots[idx].exchange(nullptr, std::memory_order::acq_rel) != c)
            abort("freeing unknown vulkan buffer: {:#x}", addr);
        c->release(ctx);
        return;
    }
    c->put(off);
}

auto locate(u64 addr, heap h) noexcept -> slice {
    auto& p = *context::instance().impl->buffers;
    auto [c, _, off] = p.find(addr, h == heap::host);
    if (!c) return {};
    return {c->device, c->host, off, c->bda + off, c->mapped ? c->mapped + off : nullptr};
}

}
