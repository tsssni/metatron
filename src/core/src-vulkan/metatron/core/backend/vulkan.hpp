#pragma once
#include <vulkan/vulkan.h>

#define MTTR_VK_DEVICE(X) \
    X(vkCmdBuildAccelerationStructuresKHR) \
    X(vkCmdBuildMicromapsEXT) \
    X(vkCmdTraceRaysKHR) \
    X(vkCreateAccelerationStructureKHR) \
    X(vkCreateMicromapEXT) \
    X(vkCreateRayTracingPipelinesKHR) \
    X(vkDestroyAccelerationStructureKHR) \
    X(vkDestroyMicromapEXT) \
    X(vkGetAccelerationStructureBuildSizesKHR) \
    X(vkGetAccelerationStructureDeviceAddressKHR) \
    X(vkGetMicromapBuildSizesEXT) \
    X(vkGetRayTracingShaderGroupHandlesKHR)

namespace mttr::core {

#define MTTR_VK_DECL(fn) extern PFN_##fn fn;
MTTR_VK_DEVICE(MTTR_VK_DECL)
#undef MTTR_VK_DECL

namespace vk {

auto load(VkDevice device) noexcept -> void;

}

}
