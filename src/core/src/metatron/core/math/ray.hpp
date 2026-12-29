#pragma once
#include <metatron/core/infra/vector.hpp>

namespace mttr::core {

struct Ray final {
    fv3 o;
    fv3 d;
};

struct Ray_Differential final {
    Ray r;
    Ray rx;
    Ray ry;
};

struct Ray_Context final {
    fv4 lambda{};
    Ray r{};
    fv3 n{};
    bool inside{};
};

}
