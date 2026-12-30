#pragma once
#include <vulkan/vulkan.h>

#define MTTR_VK_DEVICE(X) \
    X(vkCmdBuildAccelerationStructuresKHR) \
    X(vkCmdBuildMicromapsEXT) \
    X(vkCmdTraceRaysKHR) \
    X(vkCreateAccelerationStructureKHR) \
    X(vkCreateDeferredOperationKHR) \
    X(vkCreateMicromapEXT) \
    X(vkCreateRayTracingPipelinesKHR) \
    X(vkDeferredOperationJoinKHR) \
    X(vkDestroyAccelerationStructureKHR) \
    X(vkDestroyDeferredOperationKHR) \
    X(vkDestroyMicromapEXT) \
    X(vkGetAccelerationStructureBuildSizesKHR) \
    X(vkGetAccelerationStructureDeviceAddressKHR) \
    X(vkGetDeferredOperationMaxConcurrencyKHR) \
    X(vkGetDeferredOperationResultKHR) \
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
