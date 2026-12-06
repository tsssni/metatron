#pragma once
#include <metatron/core/infra/quaternion.hpp>
#include <metatron/core/math/transform.hpp>

namespace mtt::render {

struct [[mtt::reflection]] Local_Transform final {
    fv3 translation{0.f};
    fv3 scaling{1.f};
    fq rotation{0.f, 0.f, 0.f, 1.f};

    [[mtt::reflection]] operator core::Transform() const noexcept {
        auto t = fm44{
            {1.f, 0.f, 0.f, translation[0]},
            {0.f, 1.f, 0.f, translation[1]},
            {0.f, 0.f, 1.f, translation[2]},
            {0.f, 0.f, 0.f, 1.f},
        };
        auto s = fm44{scaling[0], scaling[1], scaling[2], 1.f};
        auto r = fm44{rotation};
        return core::Transform{t | r | s};
    }
};

struct [[mtt::reflection]] Look_At_Transform final {
    fv3 position{0.f};
    fv3 look_at{0.f, 0.f, 1.f};
    fv3 up{0.f, 1.f, 0.f};

    [[mtt::reflection]] operator core::Transform() const noexcept {
        auto forward = core::normalize(look_at - position);
        auto right = core::normalize(core::cross(up, forward));
        auto ortho_up = core::normalize(core::cross(forward, right));
        return core::Transform{fm44{
            {right[0], ortho_up[0], forward[0], position[0]},
            {right[1], ortho_up[1], forward[1], position[1]},
            {right[2], ortho_up[2], forward[2], position[2]},
            {0.f, 0.f, 0.f, 1.f},
        }};
    }
};

}
