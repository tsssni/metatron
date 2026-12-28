#pragma once
#include <metatron/core/infra/type.hpp>
#include <array>
#include <bit>

namespace mttr::core {

// https://github.com/mmp/pbrt-v4/blob/master/src/pbrt/util/math.h
// https://github.com/mmp/pbrt-v4/blob/master/src/pbrt/util/hash.h

template<typename... Args>
auto constexpr murmur_hash(Args... args) noexcept -> u64 {
    auto constexpr n = (sizeof(Args) + ... + 0uz);
    auto constexpr m = 0xc6a4a7935bd1e995ull;
    auto constexpr r = 47ull;
    auto h = 0ull ^ (n * m);
    auto word = 0ull;
    auto rem = 0uz;

    auto flush = [&](u64 k) noexcept {
        k *= m;
        k ^= k >> r;
        k *= m;
        h ^= k;
        h *= m;
    };

    auto push = [&](u64 v, usize bytes) noexcept {
        auto bits = rem * 8uz;
        word |= v << bits;
        rem += bytes;
        if (rem >= 8uz) {
            flush(word);
            rem -= 8uz;
            word = rem > 0uz ? (v >> (64uz - bits)) : 0ull;
        }
    };

    auto feed = [&]<typename T>(T const& arg) noexcept {
        if constexpr (sizeof(T) == 8uz) {
            push(std::bit_cast<u64>(arg), 8uz);
        } else if constexpr (sizeof(T) == 4uz) {
            push(u64(std::bit_cast<u32>(arg)), 4uz);
        } else if constexpr (sizeof(T) == 2uz) {
            push(u64(std::bit_cast<u16>(arg)), 2uz);
        } else if constexpr (sizeof(T) == 1uz) {
            push(u64(std::bit_cast<u8>(arg)), 1uz);
        } else if constexpr (sizeof(T) % 8uz == 0uz) {
            auto words = std::bit_cast<std::array<u64, sizeof(T) / 8uz>>(arg);
            for (auto w : words) push(w, 8uz);
        } else if constexpr (sizeof(T) % 4uz == 0uz) {
            auto words = std::bit_cast<std::array<u32, sizeof(T) / 4uz>>(arg);
            for (auto w : words) push(u64(w), 4uz);
        } else {
            auto bytes = std::bit_cast<std::array<u8, sizeof(T)>>(arg);
            for (auto b : bytes) push(u64(b), 1uz);
        }
    };
    (feed(args), ...);

    if (rem > 0uz) {
        h ^= word;
        h *= m;
    }

    h ^= h >> r;
    h *= m;
    h ^= h >> r;

    return h;
}

auto constexpr mix_bits(u32 x) noexcept -> u32 {
    x ^= (x >> 16);
    x *= 0x7feb352du;
    x ^= (x >> 15);
    x *= 0x846ca68bu;
    x ^= (x >> 16);
    return x;
}

auto constexpr mix_bits(u64 x) noexcept -> u64 {
    x ^= (x >> 31);
    x *= 0x7fb5d329728ea185ull;
    x ^= (x >> 27);
    x *= 0x81dadef4bc2dd44dull;
    x ^= (x >> 33);
    return x;
}

auto constexpr biject_permute(u32 i, u32 n, u32 seed) noexcept -> u32 {
    // set 1 for bits below highest 1
    auto w = n - 1;
    w |= w >> 1;
    w |= w >> 2;
    w |= w >> 4;
    w |= w >> 8;
    w |= w >> 16;

    do {
        i ^= seed;
        i *= 0xe170893d;
        i ^= seed >> 16;
        i ^= (i & w) >> 4;
        i ^= seed >> 8;
        i *= 0x0929eb3f;
        i ^= seed >> 23;
        i ^= (i & w) >> 1;
        i *= 1 | seed >> 27;
        i *= 0x6935fa69;
        i ^= (i & w) >> 11;
        i *= 0x74dcb303;
        i ^= (i & w) >> 2;
        i *= 0x9e501cc3;
        i ^= (i & w) >> 2;
        i *= 0xc860a3df;
        i &= w;
        i ^= i >> 5;
    } while (i >= n);

    return (i + seed) % n;
}

}
