#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/backend/context.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace mttr::core::mtlbuf {

struct range final {
    usize offset = 0;
    usize size = 0;
};

struct chunk final {
    MTL::Buffer* device = nullptr;
    u64 bda = 0;
    byte* mapped = nullptr;

    usize size = 0;
    bool shared = false;
    bool dedicated = false;
    std::mutex mutex{};
    std::vector<range> free{};
    std::unordered_map<usize, usize> sizes{};

    auto take(usize n, usize alignment) noexcept -> std::optional<usize>;
    auto put(usize offset) noexcept -> void;
    auto offset(u64 addr, bool from_host) const noexcept -> std::optional<usize>;
    auto release(mtlctx& ctx) noexcept -> void;
};

struct pool final {
    auto static constexpr cap = 1024uz;
    auto static constexpr chunk_size = 64uz * 1024 * 1024;
    std::mutex mutex{};
    std::array<std::atomic<chunk*>, cap> slots{};
    std::atomic<usize> count{0};
    std::vector<std::unique_ptr<chunk>> owned{};

    auto create(mtlctx& ctx, usize size, bool shared, bool dedicated, usize alloc_size) noexcept -> chunk*;
    auto find(u64 addr, bool host) const noexcept -> std::tuple<chunk*, usize, usize>;
};

namespace {

auto storage = std::unique_ptr<pool>{};

auto alignup(usize v, usize a) noexcept -> usize {
    return (v + a - 1) / a * a;
}

auto allocate(mtlctx& ctx, usize size, bool shared) noexcept -> std::tuple<MTL::Buffer*, u64, byte*> {
    auto opts = shared ? MTL::ResourceStorageModeShared : MTL::ResourceStorageModePrivate;
    auto* buf = mtl::check(ctx.device->newBuffer(size, opts), "metal buffer allocation");
    ctx.add(buf);
    auto* mapped = shared ? (byte*)buf->contents() : nullptr;
    return {buf, buf->gpuAddress(), mapped};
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
    if (sit == sizes.end()) abort("freeing unknown metal buffer: {:#x}", bda + offset);
    auto [_, n] = *sit;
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

auto chunk::release(mtlctx& ctx) noexcept -> void {
    if (device) {
        ctx.remove(device);
        device->release();
    }
    device = nullptr;
    mapped = nullptr;
    bda = 0;
}

auto pool::create(mtlctx& ctx, usize size, bool shared, bool dedicated, usize alloc_size) noexcept -> chunk* {
    auto c = std::make_unique<chunk>();
    c->size = size;
    c->shared = shared;
    c->dedicated = dedicated;
    if (size > alloc_size) c->free = {{alloc_size, size - alloc_size}};
    c->sizes[0] = alloc_size;
    std::tie(c->device, c->bda, c->mapped) = allocate(ctx, size, shared);

    auto* ptr = c.get();
    auto lock = std::scoped_lock{mutex};
    auto n = count.load(std::memory_order::relaxed);
    auto idx = n;
    for (auto i = 0uz; i < n; ++i)
        if (!slots[i].load(std::memory_order::relaxed)) {
            idx = i;
            break;
        }
    if (idx >= cap) abort("metal buffer chunk capacity exceeded");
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

auto init(mtlctx& ctx) noexcept -> void {
    storage = std::make_unique<pool>();
    ctx.buffers = storage.get();
}

auto clear(mtlctx& ctx) noexcept -> void {
    if (!ctx.buffers) return;
    auto* p = ctx.buffers;
    for (auto& c : p->owned) c->release(ctx);
    for (auto& s : p->slots) s.store(nullptr, std::memory_order::relaxed);
    p->count.store(0, std::memory_order::relaxed);
    storage.reset();
    ctx.buffers = nullptr;
}

auto create(mtlctx& ctx, usize size, usize alignment, heap h) noexcept -> slice {
    if (size == 0) return {};
    auto& p = *ctx.buffers;
    alignment = std::max(alignment, 16uz);

    auto shared = h != heap::device;
    auto* c = (chunk*)nullptr;
    auto off = 0uz;
    if (size <= pool::chunk_size) {
        auto n = p.count.load(std::memory_order::acquire);
        for (auto i = 0uz; i < n; ++i) {
            auto* item = p.slots[i].load(std::memory_order::acquire);
            if (!item || item->dedicated || item->shared != shared) continue;
            if (auto found = item->take(size, alignment)) {
                c = item;
                off = *found;
                break;
            }
        }
        if (!c) c = p.create(ctx, pool::chunk_size, shared, false, size);
    } else {
        c = p.create(ctx, alignup(size, 4096uz), shared, true, size);
    }

    return {c->device, off, c->bda + off, c->mapped ? c->mapped + off : nullptr};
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
    if (!s || !s.mapped) abort("metal buffer is not host mapped: {:#x}", addr);
    return (void*)s.mapped;
}

auto unmap(u64 addr) noexcept -> u64 {
    auto s = locate(addr, heap::host);
    if (!s) abort("unknown metal buffer address: {:#x}", addr);
    return s.bda;
}

auto free(mtlctx& ctx, u64 addr, heap h) noexcept -> void {
    if (addr == 0) return;
    auto& p = *ctx.buffers;
    auto [c, idx, off] = p.find(addr, h == heap::host);
    if (!c) abort("freeing unknown metal buffer: {:#x}", addr);
    if (c->dedicated) {
        if (off != 0 || p.slots[idx].exchange(nullptr, std::memory_order::acq_rel) != c)
            abort("freeing unknown metal buffer: {:#x}", addr);
        c->release(ctx);
        return;
    }
    c->put(off);
}

auto free(u64 addr, heap h) noexcept -> void {
    free(*context::instance().impl, addr, h);
}

auto locate(u64 addr, heap h) noexcept -> slice {
    auto& p = *context::instance().impl->buffers;
    auto [c, _, off] = p.find(addr, h == heap::host);
    if (!c) return {};
    return {c->device, off, c->bda + off, c->mapped ? c->mapped + off : nullptr};
}

}
