#pragma once
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/stl/enum.hpp>

namespace mtt::render {

struct Light_Interaction final {
    fv4 L;
    fv3 wi;
    fv3 p;
    f32 t;
    f32 pdf;
};

enum struct Light_Flags {
    inf = 1 << 1,
};

}
