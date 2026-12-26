#include <metatron/render/accel/accel.hpp>
#include <vector>

namespace mtt::render {

Acceleration::Acceleration(core::span<twinv<Divider>> divs, core::recorder& recorder) noexcept {
    this->dividers = divs.buffer.ptr;
    auto* hosts = divs ? divs.buffer.host() : nullptr;

    auto enc = core::accelenc{recorder};
    auto blases = std::vector<core::blas>{};
    auto instances = std::vector<core::tlas::instance>{};
    auto map = std::vector<u32>{};

    for (auto i = 0u; i < divs.size; ++i) {
        auto* div = &hosts[i];
        auto fn = div->shape.intersect();
        auto b = core::blas{};
        auto data = (void const*)nullptr;

        if (!fn) {
            auto* mesh = twinv<Mesh>{div->shape.data<Mesh>()}.host();
            if (!mesh->indices) continue;
            b.update(
                core::span{bufv<fv3>{mesh->vertices.buffer.ptr}, mesh->vertices.size},
                core::span{bufv<uv3>{mesh->indices.buffer.ptr}, mesh->indices.size}
            );
        } else {
            auto boxes = std::vector<core::Bounding_Box>{};
            data = div->shape.visit([&](auto* ptr) noexcept -> void const* {
                using S = std::remove_pointer_t<decltype(ptr)>;
                auto* shape = twinv<S>{ptr}.host();
                auto n = shape->size();
                boxes.resize(n);
                for (auto j = 0u; j < n; ++j)
                    boxes[j] = shape->bounding_box(core::Transform{}, j);
                return (void const*)ptr;
            });
            if (boxes.empty()) continue;

            auto bbuf = buf<core::Bounding_Box>{std::span<core::Bounding_Box>{boxes}};
            b.update(core::span{bufv<core::Bounding_Box>{bbuf}, boxes.size()});
            recorder.retain(std::move(bbuf));
        }

        enc.build(b);
        blases.push_back(b);

        auto& transform = *twinv<core::Transform>{(core::Transform*)div->local_to_render}.host();
        auto interface = div->material && div->material.is<Interface_Material>();
        auto mask = u8(interface ? Accel_Mask::interface : Accel_Mask::surface);
        instances.push_back({
            .geometry = b,
            .transform = transform.transform,
            .mask = mask,
            .intersect = fn,
            .data = data,
        });
        map.push_back(i);
    }

    if (!instances.empty()) {
        auto ibuf = buf<core::tlas::instance>{std::span<core::tlas::instance>{instances}};
        tlas.update(core::span{bufv<core::tlas::instance>{ibuf}, instances.size()});
        enc.build(tlas);
        recorder.retain(std::move(ibuf));
    }

    this->blas = {buf<core::blas>{std::span<core::blas>{blases}}, blases.size()};
    this->instances = std::span<u32>{map};
}

auto Acceleration::operator()(core::Ray const& r, Accel_Flags flags, fv2 const& range) const noexcept -> Accel_Interaction {
    if (!tlas) return {};

    auto any_hit = bool(std::to_underlying(flags & Accel_Flags::hit_first));
    auto mask = u8(Accel_Mask::all);
    if (std::to_underlying(flags & Accel_Flags::skip_interface)) mask &= ~u8(Accel_Mask::interface);
    if (std::to_underlying(flags & Accel_Flags::only_interface)) mask &= u8(Accel_Mask::interface);

    auto h = tlas(r, range, mask, any_hit);
    if (!h) return {};
    return {
        .divider = &dividers[instances[h.instance]],
        .primitive = h.primitive,
        .t = h.t,
        .bary = h.bary,
        .front = h.front,
    };
}

}
