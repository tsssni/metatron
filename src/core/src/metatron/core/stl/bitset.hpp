#pragma once
#include <metatron/core/infra/arithmetic.hpp>
#include <metatron/core/stl/print.hpp>
#include <array>
#include <atomic>
#include <bit>

namespace mttr::core {

template<usize N>
struct bitset final {
    static_assert(N > 0 && N % 64uz == 0);
    auto static constexpr cap = N;
    u32 limit = u32(N);
    std::array<std::atomic<u64>, N / 64uz> used{};

    auto take(u32 n = 1u) noexcept -> u32;
    auto put(u32 offset, u32 n = 1u) noexcept -> void;
};

template<usize N>
auto bitset<N>::take(u32 n) noexcept -> u32 {
    if (n == 0u || n > 64u) abort("invalid bitset span: {}", n);
    auto mask = n == 64u ? ~0ull : ((1ull << n) - 1ull);
    auto words = (limit + 63u) / 64u;
    for (auto w = 0u; w < words; ++w) {
        auto cur = used[w].load(std::memory_order::relaxed);
        for (;;) {
            auto free = ~cur;
            if (free == 0ull) break;
            auto base = u32(std::countr_zero(free));
            auto found = maxv<u32>;
            for (auto b = base; b + n <= 64u && w * 64u + b + n <= limit; ++b) {
                if ((cur & (mask << b)) == 0ull) {
                    found = b;
                    break;
                }
            }
            if (found == maxv<u32>) break;
            auto next = cur | (mask << found);
            if (used[w].compare_exchange_weak(cur, next, std::memory_order::acq_rel, std::memory_order::relaxed))
                return w * 64u + found;
        }
    }
    abort("bitset capacity exceeded");
    return maxv<u32>;
}

template<usize N>
auto bitset<N>::put(u32 offset, u32 n) noexcept -> void {
    if (n == 0u || n > 64u || offset + n > limit) abort("invalid bitset put: {}:{}", offset, n);
    auto mask = (n == 64u ? ~0ull : ((1ull << n) - 1ull)) << (offset & 63u);
    used[offset >> 6u].fetch_and(~mask, std::memory_order::release);
}

}
