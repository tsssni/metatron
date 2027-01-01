#include <metal_stdlib>
using namespace metal;
using namespace metal::raytracing;

struct Heap {
    uint64_t sampled;
    uint64_t storage;
    uint64_t tlas;
    uint64_t records;
    sampler samp;
};

struct HitAttr {
    vec<float, 2> bary;
    bool front;
};

struct BoxResult {
    bool accept [[accept_intersection]];
    float distance [[distance]];
};

template<typename Dst, typename Src>
inline Dst mttr_bitcast(Src s) {
    Dst d;
    for (uint32_t i = 0; i < sizeof(Dst); ++i)
        ((thread uint8_t*)&d)[i] = ((thread const uint8_t*)&s)[i];
    return d;
}

template<typename T>
inline T mttr_ld_u(uint64_t addr) {
    T v;
    for (uint32_t i = 0; i < sizeof(T); ++i)
        ((thread uint8_t*)&v)[i] = *(device const uint8_t*)(addr + i);
    return v;
}

template<typename T>
inline void mttr_st_u(uint64_t addr, T v) {
    for (uint32_t i = 0; i < sizeof(T); ++i)
        *(device uint8_t*)(addr + i) = ((thread const uint8_t*)&v)[i];
}

template<typename A, typename T>
inline T mttr_cas(device A* p, T expected, T desired) {
    T cur = expected;
    while (!atomic_compare_exchange_weak_explicit(p, &cur, desired, memory_order_relaxed, memory_order_relaxed)) {
        if (cur != expected) break;
    }
    return cur;
}

template<typename T>
inline T mttr_fshr(T a, T b, T s) {
    constexpr T bits = T(sizeof(T) * 8);
    T sh = s & (bits - T(1));
    return select((b >> sh) | (a << (bits - sh)), b, sh == T(0));
}

template<typename T>
inline T mttr_fshl(T a, T b, T s) {
    constexpr T bits = T(sizeof(T) * 8);
    T sh = s & (bits - T(1));
    return select((a << sh) | (b >> (bits - sh)), a, sh == T(0));
}
