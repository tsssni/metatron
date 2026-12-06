#include <metatron/render/accel/accel.hpp>
#include <vector>

namespace mtt::render {

Acceleration::Acceleration(
    scene::Scene::View<Divider> scene,
    core::recorder& recorder
) noexcept {
    auto divs = std::vector<Divider const*>{};
    auto hosts = std::vector<Divider const*>{};
    for (auto entity : scene->view<Divider>()) {
        divs.push_back(scene->device<Divider>(entity));
        hosts.push_back(scene->host<Divider>(entity));
    }
    this->dividers = std::span<Divider const* const>{divs};

    auto enc = core::accelenc{recorder};
    auto instances = std::vector<core::tlas::instance>{};
    auto map = std::vector<u32>{};

    for (auto i = 0u; i < hosts.size(); ++i) {
        auto* div = hosts[i];
        auto fn = div->shape.intersect();
        auto b = core::blas{};
        auto data = (void const*)nullptr;

        if (!fn) {
            auto* mesh = twinv<Mesh const>{div->shape.data<Mesh>()}.map().ptr;
            auto num_prims = mesh->size();
            if (num_prims == 0) continue;

            auto num_indices = num_prims * 3;
            auto max_vert = 0u;
            auto* idx_ptr = (u32*)mesh->indices.ptr;
            for (auto j = 0uz; j < num_indices; ++j)
                if (idx_ptr[j] > max_vert) max_vert = idx_ptr[j];
            auto num_verts = (usize)max_vert + 1;

            b.update(
                core::span<fv3>{bufv<fv3>{mesh->vertices.ptr}, num_verts},
                core::span<u32>{bufv<u32>{idx_ptr}, num_indices}
            );
        } else {
            auto boxes = std::vector<core::Bounding_Box>{};
            data = div->shape.visit([&](auto* ptr) noexcept -> void const* {
                using S = std::remove_pointer_t<decltype(ptr)>;
                auto* shape = twinv<S>{ptr}.map().ptr;
                auto n = shape->size();
                boxes.resize(n);
                for (auto j = 0u; j < n; ++j)
                    boxes[j] = shape->bounding_box(core::Transform{}, j);
                return (void const*)ptr;
            });
            if (boxes.empty()) continue;

            b.update(core::span<core::Bounding_Box>{bufv<core::Bounding_Box>{boxes.data()}, boxes.size()});
        }

        enc.build(b);
        blas.push_back(b);

        auto& transform = *twinv<core::Transform>{(core::Transform*)div->local_to_render}.map().ptr;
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
        tlas.update(core::span<core::tlas::instance>{bufv<core::tlas::instance>{instances.data()}, instances.size()});
        enc.build(tlas);
    }

    this->instances = std::span<u32 const>{map};
}

auto Acceleration::operator()(
    core::Ray const& r,
    Accel_Flags flags, fv2 const& range
) const noexcept -> Accel_Interaction {
    if (!tlas) return {};

    auto any_hit = bool(flags & Accel_Flags::hit_first);
    auto mask = u8(Accel_Mask::all);
    if (flags & Accel_Flags::skip_interface) mask &= ~u8(Accel_Mask::interface);
    if (flags & Accel_Flags::only_interface) mask &= u8(Accel_Mask::interface);

    auto h = tlas(r, range, mask, any_hit);
    if (!h) return {};
    return {
        .divider = dividers[instances[h.instance]],
        .primitive = h.primitive,
        .pos = h.pos,
    };
}

}
