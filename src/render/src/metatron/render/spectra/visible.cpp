#include <metatron/render/spectra/visible.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <fstream>
#include <sstream>

namespace mttr::render {

Visible_Spectrum::Visible_Spectrum(buf<f32> storage) noexcept
: storage(std::move(storage)) {}

Visible_Spectrum::Visible_Spectrum(Descriptor const& d) noexcept
: storage(usize(visible_lambda[1] - visible_lambda[0]) + 1) {
    auto idx = 0;
    auto file = std::ifstream{core::filesystem::find(d.path)};
    storage.map();

    auto line = std::string{};
    while (std::getline(file, line)) {
        if (line.empty() || line.front() == '#') continue;
        if (std::istringstream{line} >> storage[idx]) ++idx;
    }
    storage.unmap();
    file.close();
}

auto Visible_Spectrum::operator()(f32 lambda) const noexcept -> f32 {
    auto idx = usize(core::clamp(core::round(lambda) - visible_lambda[0], 0.f, visible_lambda[1] - visible_lambda[0]));
    return storage[idx];
}

}
