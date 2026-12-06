#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/singleton.hpp>
#include <filesystem>
#include <fstream>
#include <span>
#include <string_view>
#include <vector>

namespace mtt::core {

using path = std::filesystem::path;

struct filesystem final : singleton<filesystem> {
    path home = "";
    path cache = "";
    path prefix = "";
    path share = "";

    filesystem() noexcept;

    auto static push(path const& path) noexcept -> void;
    auto static find(path const& path) noexcept -> core::path;
    auto static hit(path const& path) noexcept -> core::path;

    auto static load(
        path const& path, std::ios::openmode mode = {}, bool cstr = false
    ) noexcept -> std::vector<byte>;

    template<typename T>
    auto static store(
        path const& path, T buffer, std::ios::openmode mode = {}
    ) noexcept -> void requires(false || std::convertible_to<T, std::span<byte const>> || std::convertible_to<T, std::string_view>);

private:
    std::vector<std::filesystem::path> data;
};

extern template struct singleton<filesystem>;

template<typename T>
auto filesystem::store(
    path const& path, T buffer, std::ios::openmode mode
) noexcept -> void requires(false || std::convertible_to<T, std::span<byte const>> || std::convertible_to<T, std::string_view>) {
    std::filesystem::create_directory(path.parent_path());
    auto stream = std::ofstream{path, mode};
    stream.write((char const*)buffer.data(), buffer.size());
}

}
