#include <metatron/render/accel/accel.hpp>
#include <metatron/render/accel/interaction.hpp>
#include <metatron/render/emitter/emitter.hpp>
#include <metatron/render/filter/box.hpp>
#include <metatron/render/filter/gaussian.hpp>
#include <metatron/render/filter/lanczos.hpp>
#include <metatron/render/light/area.hpp>
#include <metatron/render/light/atmosphere.hpp>
#include <metatron/render/light/environment.hpp>
#include <metatron/render/light/infinite.hpp>
#include <metatron/render/light/volume.hpp>
#include <metatron/render/material/conductor.hpp>
#include <metatron/render/material/dielectric.hpp>
#include <metatron/render/material/interface.hpp>
#include <metatron/render/material/lambertian.hpp>
#include <metatron/render/material/plastic.hpp>
#include <metatron/render/media/heterogeneous.hpp>
#include <metatron/render/media/homogeneous.hpp>
#include <metatron/render/media/vaccum.hpp>
#include <metatron/render/monte-carlo/radiative.hpp>
#include <metatron/render/photo/film.hpp>
#include <metatron/render/photo/pinhole.hpp>
#include <metatron/render/photo/thin.hpp>
#include <metatron/render/renderer/transform.hpp>
#include <metatron/render/sampler/halton.hpp>
#include <metatron/render/sampler/independent.hpp>
#include <metatron/render/sampler/z-sobol.hpp>
#include <metatron/render/scene/scene.hpp>
#include <metatron/render/shape/mesh.hpp>
#include <metatron/render/shape/sphere.hpp>
#include <metatron/render/spectra/blackbody.hpp>
#include <metatron/render/spectra/color-space.hpp>
#include <metatron/render/spectra/constant.hpp>
#include <metatron/render/spectra/discrete.hpp>
#include <metatron/render/spectra/rgb.hpp>
#include <metatron/render/spectra/visible.hpp>
#include <metatron/render/texture/checkerboard.hpp>
#include <metatron/render/texture/constant.hpp>
#include <metatron/render/texture/image.hpp>
#include <metatron/render/volume/nanovdb.hpp>
#include <metatron/render/volume/uniform.hpp>
#include <mutex>
#include <ranges>

namespace mttr::render {

Scene::Scene() noexcept {
    auto static once = std::once_flag{};
    std::call_once(once, [] {
        bind<Acceleration, Acceleration, Divider>(
            "recorder",
            +[](Scene& scene, std::string_view entity, std::string_view, External const& ext, Defaults const&) {
                scene.emplace<Acceleration>(entity, scene.device<Divider>(), extract<core::recorder>(ext, "recorder"));
            }
        );
        bind<Divider>(
            std::tuple{&Divider::int_medium, "/medium/vaccum"},
            std::tuple{&Divider::ext_medium, "/medium/vaccum"},
            std::tuple{&Divider::int_to_render, "/hierarchy/medium/vaccum"},
            std::tuple{&Divider::ext_to_render, "/hierarchy/medium/vaccum"}
        );
        bind<Emitter, Emitter, Light, core::Transform, Divider>(
            "recorder",
            +[](Scene& scene, std::string_view entity, std::string_view, External const& ext, Defaults const&) {
                auto radiators = scene.view<Light>()
                    | std::views::transform([&](auto e) { return Radiator{scene.device<Light>(e), scene.device<core::Transform>(e)}; })
                    | std::ranges::to<std::vector>();
                scene.emplace<Emitter>(entity, radiators, scene.device<Divider>(), extract<core::recorder>(ext, "recorder"));
            }
        );
        bind<Box_Filter>();
        bind<Gaussian_Filter>();
        bind<Lanczos_Filter>();
        bind<Area_Light>();
        bind<Volume_Light>();
        bind<Atmosphere_Light>(
            std::tuple{&Atmosphere_Light::Descriptor::r, "/spectra/CIE-X"},
            std::tuple{&Atmosphere_Light::Descriptor::g, "/spectra/CIE-Y"},
            std::tuple{&Atmosphere_Light::Descriptor::b, "/spectra/CIE-Z"},
            std::tuple{&Atmosphere_Light::Descriptor::color_space, "/color-space/sRGB"}
        );
        bind<Environment_Light>(std::tuple{&Environment_Light::Descriptor::color_space, "/color-space/sRGB"});
        bind<Infinite_Light>();
        bind<Lambertian_Material>();
        bind<Dielectric_Material>();
        bind<Rough_Dielectric_Material>();
        bind<Conductor_Material>();
        bind<Rough_Conductor_Material>();
        bind<Plastic_Material>();
        bind<Rough_Plastic_Material>();
        bind<Interface_Material>();
        bind<Heterogeneous_Medium>(
            std::tuple{&Heterogeneous_Medium::Descriptor::sigma_a, "/spectra/zero"},
            std::tuple{&Heterogeneous_Medium::Descriptor::sigma_s, "/spectra/zero"}
        );
        bind<Blackbody_Medium>(
            std::tuple{&Blackbody_Medium::Descriptor::sigma_a, "/spectra/zero"},
            std::tuple{&Blackbody_Medium::Descriptor::sigma_s, "/spectra/zero"}
        );
        bind<Homogeneous_Medium>(
            std::tuple{&Homogeneous_Medium::sigma_a, "/spectra/zero"},
            std::tuple{&Homogeneous_Medium::sigma_s, "/spectra/zero"},
            std::tuple{&Homogeneous_Medium::sigma_e, "/spectra/zero"}
        );
        bind<Vaccum_Phase_Function>();
        bind<Vaccum_Medium>();
        bind<Radiative_Integrator>();
        bind<Film>(
            std::tuple{&Film::Descriptor::r, "/spectra/CIE-X"},
            std::tuple{&Film::Descriptor::g, "/spectra/CIE-Y"},
            std::tuple{&Film::Descriptor::b, "/spectra/CIE-Z"},
            std::tuple{&Film::Descriptor::color_space, "/color-space/sRGB"}
        );
        bind<Pinhole_Lens>();
        bind<Thin_Lens>();
        bind<Local_Transform, core::Transform>();
        bind<Look_At_Transform, core::Transform>();
        bind<Halton_Sampler>();
        bind<Independent_Sampler>();
        bind<Z_Sobol_Sampler>();
        bind<Mesh>();
        bind<Sphere>();
        bind<Blackbody_Spectrum>();
        bind<Color_Space>();
        bind<Constant_Spectrum>();
        bind<Discrete_Spectrum>();
        bind<Rgb_Spectrum>(std::tuple{&Rgb_Spectrum::Descriptor::color_space, "/color-space/sRGB"});
        bind<Visible_Spectrum>();
        bind<Checkerboard_Texture>();
        bind<Constant_Spectrum_Texture>();
        bind<Constant_Vector_Texture>();
        bind<Image_Vector_Texture>();
        bind<Image_Spectrum_Texture>(std::tuple{&Image_Spectrum_Texture::Descriptor::color_space, "/color-space/sRGB"});
        bind<Nanovdb_Volume>();
        bind<Uniform_Volume>();
    });
}

}
