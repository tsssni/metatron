#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/chrono.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/thread.hpp>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <vector>

namespace mttr::core {

namespace {

struct loaded final {
    MTL::Library* lib = nullptr;
    MTL::Function* fn = nullptr;
    u32 sbt = 0;

    auto release() noexcept -> void;
};

auto loaded::release() noexcept -> void {
    if (fn) fn->release();
    if (lib) lib->release();
    fn = nullptr;
    lib = nullptr;
}

}

context::contents::contents() noexcept {
    auto pool = mtl::autorelease{};
    init_device();
    init_heap();
    mtlbuf::init(*this);
    mtlimg::init(*this);
    mtlacc::init(*this);
    init_cache();
    init_pipelines();
    commit();
}

context::contents::~contents() noexcept {
    if (!device) return;
    auto pool = mtl::autorelease{};
    if (cache) {
        auto dir = filesystem::instance().cache;
        if (!dir.empty()) {
            std::filesystem::create_directories(dir);
            auto path = (dir / "pipeline.mtlarc").string();
            auto* url = NS::URL::fileURLWithPath(NS::String::string(path.c_str(), NS::UTF8StringEncoding));
            auto* err = (NS::Error*)nullptr;
            cache->serializeToURL(url, &err);
        }
    }
    for (auto& [_, p] : raygens) {
        if (p.vft) {
            remove(p.vft);
            p.vft->release();
        }
        if (p.ift) {
            remove(p.ift);
            p.ift->release();
        }
        if (p.pipeline) p.pipeline->release();
    }
    for (auto& [_, p] : kernels)
        if (p.pipeline) p.pipeline->release();
    raygens.clear();
    kernels.clear();

    mtlacc::clear(*this);
    mtlimg::clear(*this);
    mtlbuf::clear(*this);

    auto release_buf = [&](MTL::Buffer*& buf) {
        if (!buf) return;
        remove(buf);
        buf->release();
        buf = nullptr;
    };
    release_buf(heap_buf);
    release_buf(sampled_buf);
    release_buf(storage_buf);
    release_buf(tlas_buf);
    release_buf(records_buf);
    sampled_ids = nullptr;
    storage_ids = nullptr;
    tlas_ids = nullptr;
    records = nullptr;

    if (sampler) {
        sampler->release();
        sampler = nullptr;
    }
    if (cache) {
        cache->release();
        cache = nullptr;
    }
    if (residency) {
        residency->endResidency();
        residency->release();
        residency = nullptr;
    }
    device->release();
    device = nullptr;
}

auto context::contents::add(MTL::Allocation const* alloc) noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    residency->addAllocation(alloc);
    dirty = true;
}

auto context::contents::remove(MTL::Allocation const* alloc) noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    residency->removeAllocation(alloc);
    dirty = true;
}

auto context::contents::commit() noexcept -> void {
    auto lock = std::scoped_lock{mutex};
    if (!dirty) return;
    residency->commit();
    dirty = false;
}

auto context::contents::init_device() noexcept -> void {
    device = MTL::CreateSystemDefaultDevice();
    if (!device) abort("no metal device found");
    if (!device->supportsFamily(MTL::GPUFamilyMetal3)) abort("metal 3 is not supported on this device");
    if (!device->supportsRaytracing()) abort("metal raytracing is not supported on this device");
    if (device->argumentBuffersSupport() != MTL::ArgumentBuffersTier2)
        abort("metal tier 2 argument buffers are not supported on this device");
    if (!device->hasUnifiedMemory()) abort("metal unified memory is required");

    auto* desc = MTL::ResidencySetDescriptor::alloc()->init();
    desc->setInitialCapacity(256);
    auto* err = (NS::Error*)nullptr;
    residency = mtl::check(device->newResidencySet(desc, &err), err, "metal residency set");
    desc->release();
    residency->requestResidency();
}

auto context::contents::init_heap() noexcept -> void {
    auto* sd = MTL::SamplerDescriptor::alloc()->init();
    sd->setMinFilter(MTL::SamplerMinMagFilterLinear);
    sd->setMagFilter(MTL::SamplerMinMagFilterLinear);
    sd->setMipFilter(MTL::SamplerMipFilterLinear);
    sd->setSAddressMode(MTL::SamplerAddressModeRepeat);
    sd->setTAddressMode(MTL::SamplerAddressModeRepeat);
    sd->setRAddressMode(MTL::SamplerAddressModeRepeat);
    sd->setMaxAnisotropy(16);
    sd->setLodMinClamp(0.f);
    sd->setLodMaxClamp(high<f32>);
    sd->setNormalizedCoordinates(true);
    sd->setSupportArgumentBuffers(true);
    sampler = mtl::check(device->newSamplerState(sd), "metal sampler state");
    sd->release();

    auto make_table = [&](usize bytes) {
        auto* buf = mtl::check(device->newBuffer(bytes, MTL::ResourceStorageModeShared), "metal heap table buffer");
        std::memset(buf->contents(), 0, bytes);
        add(buf);
        return buf;
    };

    sampled_buf = make_table(usize(sampled_cap) * sizeof(MTL::ResourceID));
    storage_buf = make_table(usize(storage_cap) * sizeof(MTL::ResourceID));
    tlas_buf = make_table(usize(tlas_cap) * sizeof(MTL::ResourceID));
    records_buf = make_table(usize(tlas_cap) * sizeof(u64));
    heap_buf = make_table(sizeof(mtl::heap_table));

    sampled_ids = (MTL::ResourceID*)sampled_buf->contents();
    storage_ids = (MTL::ResourceID*)storage_buf->contents();
    tlas_ids = (MTL::ResourceID*)tlas_buf->contents();
    records = (u64*)records_buf->contents();

    auto* tbl = (mtl::heap_table*)heap_buf->contents();
    *tbl = {
        .sampled = sampled_buf->gpuAddress(),
        .storage = storage_buf->gpuAddress(),
        .tlas = tlas_buf->gpuAddress(),
        .records = records_buf->gpuAddress(),
        .sampler = sampler->gpuResourceID(),
    };
}

auto context::contents::init_cache() noexcept -> void {
    auto* desc = MTL::BinaryArchiveDescriptor::alloc()->init();
    auto* err = (NS::Error*)nullptr;
    if (auto path = filesystem::hit("pipeline.mtlarc"); !path.empty()) {
        auto s = path.string();
        desc->setUrl(NS::URL::fileURLWithPath(NS::String::string(s.c_str(), NS::UTF8StringEncoding)));
        cache = device->newBinaryArchive(desc, &err);
    }
    if (!cache) {
        desc->setUrl(nullptr);
        err = nullptr;
        cache = device->newBinaryArchive(desc, &err);
    }
    desc->release();
}

auto context::contents::init_pipelines() noexcept -> void {
    auto clock = timer{};
    auto archives = archive::all();

    auto* opts = MTL::CompileOptions::alloc()->init();
    opts->setLanguageVersion(MTL::LanguageVersion3_2);
    opts->setMathMode(MTL::MathModeFast);

    auto load_entry = [&](archive::entry const& e) noexcept -> loaded {
        if (e.code.empty()) return {};
        auto src = std::string{(char const*)e.code.data(), e.code.size()};
        auto* err = (NS::Error*)nullptr;
        auto* lib = mtl::check(
            device->newLibrary(NS::String::string(src.c_str(), NS::UTF8StringEncoding), opts, &err),
            err, std::format("metal library {}", e.key)
        );
        auto* names = lib->functionNames();
        auto* fn = mtl::check(lib->newFunction(names->object<NS::String>(0)), "metal entry function");
        return {lib, fn, e.sbt};
    };

    auto any_entries = std::vector<archive::entry const*>{};
    auto intr_entries = std::vector<archive::entry const*>{};
    auto comp_entries = std::vector<archive::entry const*>{};
    auto rg_total = 0uz;
    for (auto* ar : archives)
        for (auto const& e : ar->entries) {
            if (e.type == archive::kind::kernel) comp_entries.push_back(&e);
            else if (e.type == archive::kind::raygen) ++rg_total;
            else if (e.type == archive::kind::anyhit) any_entries.push_back(&e);
            else if (e.type == archive::kind::intersection) intr_entries.push_back(&e);
        }

    auto anys = std::vector<loaded>{};
    auto intrs = std::vector<loaded>{};
    anys.reserve(any_entries.size());
    intrs.reserve(intr_entries.size());
    for (auto* e : any_entries) {
        hit_groups[std::string{e->key}] = 1u + u32(anys.size());
        anys.push_back(load_entry(*e));
    }
    for (auto* e : intr_entries) {
        hit_groups[std::string{e->key}] = 1u + u32(anys.size() + intrs.size());
        intrs.push_back(load_entry(*e));
    }

    auto log = tty{comp_entries.size() + rg_total};
    auto cache_arr = cache ? NS::Array::array((NS::Object const* const*)&cache, 1) : nullptr;

    auto vis_loaded = std::vector<std::vector<loaded>>{};
    vis_loaded.reserve(archives.size());
    auto tasks = std::vector<function<void() noexcept>>{};
    tasks.reserve(comp_entries.size() + rg_total);

    for (auto* ar : archives) {
        auto vis_entries = std::vector<archive::entry const*>{};
        auto rgs = std::vector<archive::entry const*>{};
        for (auto const& e : ar->entries) {
            if (e.type == archive::kind::visible) vis_entries.push_back(&e);
            else if (e.type == archive::kind::raygen) rgs.push_back(&e);
        }
        if (rgs.empty()) continue;

        std::ranges::stable_sort(rgs, [](auto* a, auto* b) { return a->deps.size() > b->deps.size(); });
        auto idx = vis_loaded.size();
        auto max_sbt = 0uz;
        for (auto* v : vis_entries) max_sbt = std::max(max_sbt, usize(v->sbt) + 1uz);
        auto vis = std::vector<loaded>(max_sbt);
        scheduler::sync_parallel(uzv1{vis_entries.size()}, [&](uzv1 id) {
            auto pool = mtl::autorelease{};
            auto* v = vis_entries[id[0]];
            vis[v->sbt] = load_entry(*v);
        });
        vis_loaded.push_back(std::move(vis));

        for (auto* rg : rgs) tasks.emplace_back([&, rg, idx]() noexcept {
            auto pool = mtl::autorelease{};
            auto entry = load_entry(*rg);
            if (!entry.fn) {
                log("Skipping empty Metal raygen {}", rg->key);
                return;
            }

            auto deps = rg->deps;
            auto linked_objs = std::vector<NS::Object const*>{};
            linked_objs.reserve(deps.size() + anys.size() + intrs.size());
            for (auto sbt : deps)
                if (vis_loaded[idx][sbt].fn) linked_objs.push_back(vis_loaded[idx][sbt].fn);
            for (auto const& a : anys)
                if (a.fn) linked_objs.push_back(a.fn);
            for (auto const& it : intrs)
                if (it.fn) linked_objs.push_back(it.fn);

            auto* desc = MTL::ComputePipelineDescriptor::alloc()->init();
            desc->setComputeFunction(entry.fn);
            desc->setMaxCallStackDepth(2);
            if (cache_arr) desc->setBinaryArchives(cache_arr);
            if (!linked_objs.empty()) {
                auto* lf = MTL::LinkedFunctions::linkedFunctions();
                lf->setFunctions(NS::Array::array(linked_objs.data(), linked_objs.size()));
                desc->setLinkedFunctions(lf);
            }

            auto* err = (NS::Error*)nullptr;
            auto* pso = mtl::check(
                device->newComputePipelineState(desc, MTL::PipelineOptionNone, nullptr, &err),
                err, "metal raygen pipeline"
            );
            if (cache) {
                auto lock = std::scoped_lock{mutex};
                err = nullptr;
                cache->addComputePipelineFunctions(desc, &err);
            }
            desc->release();
            entry.release();

            auto* vft = (MTL::VisibleFunctionTable*)nullptr;
            auto vcount = deps.empty() ? 0u : deps.back() + 1u;
            if (vcount > 0u) {
                auto* vd = MTL::VisibleFunctionTableDescriptor::visibleFunctionTableDescriptor();
                vd->setFunctionCount(vcount);
                vft = mtl::check(pso->newVisibleFunctionTable(vd), "metal visible function table");
                for (auto sbt : deps)
                    if (vis_loaded[idx][sbt].fn)
                        vft->setFunction(pso->functionHandle(vis_loaded[idx][sbt].fn), sbt);
                add(vft);
            }

            auto* id = MTL::IntersectionFunctionTableDescriptor::intersectionFunctionTableDescriptor();
            id->setFunctionCount(1uz + anys.size() + intrs.size());
            auto* ift = mtl::check(pso->newIntersectionFunctionTable(id), "metal intersection function table");
            ift->setOpaqueTriangleIntersectionFunction(
                MTL::IntersectionFunctionSignatureInstancing | MTL::IntersectionFunctionSignatureTriangleData,
                0
            );
            for (auto j = 0uz; j < anys.size(); ++j)
                if (anys[j].fn) ift->setFunction(pso->functionHandle(anys[j].fn), 1uz + j);
            for (auto j = 0uz; j < intrs.size(); ++j)
                if (intrs[j].fn) ift->setFunction(pso->functionHandle(intrs[j].fn), 1uz + anys.size() + j);
            ift->setBuffer(heap_buf, 0, 0);
            add(ift);

            auto lock = std::unique_lock{mutex};
            subgroup_size = std::max(1u, u32(pso->threadExecutionWidth()));
            raygens[std::string{rg->key}] = {pso, vft, ift, {8u, 8u, 1u}};
            lock.unlock();
            log("Building Metal pipeline {}", rg->key);
        });
    }

    for (auto* e : comp_entries) tasks.emplace_back([&, e]() noexcept {
        auto pool = mtl::autorelease{};
        auto entry = load_entry(*e);
        if (!entry.fn) {
            log("Skipping empty Metal kernel {}", e->key);
            return;
        }
        auto* desc = MTL::ComputePipelineDescriptor::alloc()->init();
        desc->setComputeFunction(entry.fn);
        if (e->dim == 1) desc->setThreadGroupSizeIsMultipleOfThreadExecutionWidth(true);
        if (cache_arr) desc->setBinaryArchives(cache_arr);

        auto* err = (NS::Error*)nullptr;
        auto* pso = mtl::check(
            device->newComputePipelineState(desc, MTL::PipelineOptionNone, nullptr, &err),
            err, "metal compute pipeline"
        );
        auto width = std::max(1u, u32(pso->threadExecutionWidth()));
        auto local = e->dim == 1 ? uv3{width, 1u, 1u} : (e->dim == 2 ? uv3{8u, 8u, 1u} : uv3{4u, 4u, 4u});
        auto lock = std::unique_lock{mutex};

        if (cache) {
            err = nullptr;
            cache->addComputePipelineFunctions(desc, &err);
        }
        subgroup_size = width;
        kernels[std::string{e->key}] = {pso, e->dim, local};

        lock.unlock();
        desc->release();
        entry.release();
        log("Building Metal pipeline {}", e->key);
    });

    scheduler::sync_parallel(uzv1{tasks.size()}, [&](uzv1 id) {
        tasks[id[0]]();
    });

    for (auto& vis : vis_loaded)
        for (auto& v : vis) v.release();
    for (auto& a : anys) a.release();
    for (auto& it : intrs) it.release();
    opts->release();
    log.finish();
}

context::context() noexcept
: impl(std::make_unique<contents>()) {
    scheduler::instance();
}

context::~context() noexcept = default;

auto context::init() noexcept -> void {
    context::instance();
}

template struct singleton<context>;

}
