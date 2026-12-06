#include <metatron/render/photo/film.hpp>

namespace mtt::render {

auto Fixel::operator=(Stochastic_Spectrum const& spectrum) noexcept -> void {
    auto xyz = fv3{
        spectrum(film->r),
        spectrum(film->g),
        spectrum(film->b),
    };
    auto rgb = film->color_space->from_XYZ | xyz;
    auto idx = (pixel[1] * usize(film->image_size[0]) + pixel[0]) * 4uz;
    core::atomic::add(film->image[idx + 0], rgb[0] * weight);
    core::atomic::add(film->image[idx + 1], rgb[1] * weight);
    core::atomic::add(film->image[idx + 2], rgb[2] * weight);
    core::atomic::add(film->image[idx + 3], weight);
}

Film::Film(
    u32 spp,
    u32 depth,
    u32 stride,
    fv2 film_size,
    uv2 image_size,
    Spectrum r,
    Spectrum g,
    Spectrum b,
    Color_Space const* color_space
) noexcept
: spp(spp),
  depth(depth),
  stride(stride),
  film_size(film_size),
  image_size(image_size),
  r(r),
  g(g),
  b(b),
  color_space(color_space),
  image(usize(image_size[0]) * usize(image_size[1]) * 4uz) {
    auto aspect_ratio = f32(image_size[0]) / f32(image_size[1]);
    if (aspect_ratio > 1.f) this->film_size[1] = this->film_size[0] / aspect_ratio;
    else this->film_size[0] = this->film_size[1] * aspect_ratio;
    dxdy = this->film_size / fv2{image_size};
}

auto Film::operator()(
    Filter filter,
    uzv2 const& pixel,
    fv2 const& u
) noexcept -> Fixel {
    auto intr = filter.sample(u);
    auto pxpos = fv2{pixel} + 0.5f + intr.p;
    auto uv = pxpos / fv2{image_size};
    auto fpos = (uv - 0.5f) * fv2{-1.f, 1.f} * film_size;
    auto dxdy = core::sign(fpos + this->dxdy - film_size / 2.f) * this->dxdy;

    return {
        this,
        pixel,
        fpos,
        dxdy,
        core::guarded_div(intr.weight, intr.pdf)
    };
}

}
