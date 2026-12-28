#pragma once
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/protocol.hpp>
#include <metatron/core/stl/descriptor.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/function.hpp>
#include <metatron/core/stl/json.hpp>
#include <metatron/core/stl/print.hpp>
#include <metatron/core/stl/string.hpp>
#include <metatron/core/stl/thread.hpp>
#include <magic_enum/magic_enum.hpp>
#include <any>
#include <array>
#include <memory>
#include <tuple>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mttr::render {

struct Scene final {
    struct Record final {
        std::string entity;
        std::string type;
        glz::raw_json serialized;
    };

    using External = core::table<std::any>;
    using Defaults = std::unordered_map<usize, std::string>;
    using Parser = auto (*)(Scene&, std::string_view, std::string_view, External const&, Defaults const&) -> void;
    using Hook = core::function<void(Scene&) noexcept>;

    Scene() noexcept;

    template<typename T>
    auto static extract(External const& ext, std::string_view name) noexcept -> T&;
    template<typename T, typename Target = T, typename... Deps>
    auto static bind(auto... defaults) noexcept -> bool;

    auto layer() const noexcept -> u32;
    template<typename... Ts>
    requires(sizeof...(Ts) > 0)
    auto layer() const noexcept -> u32;
    auto hook(u32 layer, Hook cb) noexcept -> void;
    auto load(core::path const& path, std::span<Record const> extra = {}) noexcept -> void;
    auto parse(u32 layer, External const& ext = {}) noexcept -> void;
    auto synchronize(u32 layer, core::recorder& recorder) noexcept -> void;

    template<typename T, typename... Args>
    auto emplace(std::string_view entity, Args&&... args) noexcept -> void;
    template<typename Target, typename Type, typename... Args>
    auto construct(std::string_view entity, Args&&... args) noexcept -> void;

    template<typename T>
    requires(!core::polymorphic<T>)
    auto host() const noexcept -> std::span<T>;
    template<typename T>
    requires(!core::polymorphic<T>)
    auto host(std::string_view entity) const noexcept -> T*;
    template<core::polymorphic P>
    auto host(std::string_view entity) const noexcept -> P;

    template<typename T>
    requires(!core::polymorphic<T>)
    auto device() const noexcept -> core::span<twinv<T>>;
    template<typename T>
    requires(!core::polymorphic<T>)
    auto device(std::string_view entity) const noexcept -> T*;
    template<core::polymorphic P>
    auto device(std::string_view entity) const noexcept -> P;

    template<typename T>
    auto view() const noexcept -> std::vector<std::string_view>;
    template<typename T>
    auto contains(std::string_view entity) const noexcept -> bool;

private:
    struct Entry final {
        std::string name;
        std::type_index id;
        std::vector<std::type_index> deps;
        std::vector<std::string> externals;
        Defaults defaults;
        auto (*reserve)(Scene&, std::span<std::string_view const>) -> core::span<twinv<byte>>;
        Parser parser;
    };

    template<typename T>
    struct Pool final {
        twin<T> storage{};
        T* host = nullptr;
        std::vector<u8> alive;
        core::table<usize> indices;

        Pool() noexcept = default;
        Pool(Pool&& rhs) noexcept { *this = std::move(rhs); }
        ~Pool() noexcept { clear(); }

        auto operator=(Pool&& rhs) noexcept -> Pool& {
            if (this == &rhs) return *this;
            clear();
            storage = std::move(rhs.storage);
            host = std::exchange(rhs.host, nullptr);
            alive = std::move(rhs.alive);
            indices = std::move(rhs.indices);
            rhs.alive.clear();
            return *this;
        }

        auto clear() noexcept -> void {
            if (!host) return;
            for (auto i = 0uz; i < alive.size(); ++i)
                if (alive[i]) std::destroy_at(host + i);
            host = nullptr;
            alive.clear();
        }
    };

    auto static entries() noexcept -> std::vector<Entry>&;

    template<typename T>
    auto pool() noexcept -> Pool<T>&;

    template<typename T>
    auto pool() const noexcept -> Pool<T> const*;

    template<typename T>
    auto reserve(std::span<std::string_view const> entities) noexcept -> core::span<twinv<byte>>;

    std::vector<std::vector<Entry const*>> layers;
    std::vector<std::vector<core::span<twinv<byte>>>> syncs;
    core::table<std::vector<Record>> bins;
    std::unordered_map<u32, std::vector<Hook>> hooks;
    std::unordered_map<std::type_index, core::erasure> pools;
};

template<typename T>
auto Scene::extract(External const& ext, std::string_view name) noexcept -> T& {
    auto& a = ext.at(std::string{name});
    if (auto* p = std::any_cast<std::reference_wrapper<T>>(&a))
        return p->get();
    using L = std::conditional_t<
        std::is_const_v<T>,
        core::thread_list<std::remove_const_t<T>> const,
        core::thread_list<T>
    >;
    return *std::any_cast<std::reference_wrapper<L>>(a).get();
}

template<typename T, typename Target, typename... Deps>
auto Scene::bind(auto... args) noexcept -> bool {
    using D = core::descriptor<T>;
    using Es = core::array<core::recorder&>;
    auto constexpr static exts = std::array<std::string_view, 1>{"recorder"};
    auto constexpr customized = (std::convertible_to<decltype(args), Parser> || ...);

    auto constexpr match = []<usize Mask, usize I = 0, typename... Args>(this auto self) -> bool {
        if constexpr (I == exts.size()) {
            if constexpr (core::descriptable<T>) return std::is_constructible_v<T, D const&, Args...>;
            else return std::is_constructible_v<T, Args...>;
        } else if constexpr ((Mask >> I) & 1uz) {
            using C = Es::template type<I>;
            return self.template operator()<Mask, I + 1, Args..., C>();
        } else {
            return self.template operator()<Mask, I + 1, Args...>();
        }
    };

    auto constexpr mask = [&] consteval {
        auto found = false;
        auto result = 0uz;
        if constexpr (!customized) {
            [&]<usize... Ms>(std::index_sequence<Ms...>) {
                (((!found && match.template operator()<Ms>()) ? (found = true, result = Ms) : 0uz), ...);
            }(std::make_index_sequence<(1uz << exts.size())>{});
        }
        return result;
    }();

    auto deps = std::vector<std::type_index>{};
    auto link = [&]<typename U>() {
        using R = std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<U>>>;
        if constexpr (core::polymorphic<R>) {
            [&]<typename... Ps>(core::array<Ps...>) {
                (deps.emplace_back(typeid(Ps)), ...);
            }(typename R::ts{});
        } else {
            deps.emplace_back(typeid(R));
        }
    };
    if constexpr (core::descriptable<T>)
        if constexpr (glz::reflect<D>::size > 0) {
            auto dummy = D{};
            auto tie = glz::to_tie(dummy);
            glz::for_each<glz::reflect<D>::size>([&]<usize I>() {
                using F = std::remove_cvref_t<decltype(glz::get<I>(tie))>;
                if constexpr (std::is_pointer_v<F> || core::polymorphic<F>)
                    link.template operator()<F>();
            });
        }
    (link.template operator()<Deps>(), ...);

    auto externals = std::vector<std::string>{};
    for (auto i = 0uz; i < exts.size(); ++i)
        if ((mask >> i) & 1uz) externals.emplace_back(exts[i]);

    auto defs = Defaults{};
    auto custom = Parser{nullptr};
    ([&] {
        using A = std::remove_cvref_t<decltype(args)>;
        if constexpr (std::convertible_to<A, Parser>) {
            custom = args;
        } else if constexpr (std::convertible_to<A, std::string_view>) {
            externals.emplace_back(std::string_view{args});
        } else {
            auto dummy = D{};
            auto tie = glz::to_tie(dummy);
            auto [ptr, path] = args;
            glz::for_each<glz::reflect<D>::size>([&]<usize I>() {
                if ((void const*)&glz::get<I>(tie) == (void const*)&(dummy.*ptr))
                    defs[I] = std::string{path};
            });
        }
    }(),
     ...);

    auto parser = custom;
    if constexpr (!customized) parser = +[](Scene& scene, std::string_view entity, std::string_view json, External const& ext, Defaults const& defs) {
        auto invoke = [&]<usize I = 0>(this auto self, auto&&... args) {
            if constexpr (I == exts.size()) scene.construct<Target, T>(entity, std::forward<decltype(args)>(args)...);
            else if constexpr (!((mask >> I) & 1uz)) self.template operator()<I + 1>(std::forward<decltype(args)>(args)...);
            else self.template operator()<I + 1>(std::forward<decltype(args)>(args)..., extract<std::remove_reference_t<Es::template type<I>>>(ext, exts[I]));
        };
        if constexpr (!core::descriptable<T>) return invoke();
        else if constexpr (glz::reflect<D>::size == 0) return invoke(D{});
        else {
            auto desc = D{};
            auto strings = std::vector<std::string>{};
            strings.reserve(glz::reflect<D>::size);
            auto fields = std::unordered_map<std::string_view, glz::raw_json>{};
            if (!json.empty() && json != "{}") core::json::load(json, fields);

            auto resolve = [&]<typename F>(F& member, std::string_view path) {
                if constexpr (std::is_pointer_v<F>) {
                    using P = std::remove_cv_t<std::remove_pointer_t<F>>;
                    member = path.empty() ? nullptr : scene.device<P>(path);
                } else {
                    member = path.empty() ? F{} : scene.device<F>(path);
                }
            };

            auto tie = glz::to_tie(desc);
            glz::for_each<glz::reflect<D>::size>([&]<usize I>() {
                constexpr auto key = glz::reflect<D>::keys[I];
                auto& member = glz::get<I>(tie);
                using F = std::remove_cvref_t<decltype(member)>;
                auto it = fields.find(key);
                if (it == fields.end()) {
                    if constexpr (std::is_pointer_v<F> || core::polymorphic<F>) {
                        if (auto dit = defs.find(I); dit != defs.end()) {
                            auto& [_, path] = *dit;
                            resolve(member, path);
                        }
                    }
                    return;
                }
                auto& [_, val] = *it;
                auto& raw = val.str;
                if constexpr (std::is_pointer_v<F> || core::polymorphic<F>) {
                    auto s = std::string{};
                    core::json::load(raw, s);
                    resolve(member, s);
                } else if constexpr (std::is_enum_v<F>) {
                    auto s = std::string{};
                    core::json::load(raw, s);
                    auto e = magic_enum::enum_cast<F>(s);
                    if (!e) core::abort("scene: unknown enum value {}", s);
                    member = *e;
                } else if constexpr (std::same_as<F, std::string_view>) {
                    auto& s = strings.emplace_back();
                    core::json::load(raw, s);
                    member = s;
                } else {
                    core::json::load(raw, member);
                }
            });
            invoke(std::move(desc));
        }
    };

    entries().push_back(Entry{
        .name = std::string{glz::name_v<T>},
        .id = std::type_index{typeid(Target)},
        .deps = std::move(deps),
        .externals = std::move(externals),
        .defaults = std::move(defs),
        .reserve = +[](Scene& s, std::span<std::string_view const> entities) { return s.reserve<Target>(entities); },
        .parser = parser,
    });
    return true;
}

template<typename... Ts>
requires(sizeof...(Ts) > 0)
auto Scene::layer() const noexcept -> u32 {
    auto max_layer = 0u;
    ([&] {
        auto id = std::type_index{typeid(Ts)};
        for (auto l = 0u; l < layers.size(); ++l)
            for (auto* e : layers[l])
                if (e->id == id && l > max_layer) max_layer = l;
    }(),
     ...);
    return max_layer;
}

template<typename T>
auto Scene::pool() noexcept -> Pool<T>& {
    auto key = std::type_index{typeid(T)};
    auto it = pools.find(key);
    if (it == pools.end()) {
        auto [pos, _] = pools.emplace(key, core::make_erasure<Pool<T>>());
        it = pos;
    }
    auto& [_, erased] = *it;
    return *(Pool<T>*)erased.get();
}

template<typename T>
auto Scene::pool() const noexcept -> Pool<T> const* {
    auto it = pools.find(std::type_index{typeid(T)});
    if (it == pools.end()) return nullptr;
    auto& [_, erased] = *it;
    return (Pool<T> const*)erased.get();
}

template<typename T>
auto Scene::reserve(std::span<std::string_view const> entities) noexcept -> core::span<twinv<byte>> {
    auto& p = pool<T>();
    p.clear();
    p.storage = twin<T>{entities.size()};
    p.host = p.storage.host();
    p.alive.assign(entities.size(), 0);
    p.indices.clear();
    p.indices.reserve(entities.size());
    for (auto i = 0uz; i < entities.size(); ++i)
        p.indices[std::string{entities[i]}] = i;
    return {twinv<byte>{(byte*)p.storage.ptr}, entities.size() * sizeof(T)};
}

template<typename T, typename... Args>
auto Scene::emplace(std::string_view entity, Args&&... args) noexcept -> void {
    auto* p = (Pool<T>*)((Scene const*)this)->pool<T>();
    if (!p) core::abort("scene: pool not reserved for {}", entity);
    auto it = p->indices.find(entity);
    if (it == p->indices.end())
        core::abort("scene: entity {} not reserved", entity);
    auto [_, idx] = *it;
    std::construct_at(p->host + idx, std::forward<Args>(args)...);
    p->alive[idx] = 1;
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
auto Scene::host() const noexcept -> std::span<T> {
    auto* p = pool<T>();
    if (!p) return {};
    return {p->host, p->alive.size()};
}

template<typename T>
requires(!core::polymorphic<T>)
auto Scene::host(std::string_view entity) const noexcept -> T* {
    auto* p = pool<T>();
    if (!p) return nullptr;
    auto it = p->indices.find(entity);
    if (it == p->indices.end()) return nullptr;
    auto [_, idx] = *it;
    return p->host + idx;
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
auto Scene::device() const noexcept -> core::span<twinv<T>> {
    auto* p = pool<T>();
    if (!p) return {};
    return {twinv<T>{p->storage.ptr}, p->alive.size()};
}

template<typename T>
requires(!core::polymorphic<T>)
auto Scene::device(std::string_view entity) const noexcept -> T* {
    auto* p = pool<T>();
    if (!p) return nullptr;
    auto it = p->indices.find(entity);
    if (it == p->indices.end()) return nullptr;
    auto [_, idx] = *it;
    return p->storage.ptr + idx;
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
auto Scene::view() const noexcept -> std::vector<std::string_view> {
    auto result = std::vector<std::string_view>{};
    if constexpr (core::polymorphic<T>) {
        [&]<typename... Ts>(core::array<Ts...>) {
            ([&] {
                if (auto* p = pool<Ts>()) {
                    for (auto& [entity, _] : p->indices)
                        result.push_back(entity);
                }
            }(),
             ...);
        }(typename T::ts{});
    } else {
        if (auto* p = pool<T>()) {
            result.reserve(p->indices.size());
            for (auto& [entity, _] : p->indices)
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
