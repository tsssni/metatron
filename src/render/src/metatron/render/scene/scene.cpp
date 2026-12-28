#include <metatron/render/scene/scene.hpp>
#include <metatron/core/math/graph.hpp>
#include <ranges>
#include <tuple>

namespace mttr::render {

auto Scene::entries() noexcept -> std::vector<Entry>& {
    auto static list = std::vector<Entry>{};
    return list;
}

auto Scene::layer() const noexcept -> u32 {
    return u32(layers.size());
}

auto Scene::hook(u32 layer, Hook cb) noexcept -> void {
    hooks[layer].push_back(std::move(cb));
}

auto Scene::load(core::path const& path, std::span<Record const> extra) noexcept -> void {
    core::filesystem::push(path);
    bins.clear();
    layers.clear();
    syncs.clear();
    auto records = std::vector<Record>{};
    core::json::load(path / "scene.json", records);
    for (auto& r : records) bins[r.type].push_back(std::move(r));
    for (auto& r : extra) bins[r.type].push_back(r);

    auto& all = entries();
    auto groups = std::unordered_map<std::type_index, std::tuple<Entry const*, std::vector<std::string_view>>>{};
    for (auto& e : all) {
        if (auto it = bins.find(e.name); it != bins.end()) {
            auto& [_, list] = *it;
            if (list.empty()) continue;
            auto& [entry, entities] = groups[e.id];
            entry = &e;
            entities.append_range(list | std::views::transform(&Record::entity));
        }
    }

    auto reserved = std::unordered_map<std::type_index, core::span<twinv<byte>>>{};
    for (auto& [id, item] : groups) {
        auto& [entry, entities] = item;
        reserved[id] = entry->reserve(*this, entities);
    }

    for (auto& wave : core::topological_sort(all, &Entry::id, &Entry::deps)) {
        auto layer = std::vector<Entry const*>{};
        auto sync = std::vector<core::span<twinv<byte>>>{};
        layer.reserve(wave.size());
        for (auto i : wave) {
            auto* e = &all[i];
            layer.push_back(e);
            if (auto it = reserved.find(e->id); it != reserved.end()) {
                auto [_, s] = *it;
                sync.push_back(s);
                reserved.erase(it);
            }
        }
        layers.push_back(std::move(layer));
        syncs.push_back(std::move(sync));
    }
}

auto Scene::parse(u32 layer, External const& ext) noexcept -> void {
    auto tasks = std::vector<std::tuple<Entry const*, Record const*>>{};
    for (auto* e : layers[layer]) {
        auto ready = true;
        for (auto& req : e->externals) {
            if (!ext.contains(req)) {
                ready = false;
                break;
            }
        }
        if (!ready) continue;
        if (auto it = bins.find(e->name); it != bins.end()) {
            auto& [_, list] = *it;
            tasks.append_range(list | std::views::transform([&](auto const& r) { return std::tuple{e, &r}; }));
        }
    }
    if (!tasks.empty()) {
        core::scheduler::sync_parallel(uzv1{tasks.size()}, [&](auto idx) {
            auto [i] = idx;
            auto [e, r] = tasks[i];
            e->parser(*this, r->entity, r->serialized.str, ext, e->defaults);
        });
    }
    if (auto it = hooks.find(layer); it != hooks.end())
        for (auto& [_, list] = *it; auto& cb : list) cb(*this);
}

auto Scene::synchronize(u32 layer, core::recorder& recorder) noexcept -> void {
    auto enc = core::memonc{recorder};
    for (auto& s : syncs[layer]) enc.synchronize(s);
}

}
