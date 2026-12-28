#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/print.hpp>
#include <functional>
#include <ranges>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mttr::core {

template<std::ranges::random_access_range R, typename Key, typename Deps>
auto topological_sort(R const& nodes, Key key, Deps deps) noexcept -> std::vector<std::vector<usize>> {
    auto n = std::ranges::size(nodes);
    using K = std::remove_cvref_t<std::invoke_result_t<Key, std::ranges::range_reference_t<R const>>>;

    auto owners = std::unordered_map<K, std::vector<usize>>{};
    owners.reserve(n);
    for (auto i = 0uz; i < n; ++i)
        owners[std::invoke(key, nodes[i])].push_back(i);

    auto adj = std::vector<std::vector<usize>>(n);
    auto indeg = std::vector<usize>(n, 0);
    auto seen = std::unordered_set<usize>{};
    for (auto i = 0uz; i < n; ++i) {
        auto self = std::invoke(key, nodes[i]);
        seen.clear();
        for (auto&& d : std::invoke(deps, nodes[i])) {
            if (d == self) continue;
            auto it = owners.find(d);
            if (it == owners.end()) continue;
            for (auto& [_, list] = *it; auto u : list) {
                if (auto [_, ok] = seen.insert(u); ok) {
                    adj[u].push_back(i);
                    ++indeg[i];
                }
            }
        }
    }

    auto wave = std::vector<usize>{};
    for (auto i = 0uz; i < n; ++i)
        if (indeg[i] == 0) wave.push_back(i);

    auto layers = std::vector<std::vector<usize>>{};
    auto placed = 0uz;
    while (!wave.empty()) {
        auto next = std::vector<usize>{};
        placed += wave.size();
        for (auto u : wave) {
            for (auto v : adj[u]) {
                if (--indeg[v] == 0) next.push_back(v);
            }
        }
        layers.push_back(std::move(wave));
        wave = std::move(next);
    }

    if (placed != n) abort("topological_sort: cyclic dependency");
    return layers;
}

template<typename Deps>
auto topological_sort(usize count, Deps deps) noexcept -> std::vector<std::vector<usize>> {
    return topological_sort(std::views::iota(0uz, count), std::identity{}, std::move(deps));
}

}
