#pragma once
#include <vector>

namespace mttr::core {

struct blas::data final {
    struct node final {
        Bounding_Box bbox;
        union {
            u32 prim;
            u32 right;
        };
        u16 num_prims;
        u8 axis;
        u8 mask;
    };

    std::vector<fv3> vertices;
    std::vector<uv3> indices;
    std::vector<Bounding_Box> boxes;
    std::vector<node> nodes;
    std::vector<u32> prims;

    auto build() noexcept -> void;
    auto operator()(Ray const& r, u32 prim_idx) const noexcept -> blas::hit;
};

struct tlas::data final {
    std::vector<tlas::instance> instances;
    std::vector<fm44> inv_transforms;
    std::vector<blas::data::node> nodes;
    std::vector<u32> order;

    auto build() noexcept -> void;
};

template<auto F>
auto intersect(std::source_location) noexcept -> uptr requires std::same_as<decltype(F), intrfn> || std::same_as<decltype(F), anyfn> {
    return reinterpret_cast<uptr>(F);
}

}
