#pragma once
#include <metatron/core/backend/accel.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/stl/print.hpp>
#include <array>
#include <bit>
#include <memory>
#include <mutex>

namespace mtt::core {

template<typename T, usize cap>
requires(cap % 64 == 0)
struct pool final {
    std::mutex mutex;
    std::array<std::unique_ptr<T>, cap> slots{};
    std::array<u64, cap / 64> used{};

    auto operator[](u32 idx) const noexcept -> T* {
        if (idx >= cap) return nullptr;
        return slots[idx].get();
    }

    auto allocate(std::unique_ptr<T> value) noexcept -> u32 {
        auto lock = std::lock_guard{mutex};
        for (auto w = 0uz; w < used.size(); ++w) {
            auto free = ~used[w];
            if (free == 0) continue;
            auto b = u32(std::countr_zero(free));
            used[w] |= 1ull << b;
            auto idx = u32(w * 64uz + b);
            slots[idx] = std::move(value);
            return idx;
        }
        abort("pool capacity {} exceeded", cap);
        return maxv<u32>;
    }

    auto update(u32& idx, std::unique_ptr<T> value) noexcept -> T* {
        if (idx == maxv<u32>) {
            idx = allocate(std::move(value));
            return slots[idx].get();
        }
        auto lock = std::lock_guard{mutex};
        slots[idx] = std::move(value);
        return slots[idx].get();
    }

    auto ensure(u32& idx) noexcept -> T* {
        if (idx == maxv<u32>) idx = allocate(std::make_unique<T>());
        return slots[idx].get();
    }

    auto destroy(u32& idx) noexcept -> void {
        if (idx >= cap) return;
        auto lock = std::lock_guard{mutex};
        auto w = idx >> 6u;
        auto bit = 1ull << (idx & 63u);
        if (used[w] & bit) {
            slots[idx].reset();
            used[w] &= ~bit;
        }
        idx = maxv<u32>;
    }
};

struct context::contents final {
    pool<blas::data, 65536> blas_pool;
    pool<tlas::data, 64> tlas_pool;
    pool<img::data, 65536> image_pool;
};

}
