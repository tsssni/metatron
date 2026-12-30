#include <metatron/core/infra/accel.hpp>
#include <metatron/core/backend/context.hpp>

namespace mttr::core {

namespace omm {

auto support() noexcept -> bool {
    return context::instance().impl->omm_supported;
}

}

struct accelenc::contents final {
    recorder* r;
};

auto hit_group_id(std::string_view key) noexcept -> uptr {
    auto& groups = context::instance().impl->hit_groups;
    auto it = groups.find(std::string{key});
    if (it == groups.end()) abort("unknown vulkan hit group: {}", key);
    return uptr(it->second);
}

auto blas::destroy() noexcept -> void { idx = maxv<u32>; }
auto blas::update(span<bufv<fv3>>, span<bufv<uv3>>, omm::map const&) noexcept -> void {
    abort("vulkan blas::update not implemented yet");
}
auto blas::update(span<bufv<Bounding_Box>>) noexcept -> void {
    abort("vulkan blas::update not implemented yet");
}

auto tlas::destroy() noexcept -> void { idx = maxv<u32>; }
auto tlas::update(span<bufv<instance>>) noexcept -> void {
    abort("vulkan tlas::update not implemented yet");
}
auto tlas::operator()(Ray const&, fv2 const&, u8, bool) const noexcept -> hit {
    abort("vulkan tlas trace not supported on host");
    return {};
}

accelenc::accelenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

accelenc::~accelenc() noexcept = default;

auto accelenc::build(blas) noexcept -> void {
    abort("vulkan accelenc::build(blas) not implemented yet");
}

auto accelenc::build(tlas) noexcept -> void {
    abort("vulkan accelenc::build(tlas) not implemented yet");
}

}
