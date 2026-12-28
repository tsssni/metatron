#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::subgroup {

[[mttr::builtin, gnu::const]] auto size() noexcept -> u32;
[[mttr::builtin, gnu::const, clang::convergent]] auto elect() noexcept -> bool;
[[mttr::builtin, gnu::const, clang::convergent]] auto ballot(bool value) noexcept -> u64;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto broadcast(T value, u32 lane) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto shuffle(T value, u32 lane) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto fmin(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto smin(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto umin(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto fmax(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto smax(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto umax(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto sum(T value) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const, clang::convergent]] auto prefix(T value) noexcept -> T;

}

namespace subgroup {

auto inline size() noexcept -> u32 { return device::subgroup::size(); }
auto inline elect() noexcept -> bool { return device::subgroup::elect(); }
auto inline ballot(bool value) noexcept -> u64 { return device::subgroup::ballot(value); }

template<typename T>
auto broadcast(T value, u32 lane) noexcept -> T {
    if constexpr (device::packable<T>) return device::unpack(device::subgroup::broadcast(device::pack(value), lane));
    else return device::subgroup::broadcast(value, lane);
}

template<typename T>
auto shuffle(T value, u32 lane) noexcept -> T {
    if constexpr (device::packable<T>) return device::unpack(device::subgroup::shuffle(device::pack(value), lane));
    else return device::subgroup::shuffle(value, lane);
}

template<typename T>
auto min(T value) noexcept -> T {
    if constexpr (device::packable<T>) {
        using E = typename T::element;
        auto v = device::pack(value);
        if constexpr (floating_point<E>) return device::unpack(device::subgroup::fmin(v));
        else if constexpr (std::signed_integral<E>) return device::unpack(device::subgroup::smin(v));
        else return device::unpack(device::subgroup::umin(v));
    } else if constexpr (floating_point<T>) {
        return device::subgroup::fmin(value);
    } else if constexpr (std::signed_integral<T>) {
        return device::subgroup::smin(value);
    } else {
        return device::subgroup::umin(value);
    }
}

template<typename T>
auto max(T value) noexcept -> T {
    if constexpr (device::packable<T>) {
        using E = typename T::element;
        auto v = device::pack(value);
        if constexpr (floating_point<E>) return device::unpack(device::subgroup::fmax(v));
        else if constexpr (std::signed_integral<E>) return device::unpack(device::subgroup::smax(v));
        else return device::unpack(device::subgroup::umax(v));
    } else if constexpr (floating_point<T>) {
        return device::subgroup::fmax(value);
    } else if constexpr (std::signed_integral<T>) {
        return device::subgroup::smax(value);
    } else {
        return device::subgroup::umax(value);
    }
}

template<typename T>
auto sum(T value) noexcept -> T {
    if constexpr (device::packable<T>) return device::unpack(device::subgroup::sum(device::pack(value)));
    else return device::subgroup::sum(value);
}

template<typename T>
auto prefix(T value) noexcept -> T {
    if constexpr (device::packable<T>) return device::unpack(device::subgroup::prefix(device::pack(value)));
    else return device::subgroup::prefix(value);
}

}

}
