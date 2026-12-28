#include <metatron/core/infra/pipeline.hpp>

namespace mttr::core {

pipenc::pipenc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

pipenc::~pipenc() noexcept = default;

}
