#include <metatron/core/backend/vulkan.hpp>

namespace mttr::core {

#define MTTR_VK_DEF(fn) PFN_##fn fn = nullptr;
MTTR_VK_DEVICE(MTTR_VK_DEF)
#undef MTTR_VK_DEF

namespace vk {

auto load(VkDevice device) noexcept -> void {
#define MTTR_VK_LOAD(fn) fn = (PFN_##fn)vkGetDeviceProcAddr(device, #fn);
    MTTR_VK_DEVICE(MTTR_VK_LOAD)
#undef MTTR_VK_LOAD
}

}

}
