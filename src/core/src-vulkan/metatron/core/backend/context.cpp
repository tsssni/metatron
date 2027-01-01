#define VMA_IMPLEMENTATION
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/chrono.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/thread.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>

namespace mttr::core {

context::contents::contents() noexcept {
    init_instance();
    init_device();
    init_memory();
    init_heap();
    vkbuf::init(*this);
    vkimg::init(*this);
    vkacc::init(*this);
    init_cache();
    init_pipelines();
}

context::contents::~contents() noexcept {
    if (device) {
        check(vkDeviceWaitIdle(device));
        if (cache) {
            auto size = 0uz;
            check(vkGetPipelineCacheData(device, cache, &size, nullptr));
            auto data = std::vector<byte>(size);
            check(vkGetPipelineCacheData(device, cache, &size, data.data()));
            auto dir = filesystem::instance().cache;
            if (!dir.empty()) {
                std::filesystem::create_directories(dir);
                filesystem::store(dir / "pipeline.bin", data, std::ios::binary);
            }
        }
        for (auto& [_, p] : raygens) {
            if (p.sbt_bda) vkbuf::free(p.sbt_bda);
            vkDestroyPipeline(device, p.pipeline, nullptr);
        }
        for (auto& [_, p] : kernels) vkDestroyPipeline(device, p.pipeline, nullptr);
        vkacc::clear(*this);
        vkimg::clear(*this);
        vkbuf::clear(*this);
        if (allocator) vmaDestroyAllocator(allocator);
        if (pipeline_layout) vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
        if (descriptor_pool) vkDestroyDescriptorPool(device, descriptor_pool, nullptr);
        if (descriptor_layout) vkDestroyDescriptorSetLayout(device, descriptor_layout, nullptr);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
        if (cache) vkDestroyPipelineCache(device, cache, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
}

auto context::contents::init_instance() noexcept -> void {
    auto ai = VkApplicationInfo{
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "metatron",
        .applicationVersion = VK_MAKE_API_VERSION(0, 0, 3, 0),
        .pEngineName = "metatron",
        .engineVersion = VK_MAKE_API_VERSION(0, 0, 3, 0),
        .apiVersion = VK_API_VERSION_1_4,
    };

    auto layer_count = 0u;
    check(vkEnumerateInstanceLayerProperties(&layer_count, nullptr));
    auto layer_props = std::vector<VkLayerProperties>(layer_count);
    check(vkEnumerateInstanceLayerProperties(&layer_count, layer_props.data()));

    auto layers = std::vector<char const*>{};
    auto extensions = std::vector<char const*>{};
    auto constexpr enabled_validation = std::to_array<VkValidationFeatureEnableEXT>({
        VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT,
    });
    auto validation = VkValidationFeaturesEXT{
        .sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT,
        .enabledValidationFeatureCount = u32(enabled_validation.size()),
        .pEnabledValidationFeatures = enabled_validation.data(),
    };
    auto ci = VkInstanceCreateInfo{
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &ai,
    };
    auto constexpr val_layer = "VK_LAYER_KHRONOS_validation";
    if (std::ranges::any_of(layer_props, [&](auto const& p) { return std::string_view{p.layerName} == val_layer; })) {
        layers.push_back(val_layer);
        extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        ci.pNext = &validation;
    }
    ci.enabledLayerCount = u32(layers.size());
    ci.ppEnabledLayerNames = layers.data();
    ci.enabledExtensionCount = u32(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();

    check(vkCreateInstance(&ci, nullptr, &instance));
}

auto context::contents::init_device() noexcept -> void {
    auto constexpr required = std::to_array<char const*>({
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
        VK_EXT_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME,
        VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME,
    });

    auto pd_count = 0u;
    check(vkEnumeratePhysicalDevices(instance, &pd_count, nullptr));
    auto pds = std::vector<VkPhysicalDevice>(pd_count);
    check(vkEnumeratePhysicalDevices(instance, &pd_count, pds.data()));

    for (auto pd : pds) {
        auto props = VkPhysicalDeviceProperties{};
        vkGetPhysicalDeviceProperties(pd, &props);
        if (props.apiVersion < VK_API_VERSION_1_4) continue;

        auto ext_count = 0u;
        check(vkEnumerateDeviceExtensionProperties(pd, nullptr, &ext_count, nullptr));
        auto ext_props = std::vector<VkExtensionProperties>(ext_count);
        check(vkEnumerateDeviceExtensionProperties(pd, nullptr, &ext_count, ext_props.data()));
        auto has_ext = [&](std::string_view name) {
            return std::ranges::any_of(ext_props, [&](auto const& e) { return std::string_view{e.extensionName} == name; });
        };
        if (!std::ranges::all_of(required, has_ext)) continue;

        auto q_count = 0u;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &q_count, nullptr);
        auto families = std::vector<VkQueueFamilyProperties>(q_count);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &q_count, families.data());
        auto constexpr want = VkQueueFlags{0}
            | VK_QUEUE_GRAPHICS_BIT
            | VK_QUEUE_COMPUTE_BIT
            | VK_QUEUE_TRANSFER_BIT;
        auto family = maxv<u32>;
        for (auto i = 0u; i < q_count; ++i)
            if ((families[i].queueFlags & want) == want) {
                family = i;
                break;
            }
        if (family == maxv<u32>) continue;

        auto extensions = std::vector<char const*>{required.begin(), required.end()};
        auto has_omm = has_ext(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
        auto has_unified = has_ext(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
        if (has_omm) extensions.push_back(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
        if (has_unified) extensions.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);

        auto avail_v13 = VkPhysicalDeviceVulkan13Features{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        auto avail = VkPhysicalDeviceFeatures2{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &avail_v13};
        vkGetPhysicalDeviceFeatures2(pd, &avail);

        auto features2 = VkPhysicalDeviceFeatures2{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .features = {
                .samplerAnisotropy = VK_TRUE,
                .textureCompressionASTC_LDR = avail.features.textureCompressionASTC_LDR,
                .textureCompressionBC = avail.features.textureCompressionBC,
                .shaderStorageImageExtendedFormats = VK_TRUE,
                .shaderStorageImageReadWithoutFormat = VK_TRUE,
                .shaderStorageImageWriteWithoutFormat = VK_TRUE,
                .shaderFloat64 = VK_TRUE,
                .shaderInt64 = VK_TRUE,
                .shaderInt16 = VK_TRUE,
            },
        };
        auto v11 = VkPhysicalDeviceVulkan11Features{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
            .storageBuffer16BitAccess = VK_TRUE,
        };
        auto v12 = VkPhysicalDeviceVulkan12Features{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
            .storageBuffer8BitAccess = VK_TRUE,
            .uniformAndStorageBuffer8BitAccess = VK_TRUE,
            .shaderBufferInt64Atomics = VK_TRUE,
            .shaderFloat16 = VK_TRUE,
            .shaderInt8 = VK_TRUE,
            .descriptorIndexing = VK_TRUE,
            .shaderSampledImageArrayNonUniformIndexing = VK_TRUE,
            .shaderStorageImageArrayNonUniformIndexing = VK_TRUE,
            .descriptorBindingSampledImageUpdateAfterBind = VK_TRUE,
            .descriptorBindingStorageImageUpdateAfterBind = VK_TRUE,
            .descriptorBindingPartiallyBound = VK_TRUE,
            .runtimeDescriptorArray = VK_TRUE,
            .scalarBlockLayout = VK_TRUE,
            .uniformBufferStandardLayout = VK_TRUE,
            .shaderSubgroupExtendedTypes = VK_TRUE,
            .timelineSemaphore = VK_TRUE,
            .bufferDeviceAddress = VK_TRUE,
            .vulkanMemoryModel = VK_TRUE,
            .vulkanMemoryModelDeviceScope = VK_TRUE,
        };
        auto v13 = VkPhysicalDeviceVulkan13Features{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
            .synchronization2 = VK_TRUE,
            .textureCompressionASTC_HDR = avail_v13.textureCompressionASTC_HDR,
            .maintenance4 = VK_TRUE,
        };
        auto v14 = VkPhysicalDeviceVulkan14Features{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
            .shaderFloatControls2 = VK_TRUE,
            .maintenance5 = VK_TRUE,
            .maintenance6 = VK_TRUE,
        };
        auto accel = VkPhysicalDeviceAccelerationStructureFeaturesKHR{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,
            .accelerationStructure = VK_TRUE,
            .descriptorBindingAccelerationStructureUpdateAfterBind = VK_TRUE,
        };
        auto rt = VkPhysicalDeviceRayTracingPipelineFeaturesKHR{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR,
            .rayTracingPipeline = VK_TRUE,
        };
        auto reorder = VkPhysicalDeviceRayTracingInvocationReorderFeaturesEXT{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_EXT,
            .rayTracingInvocationReorder = VK_TRUE,
        };
        auto af1 = VkPhysicalDeviceShaderAtomicFloatFeaturesEXT{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT,
            .shaderBufferFloat32Atomics = VK_TRUE,
            .shaderBufferFloat32AtomicAdd = VK_TRUE,
        };
        auto omm = VkPhysicalDeviceOpacityMicromapFeaturesEXT{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT,
            .micromap = VK_TRUE,
        };
        auto unified = VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR,
            .unifiedImageLayouts = VK_TRUE,
        };

        auto* tail = &features2.pNext;
        auto link = [&](auto&... feats) {
            ((*tail = &feats, tail = &feats.pNext), ...);
        };
        link(v11, v12, v13, v14, accel, rt, reorder, af1);
        if (has_omm) link(omm);
        if (has_unified) link(unified);

        auto priorities = std::vector<f32>(families[family].queueCount, 1.f);
        auto qi = VkDeviceQueueCreateInfo{
            .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = family,
            .queueCount = families[family].queueCount,
            .pQueuePriorities = priorities.data(),
        };
        auto di = VkDeviceCreateInfo{
            .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pNext = &features2,
            .queueCreateInfoCount = 1,
            .pQueueCreateInfos = &qi,
            .enabledExtensionCount = u32(extensions.size()),
            .ppEnabledExtensionNames = extensions.data(),
        };
        if (vkCreateDevice(pd, &di, nullptr, &device) != VK_SUCCESS) continue;

        physical = pd;
        queue_family = family;
        queue_count = families[family].queueCount;
        omm_supported = has_omm;
        unified_layouts = has_unified;

        rt_props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR};
        accel_props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR, .pNext = &rt_props};
        subgroup_props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES, .pNext = &accel_props};
        v12_props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES, .pNext = &subgroup_props};
        auto props2 = VkPhysicalDeviceProperties2{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &v12_props};
        vkGetPhysicalDeviceProperties2(pd, &props2);
        device_props = props2.properties;
        vkGetPhysicalDeviceMemoryProperties(pd, &memory_props);
        vk::load(device);
        queues.resize(queue_count);
        qutexes.reserve(queue_count);
        for (auto i = 0u; i < queue_count; ++i) {
            vkGetDeviceQueue(device, queue_family, i, &queues[i]);
            qutexes.push_back(std::make_unique<std::mutex>());
        }
        break;
    }

    if (!device) abort("no vulkan 1.4 device meets requirements");
}

auto context::contents::init_memory() noexcept -> void {
    for (auto i = 0u; i < memory_props.memoryHeapCount; ++i)
        if (memory_props.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            vram_size = std::max(vram_size, usize(memory_props.memoryHeaps[i].size));
    if (vram_size == 0) abort("no vulkan device local heap");

    auto constexpr bar_limit = 512uz * 1024 * 1024;
    auto constexpr rebar_flags = 0
        | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
        | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (auto i = 0u; i < memory_props.memoryTypeCount; ++i) {
        auto type = memory_props.memoryTypes[i];
        auto size = usize(memory_props.memoryHeaps[type.heapIndex].size);
        if ((type.propertyFlags & rebar_flags) == rebar_flags && (size > bar_limit || size == vram_size)) {
            rebar = true;
            break;
        }
    }

    auto ai = VmaAllocatorCreateInfo{
        .flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
        .physicalDevice = physical,
        .device = device,
        .instance = instance,
        .vulkanApiVersion = VK_API_VERSION_1_4,
    };
    check(vmaCreateAllocator(&ai, &allocator));
}

auto context::contents::init_heap() noexcept -> void {
    auto si = VkSamplerCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .mipLodBias = 0.f,
        .anisotropyEnable = VK_TRUE,
        .maxAnisotropy = std::min(16.f, device_props.limits.maxSamplerAnisotropy),
        .compareEnable = VK_FALSE,
        .compareOp = VK_COMPARE_OP_NEVER,
        .minLod = 0.f,
        .maxLod = VK_LOD_CLAMP_NONE,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
        .unnormalizedCoordinates = VK_FALSE,
    };
    check(vkCreateSampler(device, &si, nullptr, &sampler));

    sampled_cap = std::min(65536u, v12_props.maxDescriptorSetUpdateAfterBindSampledImages);
    storage_cap = std::min(65536u, v12_props.maxDescriptorSetUpdateAfterBindStorageImages);
    tlas_cap = std::min(64u, accel_props.maxDescriptorSetUpdateAfterBindAccelerationStructures);

    auto bindings = std::to_array<VkDescriptorSetLayoutBinding>({
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sampled_cap, VK_SHADER_STAGE_ALL, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storage_cap, VK_SHADER_STAGE_ALL, nullptr},
        {2, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, tlas_cap, VK_SHADER_STAGE_ALL, nullptr},
        {3, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL, &sampler},
        {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, nullptr},
    });
    auto constexpr uab = VkDescriptorBindingFlags{0}
        | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT
        | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    auto flags = std::to_array<VkDescriptorBindingFlags>({uab, uab, uab, 0, 0});
    auto fi = VkDescriptorSetLayoutBindingFlagsCreateInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
        .bindingCount = u32(flags.size()),
        .pBindingFlags = flags.data(),
    };
    auto li = VkDescriptorSetLayoutCreateInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext = &fi,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
        .bindingCount = u32(bindings.size()),
        .pBindings = bindings.data(),
    };
    check(vkCreateDescriptorSetLayout(device, &li, nullptr, &descriptor_layout));

    auto pool_sizes = std::to_array<VkDescriptorPoolSize>({
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sampled_cap},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storage_cap},
        {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, tlas_cap},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    });
    auto pi = VkDescriptorPoolCreateInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
        .maxSets = 1,
        .poolSizeCount = u32(pool_sizes.size()),
        .pPoolSizes = pool_sizes.data(),
    };
    check(vkCreateDescriptorPool(device, &pi, nullptr, &descriptor_pool));

    auto ai = VkDescriptorSetAllocateInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptor_pool,
        .descriptorSetCount = 1,
        .pSetLayouts = &descriptor_layout,
    };
    check(vkAllocateDescriptorSets(device, &ai, &descriptor_set));

    auto push = VkPushConstantRange{
        .stageFlags = VK_SHADER_STAGE_ALL,
        .offset = 0,
        .size = sizeof(u64),
    };
    auto pli = VkPipelineLayoutCreateInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &descriptor_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push,
    };
    check(vkCreatePipelineLayout(device, &pli, nullptr, &pipeline_layout));
}

auto context::contents::init_cache() noexcept -> void {
    auto data = std::vector<byte>{};
    if (auto path = filesystem::hit("pipeline.bin"); !path.empty())
        data = filesystem::load(path, std::ios::binary);
    auto ci = VkPipelineCacheCreateInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize = data.size(),
        .pInitialData = data.data(),
    };
    check(vkCreatePipelineCache(device, &ci, nullptr, &cache));
}

auto context::contents::init_pipelines() noexcept -> void {
    auto clock = timer{};
    auto archives = archive::all();
    auto subgroup_size = std::max(1u, subgroup_props.subgroupSize);

    auto shader = [&](std::span<byte const> code) {
        auto ci = VkShaderModuleCreateInfo{
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = code.size(),
            .pCode = (u32 const*)code.data(),
        };
        auto mod = VkShaderModule{};
        check(vkCreateShaderModule(device, &ci, nullptr, &mod));
        return mod;
    };

    auto stage = [](VkShaderStageFlagBits flag, VkShaderModule mod, VkSpecializationInfo const* spec = nullptr) {
        return VkPipelineShaderStageCreateInfo{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = flag,
            .module = mod,
            .pName = "main",
            .pSpecializationInfo = spec,
        };
    };

    auto group = [](VkRayTracingShaderGroupTypeKHR type, u32 general = VK_SHADER_UNUSED_KHR, u32 any = VK_SHADER_UNUSED_KHR, u32 intr = VK_SHADER_UNUSED_KHR) {
        return VkRayTracingShaderGroupCreateInfoKHR{
            .sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR,
            .type = type,
            .generalShader = general,
            .closestHitShader = VK_SHADER_UNUSED_KHR,
            .anyHitShader = any,
            .intersectionShader = intr,
        };
    };

    auto any_entries = std::vector<archive::entry const*>{};
    auto intr_entries = std::vector<archive::entry const*>{};
    auto comp_entries = std::vector<archive::entry const*>{};
    auto rg_total = 0uz;
    for (auto* ar : archives)
        for (auto const& e : ar->entries) {
            if (e.type == archive::kind::kernel) comp_entries.push_back(&e);
            else if (e.type == archive::kind::raygen) ++rg_total;
            else if (e.type == archive::kind::anyhit) any_entries.push_back(&e);
            else if (e.type == archive::kind::intersection) intr_entries.push_back(&e);
        }

    auto anys = std::vector<VkShaderModule>{};
    auto intrs = std::vector<VkShaderModule>{};
    anys.reserve(any_entries.size());
    intrs.reserve(intr_entries.size());
    for (auto* e : any_entries) {
        hit_groups[std::string{e->key}] = 1u + u32(anys.size());
        anys.push_back(shader(e->code));
    }
    for (auto* e : intr_entries) {
        hit_groups[std::string{e->key}] = 1u + u32(anys.size() + intrs.size());
        intrs.push_back(shader(e->code));
    }
    auto hit_total = anys.size() + intrs.size();

    auto log = tty{comp_entries.size() + rg_total};

    auto build_kernels = [&] {
        if (comp_entries.empty()) return;
        auto spec_entry = VkSpecializationMapEntry{.constantID = 0, .offset = 0, .size = sizeof(u32)};
        auto si = VkSpecializationInfo{
            .mapEntryCount = 1,
            .pMapEntries = &spec_entry,
            .dataSize = sizeof(u32),
            .pData = &subgroup_size,
        };
        auto built = std::vector<VkPipeline>(comp_entries.size(), VK_NULL_HANDLE);
        scheduler::sync_parallel(uzv1{comp_entries.size()}, [&](uzv1 id) {
            auto i = id[0];
            auto* e = comp_entries[i];
            auto mod = shader(e->code);
            auto ci = VkComputePipelineCreateInfo{
                .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                .stage = stage(VK_SHADER_STAGE_COMPUTE_BIT, mod, e->dim == 1 ? &si : nullptr),
                .layout = pipeline_layout,
            };
            check(vkCreateComputePipelines(device, cache, 1, &ci, nullptr, &built[i]));
            vkDestroyShaderModule(device, mod, nullptr);
            log("Building Vulkan pipeline {}", e->key);
        });
        for (auto i = 0uz; i < comp_entries.size(); ++i) {
            auto dim = comp_entries[i]->dim;
            auto local = dim == 1 ? uv3{subgroup_size, 1u, 1u} : (dim == 2 ? uv3{8u, 8u, 1u} : uv3{4u, 4u, 4u});
            kernels[std::string{comp_entries[i]->key}] = {built[i], dim, local};
        }
    };

    auto build_raygen = [&](archive::entry const* rg, std::span<VkShaderModule const> vmods) {
        auto rgm = shader(rg->code);
        auto deps = rg->deps;
        auto stages = std::vector<VkPipelineShaderStageCreateInfo>{};
        auto groups = std::vector<VkRayTracingShaderGroupCreateInfoKHR>{};
        stages.reserve(1 + hit_total + deps.size());
        groups.reserve(2 + hit_total + deps.size());

        stages.push_back(stage(VK_SHADER_STAGE_RAYGEN_BIT_KHR, rgm));
        groups.push_back(group(VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, 0));
        groups.push_back(group(VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR));

        for (auto mod : anys) {
            auto s = u32(stages.size());
            stages.push_back(stage(VK_SHADER_STAGE_ANY_HIT_BIT_KHR, mod));
            groups.push_back(group(VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR, VK_SHADER_UNUSED_KHR, s));
        }

        for (auto mod : intrs) {
            auto s = u32(stages.size());
            stages.push_back(stage(VK_SHADER_STAGE_INTERSECTION_BIT_KHR, mod));
            groups.push_back(group(VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, s));
        }

        for (auto sbt : deps) {
            auto s = u32(stages.size());
            stages.push_back(stage(VK_SHADER_STAGE_CALLABLE_BIT_KHR, vmods[sbt]));
            groups.push_back(group(VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, s));
        }

        auto ci = VkRayTracingPipelineCreateInfoKHR{
            .sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR,
            .flags = omm_supported ? VkPipelineCreateFlags(VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT) : 0u,
            .stageCount = u32(stages.size()),
            .pStages = stages.data(),
            .groupCount = u32(groups.size()),
            .pGroups = groups.data(),
            .maxPipelineRayRecursionDepth = 1,
            .layout = pipeline_layout,
        };
        auto op = VkDeferredOperationKHR{};
        check(vkCreateDeferredOperationKHR(device, nullptr, &op));
        auto ppl = VkPipeline{};
        auto res = vkCreateRayTracingPipelinesKHR(device, op, cache, 1, &ci, nullptr, &ppl);
        if (res == VK_OPERATION_DEFERRED_KHR) {
            auto max_c = vkGetDeferredOperationMaxConcurrencyKHR(device, op);
            auto workers = max_c == maxv<u32> ? scheduler::size() : std::min(usize(max_c), scheduler::size());
            scheduler::sync_parallel(uzv1{std::max(1uz, workers)}, [&](uzv1) {
                while (vkDeferredOperationJoinKHR(device, op) == VK_THREAD_IDLE_KHR)
                    std::this_thread::yield();
            });
            check(vkGetDeferredOperationResultKHR(device, op));
        } else if (res != VK_SUCCESS && res != VK_OPERATION_NOT_DEFERRED_KHR) {
            check(res);
        }
        vkDestroyDeferredOperationKHR(device, op, nullptr);
        vkDestroyShaderModule(device, rgm, nullptr);

        auto handle_size = usize(rt_props.shaderGroupHandleSize);
        auto handle_align = usize(rt_props.shaderGroupHandleAlignment);
        auto base_align = usize(rt_props.shaderGroupBaseAlignment);
        auto align_up = [](usize v, usize a) noexcept { return (v + a - 1) / a * a; };

        auto handles = std::vector<byte>(usize(groups.size()) * handle_size);
        check(vkGetRayTracingShaderGroupHandlesKHR(device, ppl, 0, u32(groups.size()), handles.size(), handles.data()));

        auto hit_count = 1uz + hit_total;
        auto call_count = deps.empty() ? 0uz : usize(deps.back()) + 1uz;
        auto stride = align_up(handle_size, handle_align);
        auto sbt_size = 0uz
            + align_up(stride, base_align)
            + align_up(stride * hit_count, base_align)
            + align_up(stride * call_count, base_align);
        auto sbt_mem = vkbuf::create(*this, sbt_size, base_align, heap::coherent);
        std::memset(sbt_mem.mapped, 0, sbt_size);

        auto off = 0uz;
        auto region = [&](usize base, usize count) noexcept -> VkStridedDeviceAddressRegionKHR {
            if (count == 0) return {};
            auto cur = off;
            off += align_up(stride * count, base_align);
            for (auto i = 0uz; i < count; ++i)
                std::memcpy(sbt_mem.mapped + cur + i * stride, handles.data() + (base + i) * handle_size, handle_size);
            return {sbt_mem.bda + cur, stride, stride * count};
        };

        auto rg_sbt = region(0uz, 1uz);
        auto hit_sbt = region(1uz, hit_count);
        auto call_sbt = VkStridedDeviceAddressRegionKHR{};
        if (call_count > 0uz) {
            auto cur = off;
            off += align_up(stride * call_count, base_align);
            for (auto i = 0uz; i < deps.size(); ++i)
                std::memcpy(sbt_mem.mapped + cur + usize(deps[i]) * stride, handles.data() + (1uz + hit_count + i) * handle_size, handle_size);
            call_sbt = {sbt_mem.bda + cur, stride, stride * call_count};
        }
        raygens[std::string{rg->key}] = {ppl, rg_sbt, hit_sbt, call_sbt, sbt_mem.bda};
        log("Building Vulkan pipeline {}", rg->key);
    };

    build_kernels();
    for (auto* ar : archives) {
        auto vis = std::vector<archive::entry const*>{};
        auto rgs = std::vector<archive::entry const*>{};
        for (auto const& e : ar->entries) {
            if (e.type == archive::kind::visible) vis.push_back(&e);
            else if (e.type == archive::kind::raygen) rgs.push_back(&e);
        }
        if (rgs.empty()) continue;

        auto mods = std::vector<VkShaderModule>(vis.size(), VK_NULL_HANDLE);
        for (auto* v : vis) {
            if (v->sbt >= mods.size()) mods.resize(v->sbt + 1uz, VK_NULL_HANDLE);
            mods[v->sbt] = shader(v->code);
        }
        for (auto* rg : rgs) build_raygen(rg, mods);
        for (auto mod : mods)
            if (mod) vkDestroyShaderModule(device, mod, nullptr);
    }
    for (auto mod : anys) vkDestroyShaderModule(device, mod, nullptr);
    for (auto mod : intrs) vkDestroyShaderModule(device, mod, nullptr);
    log.finish();
}

context::context() noexcept
: impl(std::make_unique<contents>()) {
    scheduler::instance();
}

context::~context() noexcept = default;

auto context::init() noexcept -> void {
    context::instance();
}

template struct singleton<context>;

}
