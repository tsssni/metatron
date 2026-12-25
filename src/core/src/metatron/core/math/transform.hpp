#pragma once
#include <metatron/core/math/ray.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/ranges.hpp>

namespace mtt::core {

template<typename T>
concept Transformable = false
    || std::same_as<std::remove_cvref_t<T>, fv4>
    || std::same_as<std::remove_cvref_t<T>, fv3> // for normal
    || std::same_as<std::remove_cvref_t<T>, Ray>
    || std::same_as<std::remove_cvref_t<T>, Ray_Differential>;

struct Transform final {
    fm44 transform{1.f};
    fm44 inv_transform{1.f};

    constexpr Transform() noexcept = default;
    constexpr Transform(std::initializer_list<Transform> list) noexcept;
    constexpr explicit Transform(fm44 const& m) noexcept;

    constexpr explicit operator fm44() const noexcept;
    template<Transformable T, typename Type = std::remove_cvref_t<T>>
    auto constexpr operator|(T&& rhs) const noexcept;
    template<Transformable T, typename Type = std::remove_cvref_t<T>>
    auto constexpr operator^(T&& rhs) const noexcept;
};

constexpr Transform::Transform(std::initializer_list<Transform> list) noexcept {
    for (auto& t : list)
        transform = transform | t.transform;
    for (auto& t : std::views::reverse(list))
        inv_transform = inv_transform | t.inv_transform;
}

constexpr Transform::Transform(fm44 const& m) noexcept
: transform(m), inv_transform(inverse(m)) {}

constexpr Transform::operator fm44() const noexcept { return transform; }

template<Transformable T, typename Type>
auto constexpr Transform::operator|(T && rhs) const noexcept {
    if constexpr (std::same_as<Type, fv4>) {
        return transform | rhs;
    } else if constexpr (std::same_as<Type, fv3>) {
        return normalize<true>(shrink(expand(rhs, 0.f) | inv_transform));
    } else if constexpr (std::same_as<Type, Ray>) {
        auto r = rhs;
        r.o = *this | expand(r.o, 1.f);
        r.d = *this | expand(r.d, 0.f);
        return r;
    } else if constexpr (std::same_as<Type, Ray_Differential>) {
        auto ray = rhs;
        ray.r = *this | rhs.r;
        ray.rx = *this | rhs.rx;
        ray.ry = *this | rhs.ry;
        return ray;
    }
}

template<Transformable T, typename Type>
auto constexpr Transform::operator^(T && rhs) const noexcept {
    if constexpr (std::same_as<Type, fv4>) {
        return inv_transform | rhs;
    } else if constexpr (std::same_as<Type, fv3>) {
        return normalize<true>(shrink(expand(rhs, 0.f) | transform));
    } else if constexpr (std::same_as<Type, Ray>) {
        auto r = rhs;
        r.o = *this ^ expand(r.o, 1.f);
        r.d = *this ^ expand(r.d, 0.f);
        return r;
    } else if constexpr (std::same_as<Type, Ray_Differential>) {
        auto ray = rhs;
        ray.r = *this ^ rhs.r;
        ray.rx = *this ^ rhs.rx;
        ray.ry = *this ^ rhs.ry;
        return ray;
    }
}

auto constexpr inverse(Transform const& t) noexcept -> Transform {
    auto inv_t = Transform{};
    inv_t.transform = t.inv_transform;
    inv_t.inv_transform = t.transform;
    return inv_t;
}

}

namespace mtt {

auto constexpr operator|(core::Transform const& t, core::Ray_Context const& ctx) noexcept -> core::Ray_Context {
    auto result = ctx;
    result.r = t | result.r;
    result.n = t | result.n;
    return result;
}

auto constexpr operator^(core::Transform const& t, core::Ray_Context const& ctx) noexcept -> core::Ray_Context {
    auto result = ctx;
    result.r = t ^ result.r;
    result.n = t ^ result.n;
    return result;
}

}
