#include <metatron/render/accel/accel.hpp>
#include <tuple>
#include <vector>

namespace mttr::render {

Acceleration::Acceleration(core::span<twinv<Divider>> divs, core::recorder& recorder) noexcept {
    this->dividers = divs.buffer.ptr;
    auto* hosts = divs ? divs.buffer.host() : nullptr;

    auto blases = std::vector<core::blas>{};
    auto instances = std::vector<core::tlas::instance>{};
    auto map = std::vector<u32>{};

    auto update = [&](auto* ptr) noexcept -> std::tuple<core::blas, uptr, void const*> {
        using S = std::remove_pointer_t<decltype(ptr)>;
        auto* shape = twinv<S>{ptr}.host();
        auto b = core::blas{};

        if constexpr (std::same_as<S, Mesh>) {
            if (!shape->indices) return {};
            b.update(shape->vertices, shape->indices, shape->micromap);
        } else {
            auto n = shape->size();
            if (n == 0) return {};
            auto boxes = std::vector<core::Bounding_Box>(n);
            for (auto j = 0u; j < n; ++j)
                boxes[j] = shape->bounding_box(core::Transform{}, j);
            auto bbuf = buf<core::Bounding_Box>{std::span<core::Bounding_Box>{boxes}};
            b.update({bbuf, boxes.size()});
            recorder.retain(std::move(bbuf));
        }
        return {b, shape->intersect(), (void const*)ptr};
    };

    auto build = [&](core::accelenc& enc, u32 i) noexcept -> void {
        auto* div = &hosts[i];
        auto [b, fn, data] = div->shape.visit(update);
        if (!b) return;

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
    };

    if (divs.size > 0u) {
        auto enc = core::accelenc{recorder};
        for (auto i = 0u; i < divs.size; ++i) build(enc, i);
    }

    if (!instances.empty()) {
        tlas.update(instances);
        core::accelenc{recorder}.build(tlas);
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
