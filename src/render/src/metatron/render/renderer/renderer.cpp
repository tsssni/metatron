#include <metatron/render/renderer/renderer.hpp>
#include <metatron/render/monte-carlo/context.hpp>
#include <metatron/render/renderer/transform.hpp>
#include <metatron/render/scene/scene.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/stl/print.hpp>
#include <ImfChannelList.h>
#include <ImfFrameBuffer.h>
#include <ImfHeader.h>
#include <ImfOutputFile.h>
#include <array>

namespace mttr::render {

namespace {

struct Context final {
    twinv<f32> image;
    uv2 size;
};

[[mttr::kernel]] auto normalize(Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= ctx.size[0] || px[1] >= ctx.size[1]) return;
    auto idx = (usize(px[1]) * usize(ctx.size[0]) + usize(px[0])) * 4uz;
    auto w = ctx.image[idx + 3];
    for (auto i = 0uz; i < 4uz; ++i)
        ctx.image[idx + i] = core::guarded_div(ctx.image[idx + i], w);
}

}

auto Renderer::render(core::path const& path, core::path const& output) noexcept -> void {
    auto queue = core::queue{};
    auto timeline = core::timeline{};
    auto signal = 0ull;

    auto scene = Scene{};
    auto defaults = std::vector<Scene::Record>{
        {"/hierarchy/camera/render", "mttr::render::Local_Transform", {"{}"}},
        {"/hierarchy/shape", "mttr::render::Local_Transform", {"{}"}},
        {"/hierarchy/medium", "mttr::render::Local_Transform", {"{}"}},
        {"/hierarchy/light", "mttr::render::Local_Transform", {"{}"}},
        {"/hierarchy/medium/vaccum", "mttr::render::Local_Transform", {"{}"}},
        {"/medium/vaccum", "mttr::render::Vaccum_Medium", {"{}"}},
        {"/spectra/zero", "mttr::render::Constant_Spectrum", {R"({"x":0.0})"}},
        {"/emitter", "mttr::render::Emitter", {"{}"}},
        {"/accel", "mttr::render::Acceleration", {"{}"}},
    };

    auto color_dir = core::filesystem::find("color-space");
    for (auto& entry : std::filesystem::directory_iterator{color_dir}) {
        if (entry.path().extension() != ".color") continue;
        auto stem = entry.path().stem().string();
        auto file = std::ifstream{entry.path()};
        auto rgbw = fm42{};
        for (auto i = 0; i < 4; ++i) file >> rgbw[i][0] >> rgbw[i][1];
        auto illuminant = std::string{};
        auto integral = 0.f;
        file >> illuminant >> integral;
        defaults.push_back({
            std::format("/color-space/{}", stem),
            "mttr::render::Color_Space",
            {std::format(
                R"({{"path":"color-space/{}.coeff","rgbw":[[{},{}],[{},{}],[{},{}],[{},{}]],"illuminant":"{}","illuminant_Y_integral":{}}})",
                stem,
                rgbw[0][0], rgbw[0][1],
                rgbw[1][0], rgbw[1][1],
                rgbw[2][0], rgbw[2][1],
                rgbw[3][0], rgbw[3][1],
                illuminant,
                integral
            )},
        });
    }

    auto spectra_dir = core::filesystem::find("spectra");
    for (auto& entry : std::filesystem::directory_iterator{spectra_dir}) {
        auto ext = entry.path().extension();
        auto stem = entry.path().stem().string();
        auto rel = std::format("spectra/{}", entry.path().filename().string());
        auto spec_entity = std::format("/spectra/{}", stem);
        if (ext == ".vspd") {
            defaults.push_back({spec_entity, "mttr::render::Visible_Spectrum", {std::format(R"({{"path":"{}"}})", rel)}});
        } else if (ext == ".dspd") {
            defaults.push_back({spec_entity, "mttr::render::Discrete_Spectrum", {std::format(R"({{"path":"{}"}})", rel)}});
            if (stem.ends_with(".eta")) {
                auto mat = stem.substr(0, stem.size() - 4);
                defaults.push_back({std::format("/texture/eta/{}", mat), "mttr::render::Constant_Spectrum_Texture", {std::format(R"({{"x":"{}"}})", spec_entity)}});
            } else if (stem.ends_with(".k")) {
                auto mat = stem.substr(0, stem.size() - 2);
                defaults.push_back({std::format("/texture/k/{}", mat), "mttr::render::Constant_Spectrum_Texture", {std::format(R"({{"x":"{}"}})", spec_entity)}});
            }
        }
    }

    scene.load(path, defaults);
    scene.hook(scene.layer<core::Transform>(), [](Scene& s) noexcept {
        auto& wt = *s.host<core::Transform>("/hierarchy/camera");
        auto t = wt.transform;
        auto inv_t = wt.inv_transform;

        auto rt = core::Transform{Local_Transform{
            .translation = -fv3{t[0][3], t[1][3], t[2][3]},
        }};
        t[0][3] = t[1][3] = t[2][3] = 0.f;
        inv_t[0][3] = inv_t[1][3] = inv_t[2][3] = 0.f;

        auto ct = core::Transform{};
        ct.inv_transform = t;
        ct.transform = inv_t;

        *s.host<core::Transform>("/hierarchy/camera/render") = std::move(ct);
        *s.host<core::Transform>("/hierarchy/shape") = rt;
        *s.host<core::Transform>("/hierarchy/medium") = rt;
        *s.host<core::Transform>("/hierarchy/light") = rt;

        auto children = core::table<std::vector<std::string_view>>{};
        for (auto entity : s.view<core::Transform>()) {
            auto slash = entity.find_last_of('/');
            if (slash == std::string_view::npos) continue;
            auto parent = slash == 0 ? std::string_view{"/"} : entity.substr(0, slash);
            if (!s.contains<core::Transform>(parent)) continue;
            children[std::string{parent}].push_back(entity);
        }

        auto trace = [&](this auto&& self, std::string_view entity) noexcept -> void {
            auto it = children.find(entity);
            if (it == children.end()) return;
            auto& parent_t = *s.host<core::Transform>(entity);
            for (auto child : it->second) {
                auto& child_t = *s.host<core::Transform>(child);
                child_t = core::Transform{child_t, parent_t};
                self(child);
            }
        };

        trace("/hierarchy/shape");
        trace("/hierarchy/medium");
        trace("/hierarchy/light");
    });

    auto workers = std::vector<core::timeline>(core::scheduler::size());
    auto recorders = core::thread_list<core::recorder>{[&] { return core::recorder{&queue}; }};
    auto sync = core::recorder{&queue};
    for (auto l = 0u; l < scene.layer(); ++l) {
        for (auto& r : recorders)
            r.begin(signal > 0 ? core::timelines{{&timeline, signal}} : core::timelines{});
        scene.parse(l, {{"recorder", std::ref(recorders)}});

        auto step = u64(l + 1);
        auto waits = core::timelines{};
        waits.reserve(workers.size());
        for (auto i = 0uz; i < workers.size(); ++i) {
            recorders.items[i].submit({{&workers[i], step}});
            waits.emplace_back(&workers[i], step);
        }
        sync.begin(std::move(waits));
        scene.synchronize(l, sync);
        sync.submit({{&timeline, ++signal}});
    }
    timeline.wait(signal);
    for (auto& r : recorders) r.reset();
    sync.reset();

    auto ctx = Monte_Carlo_Context{
        .integrator = scene.device<Integrator>("/integrator"),
        .accel = scene.device<Acceleration>("/accel"),
        .emitter = scene.device<Emitter>("/emitter"),
        .sampler = scene.device<Sampler>("/sampler"),
        .filter = scene.device<Filter>("/filter"),
        .lens = scene.device<Lens>("/lens"),
        .film = scene.device<Film>("/film"),
        .camera = scene.device<core::Transform>("/hierarchy/camera/render"),
    };

    auto integrator = scene.host<Integrator>("/integrator");
    auto* film = scene.host<Film>("/film");
    auto spp = film->spp;
    auto size = film->image_size;
    auto img = Context{film->image, size};
    ctx.seed = film->seed;

    auto constexpr batch = 32u;
    auto start = signal;
    auto progress = core::progress{spp};
    auto monitor = core::scheduler::async_spawn([&] {
        for (auto i = 0u; i < spp; ++i) {
            timeline.wait(start + i + 1u);
            ++progress;
        }
        timeline.wait(start + spp + 1u);
    });

    auto slots = std::array{core::recorder{&queue}, core::recorder{&queue}};
    for (auto i = 0u; i < spp; i += batch) {
        auto slot = (i / batch) & 1u;
        if (i >= 2u * batch) {
            timeline.wait(start + i - batch);
            slots[slot].reset();
        }
        auto end = core::min(i + batch, spp);
        for (auto j = i; j < end; ++j) {
            slots[slot].begin({{&timeline, signal}});
            ctx.sample_index = j;
            integrator.trace(slots[slot], ctx);
            slots[slot].submit({{&timeline, ++signal}});
        }
    }

    auto count = usize(size[0]) * usize(size[1]) * 4uz;
    sync.begin({{&timeline, signal}});
    core::pipenc{sync}.dispatch<normalize>(img, size);
    core::memonc{sync}.synchronize<core::heap::host>(core::span{film->image, count});
    sync.submit({{&timeline, ++signal}});

    monitor.wait();
    for (auto& s : slots) s.reset();
    sync.reset();
    ~progress;

    auto w = i32(size[0]);
    auto h = i32(size[1]);
    auto header = Imf::Header{w, h};
    header.channels().insert("R", Imf::Channel{Imf::FLOAT});
    header.channels().insert("G", Imf::Channel{Imf::FLOAT});
    header.channels().insert("B", Imf::Channel{Imf::FLOAT});

    auto* base = (char*)film->image.host();
    auto xstrd = sizeof(f32) * 4uz;
    auto ystrd = xstrd * usize(size[0]);
    auto fb = Imf::FrameBuffer{};
    fb.insert("R", Imf::Slice{Imf::FLOAT, base + sizeof(f32) * 0uz, xstrd, ystrd});
    fb.insert("G", Imf::Slice{Imf::FLOAT, base + sizeof(f32) * 1uz, xstrd, ystrd});
    fb.insert("B", Imf::Slice{Imf::FLOAT, base + sizeof(f32) * 2uz, xstrd, ystrd});

    auto file = Imf::OutputFile{output.c_str(), header};
    file.setFrameBuffer(fb);
    file.writePixels(h);
}

}
