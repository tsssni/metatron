#include <metatron/core/infra/lib.hpp>
#include <metatron/core/stl/singleton.hpp>
#include <algorithm>
#include <mutex>

namespace mttr::core {

namespace {

struct registry final : singleton<registry> {
    std::mutex mutex{};
    std::vector<archive const*> items{};
};

}

archive::archive(std::span<entry const> entries) noexcept
: entries(entries) {
    auto& reg = registry::instance();
    auto lock = std::lock_guard{reg.mutex};
    reg.items.push_back(this);
}

archive::~archive() noexcept {
    auto& reg = registry::instance();
    auto lock = std::lock_guard{reg.mutex};
    std::erase(reg.items, this);
}

auto archive::all() noexcept -> std::vector<archive const*> {
    auto& reg = registry::instance();
    auto lock = std::lock_guard{reg.mutex};
    return reg.items;
}

}
