#pragma once
#include <metatron/scene/resource.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/function.hpp>
#include <metatron/core/stl/json.hpp>
#include <metatron/core/stl/print.hpp>
#include <metatron/core/stl/protocol.hpp>
#include <metatron/core/stl/string.hpp>
#include <metatron/core/stl/thread.hpp>
#include <magic_enum/magic_enum.hpp>
#include <any>
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mtt::scene {

struct Scene final {
    struct Record final {
        std::string entity;
        std::string type;
        glz::raw_json serialized;
    };

    template<typename... Ts>
    struct View final {
        using ts = core::array<Ts...>;
        Scene const* ptr = nullptr;

        auto constexpr operator->() const noexcept -> Scene const* { return ptr; }
        auto constexpr operator*() const noexcept -> Scene const& { return *ptr; }
        constexpr operator bool() const noexcept { return ptr != nullptr; }
    };

    using External_Map = core::table<std::any>;
    using Parser = auto (*)(Scene&, std::string_view, std::string_view, External_Map const&) -> void;
    using Hook = core::function<void(Scene&) noexcept>;

    template<typename T>
    auto static extract(External_Map const& ext, std::string_view name) -> T&;

    template<typename T, typename... Deps>
    auto static init(
        std::string_view type_name,
        std::vector<std::string> externals,
        Parser parser
    ) noexcept -> bool;

    template<typename... Ts>
    auto layer() const noexcept -> u32;

    auto hook(u32 layer, Hook cb) noexcept -> void;
    auto load(core::path const& path, std::span<Record const> extra = {}) noexcept -> void;
    auto parse(External_Map const& ext = {}) noexcept -> void;
    auto synchronize(core::recorder& recorder) noexcept -> void;

    template<typename T, typename... Args>
    auto emplace(std::string_view entity, Args&&... args) noexcept -> void;

    template<typename Target, typename Type, typename... Args>
    auto construct(std::string_view entity, Args&&... args) noexcept -> void;

    template<typename T>
    requires(!core::polymorphic<T>)
    auto host(std::string_view entity) const noexcept -> T*;

    template<core::polymorphic P>
    auto host(std::string_view entity) const noexcept -> P;

    template<typename T>
    requires(!core::polymorphic<T>)
    auto device(std::string_view entity) const noexcept -> T*;

    template<core::polymorphic P>
    auto device(std::string_view entity) const noexcept -> P;

    template<typename T>
    auto view() const -> std::vector<std::string_view>;

    template<typename T>
    auto contains(std::string_view entity) const noexcept -> bool;

private:
    struct Entry final {
        std::string name;
        std::type_index id;
        std::vector<std::type_index> deps;
        std::vector<std::string> externals;
        auto (*reserve)(Scene&, std::span<std::string_view const>) -> void;
        Parser parser;
    };

    template<typename T>
    struct Pool final {
        twin<T> storage{};
        twinv<T> mapped{};
        std::vector<u8> alive;
        core::table<usize> indices;

        Pool() noexcept = default;
        Pool(Pool&& rhs) noexcept { *this = std::move(rhs); }
        ~Pool() noexcept { clear(); }

        auto operator=(Pool&& rhs) noexcept -> Pool& {
            if (this == &rhs) return *this;
            clear();
            storage = std::move(rhs.storage);
            mapped = std::exchange(rhs.mapped, {});
            alive = std::move(rhs.alive);
            indices = std::move(rhs.indices);
            rhs.alive.clear();
            return *this;
        }

        auto clear() noexcept -> void {
            if (!mapped.ptr) return;
            for (auto i = 0uz; i < alive.size(); ++i)
                if (alive[i]) std::destroy_at(mapped.ptr + i);
            mapped = {};
            alive.clear();
        }
    };

    auto static entries() noexcept -> std::vector<Entry>&;

    template<typename T>
    auto pool() -> Pool<T>&;

    template<typename T>
    auto pool() const noexcept -> Pool<T> const*;

    template<typename T>
    auto reserve(std::span<std::string_view const> entities) noexcept -> void;

    std::vector<std::vector<Entry const*>> layers;
    core::table<std::vector<Record>> bins;
    std::unordered_map<u32, std::vector<Hook>> hooks;
    std::unordered_map<std::type_index, core::erasure> pools;
    std::vector<core::span<byte, core::heap::twin>> syncs;
};

template<typename T>
using field = decltype([]<typename R> {
    if constexpr (std::is_pointer_v<R> || core::polymorphic<R> || std::is_enum_v<R> || std::same_as<R, std::string_view>)
        return std::type_identity<std::string>{};
    else return std::type_identity<R>{};
}.template operator()<std::remove_cvref_t<T>>())::type;

template<typename T>
auto constexpr translate(auto const& v) noexcept -> field<T> requires requires { v.view(); } {
    return std::string{v.view()};
}

template<typename T>
auto constexpr translate(std::remove_cvref_t<T> const& v) noexcept -> field<T> {
    using R = std::remove_cvref_t<T>;
    if constexpr (std::is_pointer_v<R> || core::polymorphic<R>) return {};
    else if constexpr (std::is_enum_v<R>) return std::string{magic_enum::enum_name(v)};
    else if constexpr (std::same_as<R, std::string_view>) return std::string{v};
    else return v;
}

template<typename T>
auto resolve(Scene const& scene, field<T> const& v) noexcept -> std::remove_cvref_t<T> {
    using R = std::remove_cvref_t<T>;
    if constexpr (std::is_pointer_v<R>) {
        using P = std::remove_cv_t<std::remove_pointer_t<R>>;
        return v.empty() ? nullptr : scene.device<P>(v);
    } else if constexpr (core::polymorphic<R>) {
        return v.empty() ? R{} : scene.device<R>(v);
    } else if constexpr (std::is_enum_v<R>) {
        auto e = magic_enum::enum_cast<R>(v);
        if (!e) core::abort("scene: unknown enum value {}", v);
        return *e;
    } else {
        return v;
    }
}

template<typename T>
auto collect(std::vector<std::type_index>& deps) -> void {
    using R = std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>;
    auto constexpr is_view = requires(R const* p) {
        []<typename... Vs>(Scene::View<Vs...> const*) {}(p);
    };
    if constexpr (is_view) {
        [&]<typename... Vs>(core::array<Vs...>) {
            (collect<Vs>(deps), ...);
        }(typename R::ts{});
    } else if constexpr (core::polymorphic<R>) {
        [&]<typename... Ps>(core::array<Ps...>) {
            (deps.emplace_back(typeid(Ps)), ...);
        }(typename R::ts{});
    } else {
        deps.emplace_back(typeid(R));
    }
}

template<typename T>
auto Scene::extract(External_Map const& ext, std::string_view name) -> T& {
    auto const& a = ext.at(std::string{name});
    if (auto* p = std::any_cast<std::reference_wrapper<T>>(&a))
        return p->get();
    using L = std::conditional_t<
        std::is_const_v<T>,
        core::thread_list<std::remove_const_t<T>> const,
        core::thread_list<T>
    >;
    return *std::any_cast<std::reference_wrapper<L>>(a).get();
}

template<typename T, typename... Deps>
auto Scene::init(
    std::string_view type_name,
    std::vector<std::string> externals,
    Parser parser
) noexcept -> bool {
    auto deps = std::vector<std::type_index>{};
    (collect<Deps>(deps), ...);
    entries().push_back(Entry{
        .name = std::string{type_name},
        .id = std::type_index{typeid(T)},
        .deps = std::move(deps),
        .externals = std::move(externals),
        .reserve = +[](Scene& s, std::span<std::string_view const> entities) {
            s.reserve<T>(entities);
        },
        .parser = parser,
    });
    return true;
}

template<typename... Ts>
auto Scene::layer() const noexcept -> u32 {
    auto max_layer = 0u;
    ([&] {
        auto id = std::type_index{typeid(Ts)};
        for (auto l = 0u; l < layers.size(); ++l)
            for (auto const* e : layers[l])
                if (e->id == id && l > max_layer) max_layer = l;
    }(),
     ...);
    return max_layer;
}

template<typename T>
auto Scene::pool() -> Pool<T>& {
    auto key = std::type_index{typeid(T)};
    auto it = pools.find(key);
    if (it == pools.end())
        it = pools.emplace(key, core::make_erasure<Pool<T>>()).first;
    return *(Pool<T>*)it->second.get();
}

template<typename T>
auto Scene::pool() const noexcept -> Pool<T> const* {
    auto it = pools.find(std::type_index{typeid(T)});
    if (it == pools.end()) return nullptr;
    return (Pool<T> const*)it->second.get();
}

template<typename T>
auto Scene::reserve(std::span<std::string_view const> entities) noexcept -> void {
    auto& p = pool<T>();
    p.clear();
    p.storage = twin<T>{entities.size()};
    p.mapped = twinv<T>{p.storage.ptr}.map();
    p.alive.assign(entities.size(), 0);
    p.indices.clear();
    p.indices.reserve(entities.size());
    for (auto i = 0uz; i < entities.size(); ++i)
        p.indices[std::string{entities[i]}] = i;
    syncs.push_back({twinv<byte>{(byte*)p.storage.ptr}, entities.size() * sizeof(T)});
}

template<typename T, typename... Args>
auto Scene::emplace(std::string_view entity, Args&&... args) noexcept -> void {
    auto* p = (Pool<T>*)((Scene const*)this)->pool<T>();
    if (!p) core::abort("scene: pool not reserved for {}", entity);
    auto it = p->indices.find(entity);
    if (it == p->indices.end())
        core::abort("scene: entity {} not reserved", entity);
    std::construct_at(p->mapped.ptr + it->second, std::forward<Args>(args)...);
    p->alive[it->second] = 1;
}

template<typename Target, typename Type, typename... Args>
auto Scene::construct(std::string_view entity, Args&&... args) noexcept -> void {
    if constexpr (std::same_as<Target, Type>)
        emplace<Target>(entity, std::forward<Args>(args)...);
    else
        emplace<Target>(entity, Target{Type(std::forward<Args>(args)...)});
}

template<typename T>
requires(!core::polymorphic<T>)
auto Scene::host(std::string_view entity) const noexcept -> T* {
    auto* p = pool<T>();
    if (!p) return nullptr;
    auto it = p->indices.find(entity);
    if (it == p->indices.end()) return nullptr;
    return p->mapped.ptr + it->second;
}

template<core::polymorphic P>
auto Scene::host(std::string_view entity) const noexcept -> P {
    auto result = P{};
    [&]<typename... Ts>(core::array<Ts...>) {
        (((!result && (result = [&] -> P {
              if (auto* ptr = host<Ts>(entity)) return P{ptr};
              return P{};
          }())),
          ...));
    }(typename P::ts{});
    return result;
}

template<typename T>
requires(!core::polymorphic<T>)
auto Scene::device(std::string_view entity) const noexcept -> T* {
    auto* p = pool<T>();
    if (!p) return nullptr;
    auto it = p->indices.find(entity);
    if (it == p->indices.end()) return nullptr;
    return p->storage.ptr + it->second;
}

template<core::polymorphic P>
auto Scene::device(std::string_view entity) const noexcept -> P {
    auto result = P{};
    [&]<typename... Ts>(core::array<Ts...>) {
        (((!result && (result = [&] -> P {
              if (auto* ptr = device<Ts>(entity)) return P{ptr};
              return P{};
          }())),
          ...));
    }(typename P::ts{});
    return result;
}

template<typename T>
auto Scene::view() const -> std::vector<std::string_view> {
    auto result = std::vector<std::string_view>{};
    if constexpr (core::polymorphic<T>) {
        [&]<typename... Ts>(core::array<Ts...>) {
            ([&] {
                if (auto* p = pool<Ts>()) {
                    for (auto const& [entity, _] : p->indices)
                        result.push_back(entity);
                }
            }(),
             ...);
        }(typename T::ts{});
    } else {
        if (auto* p = pool<T>()) {
            result.reserve(p->indices.size());
            for (auto const& [entity, _] : p->indices)
                result.push_back(entity);
        }
    }
    return result;
}

template<typename T>
auto Scene::contains(std::string_view entity) const noexcept -> bool {
    if constexpr (core::polymorphic<T>) {
        return bool(device<T>(entity));
    } else {
        return device<T>(entity) != nullptr;
    }
}

}
