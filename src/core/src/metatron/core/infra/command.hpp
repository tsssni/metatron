#pragma once
#include <metatron/core/math/arithmetic.hpp>
#include <metatron/core/stl/singleton.hpp>
#include <memory>
#include <vector>

namespace mtt::core {

struct context final : singleton<context> {
    struct contents;
    std::unique_ptr<contents> impl;

    context() noexcept;
    ~context() noexcept;
    auto static init() noexcept -> void;
};

extern template struct singleton<context>;

struct timeline final {
    struct contents;
    std::unique_ptr<contents> impl;

    timeline() noexcept;
    ~timeline() noexcept;
    timeline(timeline&&) noexcept;
    auto operator=(timeline&&) noexcept -> timeline&;

    auto wait(u64 count, bool block = true) noexcept -> bool;
    auto signal(u64 count) noexcept -> void;
};

struct queue final {
    struct contents;
    std::unique_ptr<contents> impl;

    queue() noexcept;
    ~queue() noexcept;
    queue(queue&&) noexcept;
    auto operator=(queue&&) noexcept -> queue&;

    auto reset() noexcept -> void;
};

struct recorder final {
    struct contents;
    std::unique_ptr<contents> impl;

    recorder(queue* q, std::vector<std::tuple<timeline*, u64>>&& ts) noexcept;
    ~recorder() noexcept;
    recorder(recorder&&) noexcept;
    auto operator=(recorder&&) noexcept -> recorder&;

    template<typename... Ts>
    auto retain(Ts&&... resources) noexcept -> void;
    auto submit(std::vector<std::tuple<timeline*, u64>>&& ts) noexcept -> void;
};

}

#include <metatron/core/backend/command.hpp>
