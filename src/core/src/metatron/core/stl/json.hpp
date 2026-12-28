#pragma once
#include <metatron/core/infra/matrix.hpp>
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <glaze/glaze.hpp>

namespace mttr::core {

struct json final {
    template<typename T, typename U>
    auto static load(U json, T&& buffer) noexcept -> void requires(std::convertible_to<U, std::span<byte const>> || std::convertible_to<U, std::string_view>);
    template<typename T>
    auto static load(path path, T&& buffer) noexcept -> void;
};

template<typename T, typename U>
auto json::load(U json, T&& buffer) noexcept -> void requires(std::convertible_to<U, std::span<byte const>> || std::convertible_to<U, std::string_view>) {
    if (auto e = glz::read_json(std::forward<T>(buffer), json))
        abort("glaze error: {}", glz::format_error(e));
}

template<typename T>
auto json::load(path path, T&& buffer) noexcept -> void {
    auto json = filesystem::load(path);
    if (auto e = glz::read_json(std::forward<T>(buffer), json))
        abort(
            "load {} with glaze error: {}",
            path.c_str(), glz::format_error(e)
        );
}

}

template<typename T, mttr::usize... dims>
struct glz::meta<mttr::core::matrix<T, dims...>> {
    using type = mttr::core::matrix<T, dims...>;
    auto static constexpr value = &type::storage;
};

template<typename T>
struct glz::meta<mttr::core::quaternion<T>> {
    using type = mttr::core::quaternion<T>;
    auto static constexpr value = &type::data;
};
