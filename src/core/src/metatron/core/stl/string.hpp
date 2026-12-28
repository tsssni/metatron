#pragma once
#include <metatron/core/stl/hash.hpp>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mttr::core {

template<>
struct hash<std::string> final {
    using hasher = std::hash<std::string_view>;
    using is_transparent = void;
    auto operator()(char const* str) const noexcept;
    auto operator()(std::string const& str) const noexcept;
    auto operator()(std::string_view str) const noexcept;
};

auto inline hash<std::string>::operator()(char const* str) const noexcept { return hasher{}(str); }
auto inline hash<std::string>::operator()(std::string const& str) const noexcept { return hasher{}(str); }
auto inline hash<std::string>::operator()(std::string_view str) const noexcept { return hasher{}(str); }

template<typename T>
using table =
    std::unordered_map<std::string, T, hash<std::string>, std::equal_to<>>;

}
