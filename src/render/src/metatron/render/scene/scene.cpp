#include <metatron/render/scene/scene.hpp>
#include <metatron/core/math/graph.hpp>
#include <ranges>
#include <tuple>

namespace mtt::render {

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
    auto groups = std::unordered_map<std::type_index, std::tuple<Entry const*, std::vector<std::string_view>>>{};
    for (auto const& e : all) {
        if (auto it = bins.find(e.name); it != bins.end()) {
            auto const& [_, list] = *it;
            if (list.empty()) continue;
            auto& [entry, entities] = groups[e.id];
            entry = &e;
            entities.append_range(list | std::views::transform(&Record::entity));
        }
    }
    for (auto const& [_, item] : groups) {
        auto const& [entry, entities] = item;
        entry->reserve(*this, entities);
    }

    for (auto const& wave : core::topological_sort(all, &Entry::id, &Entry::deps)) {
        auto layer = std::vector<Entry const*>{};
        layer.reserve(wave.size());
        for (auto i : wave) layer.push_back(&all[i]);
        layers.push_back(std::move(layer));
    }
}

auto Scene::parse(External const& ext) noexcept -> void {
    for (auto layer = 0u; layer < layers.size(); ++layer) {
        auto tasks = std::vector<std::tuple<Entry const*, Record const*>>{};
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
                auto const& [_, list] = *it;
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
        if (auto it = hooks.find(layer); it != hooks.end()) {
            auto const& [_, list] = *it;
            for (auto const& cb : list) cb(*this);
        }
    }
}

auto Scene::synchronize(core::recorder& recorder) noexcept -> void {
    auto enc = core::memonc{recorder};
    for (auto const& s : syncs) enc.synchronize(s);
    syncs.clear();
}

}
