#pragma once
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/ranges.hpp>

namespace mttr::core {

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
};

template<Transformable T, typename Type = std::remove_cvref_t<T>>
auto constexpr operator|(T&& lhs, Transform const& rhs) noexcept;
template<Transformable T, typename Type = std::remove_cvref_t<T>>
auto constexpr operator^(T&& lhs, Transform const& rhs) noexcept;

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
auto constexpr operator|(T&& lhs, Transform const& rhs) noexcept {
    if constexpr (std::same_as<Type, fv4>) {
        return lhs | rhs.transform;
    } else if constexpr (std::same_as<Type, fv3>) {
        return normalize<true>(shrink(rhs.inv_transform | expand(lhs, 0.f)));
    } else if constexpr (std::same_as<Type, Ray>) {
        auto r = lhs;
        r.o = expand(r.o, 1.f) | rhs;
        r.d = expand(r.d, 0.f) | rhs;
        return r;
    } else if constexpr (std::same_as<Type, Ray_Differential>) {
        auto ray = lhs;
        ray.rx = lhs.rx | rhs;
        ray.ry = lhs.ry | rhs;
        return ray;
    }
}

template<Transformable T, typename Type>
auto constexpr operator^(T&& lhs, Transform const& rhs) noexcept {
    if constexpr (std::same_as<Type, fv4>) {
        return lhs | rhs.inv_transform;
    } else if constexpr (std::same_as<Type, fv3>) {
        return normalize<true>(shrink(rhs.transform | expand(lhs, 0.f)));
    } else if constexpr (std::same_as<Type, Ray>) {
        auto r = lhs;
        r.o = expand(r.o, 1.f) ^ rhs;
        r.d = expand(r.d, 0.f) ^ rhs;
        return r;
    } else if constexpr (std::same_as<Type, Ray_Differential>) {
        auto ray = lhs;
        ray.rx = lhs.rx ^ rhs;
        ray.ry = lhs.ry ^ rhs;
        return ray;
    }
}

auto constexpr determinant(Transform const& t) noexcept -> f32 {
    auto& m = t.transform;
    return dot(fv3{m[0]}, cross(fv3{m[1]}, fv3{m[2]}));
}

auto constexpr inverse(Transform const& t) noexcept -> Transform {
    auto inv_t = Transform{};
    inv_t.transform = t.inv_transform;
    inv_t.inv_transform = t.transform;
    return inv_t;
}

auto constexpr rotate(Ray const& r, quaternion<f32> const& q) noexcept -> Ray {
    return {rotate(r.o, q), rotate(r.d, q)};
}

auto constexpr rotate(Ray_Context const& ctx, quaternion<f32> const& q) noexcept -> Ray_Context {
    auto result = ctx;
    result.r = rotate(result.r, q);
    result.n = rotate(result.n, q);
    return result;
}

}

namespace mttr {

auto constexpr operator|(core::Ray_Context const& ctx, core::Transform const& t) noexcept -> core::Ray_Context {
    auto result = ctx;
    result.r = result.r | t;
    result.n = result.n | t;
    return result;
}

auto constexpr operator^(core::Ray_Context const& ctx, core::Transform const& t) noexcept -> core::Ray_Context {
    auto result = ctx;
    result.r = result.r ^ t;
    result.n = result.n ^ t;
    return result;
}

}
