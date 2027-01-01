#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/subgroup.hpp>

namespace mttr::core {

auto subgroup::size() noexcept -> u32 { return 1u; }

pipenc::pipenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

pipenc::~pipenc() noexcept = default;

auto pipenc::barrier() noexcept -> void {}

}
