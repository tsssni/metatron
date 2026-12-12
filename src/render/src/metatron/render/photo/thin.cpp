#include <metatron/render/photo/thin.hpp>
#include <metatron/core/distribution/disk.hpp>

namespace mtt::render {

Thin_Lens::Thin_Lens(Descriptor const& d) noexcept
: aperture(d.aperture),
  focal_length(d.focal_length),
  focus_distance(d.focus_distance),
  focal_distance(1.f / (1.f / d.focal_length - 1.f / d.focus_distance)) {}

auto Thin_Lens::sample(fv2 const& o, fv2 const& u) const noexcept -> Lens_Interaction {
    auto center = fv3{0.f};
    auto focused = core::expand(-o, focal_distance) * focus_distance / focal_distance;

    auto radius = focal_distance / aperture / 2.f;
    auto distr = core::Unifrom_Disk_Distribution{};
    auto lens_p = fv3{distr.sample(u) * radius, 0};
    auto direction = core::normalize(focused - lens_p);

    return {{lens_p, direction}, 1.f};
}

}
