#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <dlfcn.h>
#include <cstdlib>
#include <ranges>

namespace mtt::core {

template struct singleton<filesystem>;

filesystem::filesystem() noexcept {
    home = std::getenv("HOME");
    cache = home / ".cache/metatron";
    std::filesystem::create_directories(cache);

    auto info = Dl_info{};
    auto static anchor = 0;
    if (dladdr(&anchor, &info) && info.dli_fname)
        prefix = std::filesystem::weakly_canonical(info.dli_fname).parent_path().parent_path();
    share = prefix / "share/metatron";
    data.push_back(share);
}

auto filesystem::push(path const& path) noexcept -> void {
    instance().data.push_back(path);
}

auto filesystem::find(path const& path) noexcept -> core::path {
    for (auto const& base : instance().data | std::views::reverse) {
        auto full = base / path;
        if (std::filesystem::exists(full)) return full;
    }
    abort("{} not found", path.c_str());
    return {};
}

auto filesystem::hit(path const& path) noexcept -> core::path {
    auto cache = instance().cache / path;
    if (std::filesystem::exists(cache)) return cache;
    return {};
}

auto filesystem::load(
    path const& path, std::ios::openmode mode, bool cstr
) noexcept -> std::vector<byte> {
    auto size = std::filesystem::file_size(path);
    auto stream = std::ifstream{path, mode};
    auto buffer = std::vector<byte>(size + cstr);
    stream.read((char*)buffer.data(), buffer.size());
    if (cstr) buffer.back() = '\0';
    return buffer;
}

}
