#include <metatron/render/spectra/discrete.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace mttr::render {

namespace {

auto resample(std::string const& path) noexcept -> buf<f32> {
    auto file = std::ifstream{core::filesystem::find(path)};
    auto line = std::string{};
    auto data = std::vector<fv2>{};
    data.reserve(256);

    while (std::getline(file, line)) {
        if (line.empty() || line.front() == '#') continue;
        auto value = fv2{};
        if (std::istringstream{line} >> value[0] >> value[1]) data.push_back(value);
    }
    file.close();

    auto n = usize(visible_lambda[1] - visible_lambda[0]) + 1uz;
    auto storage = buf<f32>{n};
    storage.map();
    if (data.empty()) {
        std::fill_n(storage.ptr, n, 0.f);
    } else if (data.size() == 1uz) {
        std::fill_n(storage.ptr, n, data[0][1]);
    } else {
        auto idx = 0uz;
        for (auto i = 0uz; i < n; ++i) {
            auto w = core::clamp(visible_lambda[0] + f32(i), data.front()[0], data.back()[0]);
            while (idx + 2uz < data.size() && data[idx + 1uz][0] < w) ++idx;
            auto alpha = core::guarded_div(w - data[idx][0], data[idx + 1uz][0] - data[idx][0]);
            storage[i] = core::lerp(data[idx][1], data[idx + 1uz][1], alpha);
        }
    }
    storage.unmap();
    return storage;
}

}

Discrete_Spectrum::Discrete_Spectrum(Descriptor const& d) noexcept
: visible(resample(d.path)) {}

auto Discrete_Spectrum::operator()(f32 lambda) const noexcept -> f32 {
    return visible(lambda);
}

}
