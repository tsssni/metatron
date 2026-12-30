#pragma once
#include <metatron/core/infra/type.hpp>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mttr::core {

struct archive final {
    enum struct kind : u8 {
        kernel,
        raygen,
        anyhit,
        intersection,
        visible,
    };

    struct entry final {
        std::string_view key{};
        std::span<byte const> code{};
        kind type = kind::kernel;
        u8 dim = 0;
        u32 sbt = 0;
    };

    std::span<entry const> entries{};

    archive(std::span<entry const> entries) noexcept;
    ~archive() noexcept;
    archive(archive const&) = delete;
    auto operator=(archive const&) -> archive& = delete;

    auto static all() noexcept -> std::vector<archive const*>;
    template<auto F>
    auto static key(std::source_location loc = std::source_location::current()) noexcept -> std::string;
};

template<auto F>
auto archive::key(std::source_location loc) noexcept -> std::string {
    auto sig = std::string_view{__PRETTY_FUNCTION__};
    auto begin = sig.find("F = ");
    if (begin != std::string_view::npos) {
        begin += 4;
        if (begin < sig.size() && sig[begin] == '&') ++begin;
        auto end = sig.find_first_of(";]", begin);
        sig = sig.substr(begin, end - begin);
    }
    auto constexpr tag = std::string_view{"(anonymous namespace)::"};
    auto anon = sig.find(tag);
    if (anon == std::string_view::npos) return std::string{sig};
    auto file = std::string{loc.file_name()};
    for (auto& c : file)
        if (c == '\\') c = '/';
    return file + "::" + std::string{sig.substr(anon + tag.size())};
}

}
