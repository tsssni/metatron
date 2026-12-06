#include <metatron/core/infra/memory.hpp>

namespace mtt::core {

memonc::memonc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

memonc::~memonc() noexcept = default;

}
