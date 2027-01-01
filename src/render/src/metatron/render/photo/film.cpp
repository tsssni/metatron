#include <metatron/render/photo/film.hpp>
#include <metatron/core/distribution/spectrum.hpp>
#include <metatron/core/infra/atomic.hpp>
#include <metatron/core/infra/memory.hpp>

namespace mttr::render {

auto Fixel::operator=(Stochastic_Spectrum const& spectrum) noexcept -> void {
    auto pdf = core::foreach([](f32 l, auto) noexcept { return core::Spectrum_Distribution{}.pdf(l); }, spectrum.lambda);
    auto w = spectrum.value / (4.f * pdf);
    auto xyz = fv3{
        core::sum(w * (spectrum.lambda & *film->r)),
        core::sum(w * (spectrum.lambda & *film->g)),
        core::sum(w * (spectrum.lambda & *film->b)),
    };
    auto rgb = xyz | film->color_space->from_XYZ;
    auto idx = (pixel[1] * usize(film->image_size[0]) + pixel[0]) * 4uz;
    core::atomic::add(film->image[idx + 0], rgb[0] * weight);
    core::atomic::add(film->image[idx + 1], rgb[1] * weight);
    core::atomic::add(film->image[idx + 2], rgb[2] * weight);
    core::atomic::add(film->image[idx + 3], weight);
}

Film::Film(Descriptor const& d, core::recorder& recorder) noexcept
: spp(d.spp),
  depth(d.depth),
  stride(d.stride),
  seed(d.seed),
  film_size(d.film_size),
  image_size(d.image_size),
  r(d.r),
  g(d.g),
  b(d.b),
  color_space(d.color_space),
  image(usize(d.image_size[0]) * usize(d.image_size[1]) * 4uz, 0.f) {
    auto aspect_ratio = f32(image_size[0]) / f32(image_size[1]);
    if (aspect_ratio > 1.f) this->film_size[1] = this->film_size[0] / aspect_ratio;
    else this->film_size[0] = this->film_size[1] * aspect_ratio;
    dxdy = this->film_size / fv2{image_size};
    auto count = usize(image_size[0]) * usize(image_size[1]) * 4uz;
    core::memonc{recorder}.synchronize(core::span{image, count});
}

auto Film::operator()(Filter filter, uv2 const& pixel, fv2 const& u) noexcept -> Fixel {
    auto intr = filter.sample(u);
    auto pxpos = fv2{pixel} + 0.5f + intr.p;
    auto uv = pxpos / fv2{image_size};
    auto fpos = (uv - 0.5f) * fv2{-1.f, 1.f} * film_size;
    auto dxdy = fv2{core::sign<true>(film_size / 2.f - (fpos + this->dxdy))} * this->dxdy;

    return {
        this,
        pixel,
        fpos,
        dxdy,
        core::guarded_div(intr.weight, intr.pdf)
    };
}

}
