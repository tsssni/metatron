#pragma once
#include <metatron/render/spectra/spectrum.hpp>

namespace mttr::render {

struct Light_Interaction final {
    fv4 L;
    fv4 sigma_maj{1.f};
    fv3 wi;
    fv3 p;
    f32 t;
    f32 pdf;
};

}
