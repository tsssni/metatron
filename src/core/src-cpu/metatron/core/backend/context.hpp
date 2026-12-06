#pragma once
#include <metatron/core/backend/accel.hpp>
#include <metatron/core/infra/image.hpp>
#include <memory>
#include <mutex>
#include <vector>

namespace mtt::core {

struct context::contents final {
    std::mutex mutex;
    std::vector<std::unique_ptr<blas::data>> blas_pool;
    std::vector<std::unique_ptr<tlas::data>> tlas_pool;
    std::vector<std::unique_ptr<img::data>> image_pool;
};

}
