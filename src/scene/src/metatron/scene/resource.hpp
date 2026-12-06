#pragma once
#include <metatron/core/infra/prelude.hpp>
#include <algorithm>
#include <string_view>

namespace mtt::scene {

template<usize N>
struct fixed_string final {
    char data[N]{};

    consteval fixed_string(char const (&str)[N]) noexcept {
        std::copy_n(str, N, data);
    }

    auto constexpr view() const noexcept -> std::string_view {
        return {data, N - 1};
    }
};

template<typename T, fixed_string path>
auto constexpr ref = [] {
    struct {
        operator T() const noexcept { return T{}; }
        auto constexpr view() const noexcept -> std::string_view { return path.view(); }
    } r;
    return r;
}();

template<typename T, fixed_string name = "">
extern T ext;

}
