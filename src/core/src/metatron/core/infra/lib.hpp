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
        std::span<u32 const> deps{};
    };

    std::span<entry const> entries{};

    archive(std::span<entry const> entries) noexcept;
    ~archive() noexcept;
    archive(archive const&) = delete;
    auto operator=(archive const&) -> archive& = delete;

    auto static all() noexcept -> std::vector<archive const*>;
    template<auto F, typename... Ts>
    auto static key(std::source_location loc = std::source_location::current()) noexcept -> std::string;
};

template<auto F, typename... Ts>
auto archive::key(std::source_location loc) noexcept -> std::string {
    auto full = std::string_view{__PRETTY_FUNCTION__};
    auto sig = full;
    auto begin = sig.find("F = ");
    if (begin != std::string_view::npos) {
        begin += 4;
        if (begin < sig.size() && sig[begin] == '&') ++begin;
        auto end = begin;
        for (auto depth = 0u; end < sig.size(); ++end) {
            auto c = sig[end];
            if (c == '<') ++depth;
            else if (c == '>' && depth > 0u) --depth;
            else if (depth == 0u && (c == ';' || c == ']' || c == ',')) break;
        }
        sig = sig.substr(begin, end - begin);
    }
    auto args = std::string_view{};
    if constexpr (sizeof...(Ts) > 0) {
        if (sig.find('<') == std::string_view::npos) {
            if (auto tb = full.find("Ts = <"); tb != std::string_view::npos) {
                tb += 5;
                if (auto te = full.rfind('>'); te != std::string_view::npos && te >= tb)
                    args = full.substr(tb, te - tb + 1);
            }
        }
    }
    auto constexpr tag = std::string_view{"(anonymous namespace)::"};
    auto anon = sig.find(tag);
    if (anon == std::string_view::npos) return std::string{sig} + std::string{args};
    auto file = std::string{loc.file_name()};
    for (auto& c : file)
        if (c == '\\') c = '/';
    return file + "::" + std::string{sig.substr(anon + tag.size())} + std::string{args};
}

}
