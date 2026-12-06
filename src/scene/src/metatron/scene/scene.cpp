#include <metatron/scene/scene.hpp>
#include <metatron/core/math/graph.hpp>

namespace mtt::scene {

auto Scene::entries() noexcept -> std::vector<Entry>& {
    auto static list = std::vector<Entry>{};
    return list;
}

auto Scene::hook(u32 layer, Hook cb) noexcept -> void {
    hooks[layer].push_back(std::move(cb));
}

auto Scene::load(core::path const& path, std::span<Record const> extra) noexcept -> void {
    core::filesystem::push(path);
    bins.clear();
    layers.clear();
    auto records = std::vector<Record>{};
    core::json::load(path / "scene.json", records);
    for (auto& r : records) bins[r.type].push_back(std::move(r));
    for (auto const& r : extra) bins[r.type].push_back(r);

    auto const& all = entries();
    auto groups = std::unordered_map<std::type_index, std::pair<Entry const*, std::vector<std::string_view>>>{};
    for (auto const& e : all) {
        if (auto it = bins.find(e.name); it != bins.end() && !it->second.empty()) {
            auto& [entry, entities] = groups[e.id];
            entry = &e;
            for (auto const& r : it->second)
                entities.push_back(r.entity);
        }
    }
    for (auto const& [_, item] : groups)
        item.first->reserve(*this, item.second);

    for (auto const& wave : core::topological_sort(all, &Entry::id, &Entry::deps)) {
        auto layer = std::vector<Entry const*>{};
        layer.reserve(wave.size());
        for (auto i : wave) layer.push_back(&all[i]);
        layers.push_back(std::move(layer));
    }
}

auto Scene::parse(External_Map const& ext) noexcept -> void {
    for (auto layer = 0u; layer < layers.size(); ++layer) {
        auto tasks = std::vector<std::pair<Entry const*, Record const*>>{};
        for (auto const* e : layers[layer]) {
            auto ready = true;
            for (auto const& req : e->externals) {
                if (!ext.contains(req)) {
                    ready = false;
                    break;
                }
            }
            if (!ready) continue;
            if (auto it = bins.find(e->name); it != bins.end()) {
                for (auto const& r : it->second)
                    tasks.emplace_back(e, &r);
            }
        }
        if (!tasks.empty()) {
            core::scheduler::sync_parallel(uzv1{tasks.size()}, [&](auto idx) {
                auto [i] = idx;
                auto [e, r] = tasks[i];
                e->parser(*this, r->entity, r->serialized.str, ext);
            });
        }
        if (auto it = hooks.find(layer); it != hooks.end()) {
            for (auto const& cb : it->second) cb(*this);
        }
    }
}

auto Scene::synchronize(core::recorder& recorder) noexcept -> void {
    auto enc = core::memonc{recorder};
    for (auto const& s : syncs) enc.synchronize(s);
    syncs.clear();
}

}
