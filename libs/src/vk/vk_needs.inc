// What the GPU's driver must have, all of it: the baseline is RDNA2 and the RTX 3000 series. vk_needs.cpp asks for these rows once,
// at the start, turns on exactly them and ends the game when one is missing; `ounce probe` (ounce/builder/src/probe.rs) reads this
// file as text for the same check, one row a line. What is only for a diagnosis (debug.fault, debug.marks, debug.pstats) is not here.
//
//   NEED_EXTENSION(name)                                       a device extension
//   NEED_GROUP(group, structure, sType, its value, fields)     a feature structure and the VkBool32 in it
//   NEED_CORE(index, field)                                    a field of VkPhysicalDeviceFeatures
//   NEED_FEATURE(group, index, field)                          a field of a group's structure
//   NEED_LIMIT(properties structure, offset, field, least)     (offset: in the structure)
#ifndef NEED_EXTENSION
#define NEED_EXTENSION(name)
#endif
#ifndef NEED_GROUP
#define NEED_GROUP(group, structure, type, value, fields)
#endif
#ifndef NEED_CORE
#define NEED_CORE(index, field)
#endif
#ifndef NEED_FEATURE
#define NEED_FEATURE(group, index, field)
#endif
#ifndef NEED_LIMIT
#define NEED_LIMIT(structure, offset, field, least)
#endif

NEED_EXTENSION(VK_KHR_swapchain)
NEED_EXTENSION(VK_EXT_shader_object)
NEED_EXTENSION(VK_KHR_robustness2)
NEED_EXTENSION(VK_EXT_extended_dynamic_state3)
NEED_EXTENSION(VK_EXT_depth_clip_enable)
NEED_EXTENSION(VK_EXT_provoking_vertex)
NEED_EXTENSION(VK_EXT_mesh_shader)
NEED_EXTENSION(VK_EXT_conditional_rendering)
NEED_EXTENSION(VK_KHR_shader_maximal_reconvergence)
NEED_EXTENSION(VK_KHR_maintenance7)
NEED_EXTENSION(VK_KHR_calibrated_timestamps)
NEED_EXTENSION(VK_EXT_memory_budget)
NEED_EXTENSION(VK_EXT_shader_stencil_export)

NEED_GROUP(core, VkPhysicalDeviceFeatures2, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, 1000059000, 55)
NEED_GROUP(v11, VkPhysicalDeviceVulkan11Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, 49, 12)
NEED_GROUP(v12, VkPhysicalDeviceVulkan12Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, 51, 47)
NEED_GROUP(v13, VkPhysicalDeviceVulkan13Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, 53, 15)
NEED_GROUP(v14, VkPhysicalDeviceVulkan14Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES, 55, 21)
NEED_GROUP(shader_object, VkPhysicalDeviceShaderObjectFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT, 1000482000, 1)
NEED_GROUP(robustness2, VkPhysicalDeviceRobustness2FeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR, 1000286000, 3)
NEED_GROUP(dynamic3, VkPhysicalDeviceExtendedDynamicState3FeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, 1000455000, 31)
NEED_GROUP(depth_clip, VkPhysicalDeviceDepthClipEnableFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT, 1000102000, 1)
NEED_GROUP(provoking_vertex, VkPhysicalDeviceProvokingVertexFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT, 1000254000, 2)
NEED_GROUP(mesh, VkPhysicalDeviceMeshShaderFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, 1000328000, 5)
NEED_GROUP(conditional, VkPhysicalDeviceConditionalRenderingFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT, 1000081001, 2)
NEED_GROUP(reconvergence, VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MAXIMAL_RECONVERGENCE_FEATURES_KHR, 1000434000, 1)
NEED_GROUP(maintenance7, VkPhysicalDeviceMaintenance7FeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_7_FEATURES_KHR, 1000562000, 1)

// The game's draws
NEED_CORE(2, imageCubeArray)
NEED_CORE(3, independentBlend)
NEED_CORE(4, geometryShader)
NEED_CORE(7, dualSrcBlend)
NEED_CORE(9, multiDrawIndirect)
NEED_CORE(10, drawIndirectFirstInstance)
NEED_CORE(11, depthClamp)
NEED_CORE(12, depthBiasClamp)
NEED_CORE(13, fillModeNonSolid)
NEED_CORE(16, largePoints)
NEED_CORE(19, samplerAnisotropy)
NEED_CORE(22, textureCompressionBC)
NEED_CORE(23, occlusionQueryPrecise)
NEED_CORE(54, inheritedQueries)
NEED_FEATURE(v12, 0, samplerMirrorClampToEdge)
NEED_FEATURE(v12, 1, drawIndirectCount)
NEED_FEATURE(v12, 30, samplerFilterMinmax)
NEED_FEATURE(v12, 36, hostQueryReset)
NEED_FEATURE(v12, 37, timelineSemaphore)
NEED_FEATURE(v13, 7, subgroupSizeControl)
NEED_FEATURE(v13, 9, synchronization2)
NEED_FEATURE(v13, 12, dynamicRendering)
NEED_FEATURE(v14, 11, vertexAttributeInstanceRateDivisor)
NEED_FEATURE(v14, 13, indexTypeUint8)
NEED_FEATURE(shader_object, 0, shaderObject)
NEED_FEATURE(dynamic3, 1, extendedDynamicState3DepthClampEnable)
NEED_FEATURE(dynamic3, 2, extendedDynamicState3PolygonMode)
NEED_FEATURE(dynamic3, 3, extendedDynamicState3RasterizationSamples)
NEED_FEATURE(dynamic3, 4, extendedDynamicState3SampleMask)
NEED_FEATURE(dynamic3, 5, extendedDynamicState3AlphaToCoverageEnable)
NEED_FEATURE(dynamic3, 8, extendedDynamicState3ColorBlendEnable)
NEED_FEATURE(dynamic3, 9, extendedDynamicState3ColorBlendEquation)
NEED_FEATURE(dynamic3, 10, extendedDynamicState3ColorWriteMask)
NEED_FEATURE(dynamic3, 14, extendedDynamicState3DepthClipEnable)
NEED_FEATURE(dynamic3, 17, extendedDynamicState3ProvokingVertexMode)
NEED_FEATURE(depth_clip, 0, depthClipEnable)
NEED_FEATURE(provoking_vertex, 0, provokingVertexLast)
// (never taskShader: draws with a task stage of their own lose the device on RDNA2, docs/direct/task-mesh.md; without the feature
// no such shader can be made)
NEED_FEATURE(mesh, 1, meshShader)
NEED_FEATURE(conditional, 0, conditionalRendering)
NEED_FEATURE(maintenance7, 0, maintenance7)

// The null window and the transient pool's buffer: sparse, and what has no memory reads zero
NEED_CORE(44, sparseBinding)
NEED_CORE(45, sparseResidencyBuffer)
NEED_LIMIT(VkPhysicalDeviceProperties, 816, sparseProperties.residencyNonResidentStrict, 1)

// The pools' set (vk_pool.h): 7 view types x 65536 sampled and storage images and 2 x 4096 samplers, updated after bind; a
// draw's push data
NEED_FEATURE(v12, 14, shaderSampledImageArrayNonUniformIndexing)
NEED_FEATURE(v12, 16, shaderStorageImageArrayNonUniformIndexing)
NEED_FEATURE(v12, 21, descriptorBindingSampledImageUpdateAfterBind)
NEED_FEATURE(v12, 22, descriptorBindingStorageImageUpdateAfterBind)
NEED_FEATURE(v12, 26, descriptorBindingUpdateUnusedWhilePending)
NEED_FEATURE(v12, 29, runtimeDescriptorArray)
NEED_FEATURE(robustness2, 2, nullDescriptor)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 604, maxUpdateAfterBindDescriptorsInAllPools, 925696)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 636, maxPerStageDescriptorUpdateAfterBindSamplers, 8192)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 648, maxPerStageDescriptorUpdateAfterBindSampledImages, 458752)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 652, maxPerStageDescriptorUpdateAfterBindStorageImages, 458752)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 660, maxPerStageUpdateAfterBindResources, 925696)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 664, maxDescriptorSetUpdateAfterBindSamplers, 8192)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 684, maxDescriptorSetUpdateAfterBindSampledImages, 458752)
NEED_LIMIT(VkPhysicalDeviceVulkan12Properties, 688, maxDescriptorSetUpdateAfterBindStorageImages, 458752)
NEED_LIMIT(VkPhysicalDeviceProperties, 328, limits.maxPushConstantsSize, 256)

// The shaders: what the translator's SPIR-V declares or relies on (third_party/eden's SetupCapabilities), and the renderer's own
NEED_CORE(6, sampleRateShading)
NEED_CORE(18, multiViewport)
NEED_CORE(25, vertexPipelineStoresAndAtomics)
NEED_CORE(26, fragmentStoresAndAtomics)
NEED_CORE(27, shaderTessellationAndGeometryPointSize)
NEED_CORE(28, shaderImageGatherExtended)
NEED_CORE(29, shaderStorageImageExtendedFormats)
NEED_CORE(31, shaderStorageImageReadWithoutFormat)
NEED_CORE(32, shaderStorageImageWriteWithoutFormat)
NEED_CORE(34, shaderSampledImageArrayDynamicIndexing)
NEED_CORE(36, shaderStorageImageArrayDynamicIndexing)
NEED_CORE(37, shaderClipDistance)
NEED_CORE(39, shaderFloat64)
NEED_CORE(40, shaderInt64)
NEED_CORE(41, shaderInt16)
NEED_CORE(42, shaderResourceResidency)
NEED_CORE(43, shaderResourceMinLod)
NEED_FEATURE(v11, 0, storageBuffer16BitAccess)
NEED_FEATURE(v11, 1, uniformAndStorageBuffer16BitAccess)
NEED_FEATURE(v11, 7, variablePointersStorageBuffer)
NEED_FEATURE(v11, 11, shaderDrawParameters)
NEED_FEATURE(v12, 2, storageBuffer8BitAccess)
NEED_FEATURE(v12, 3, uniformAndStorageBuffer8BitAccess)
NEED_FEATURE(v12, 5, shaderBufferInt64Atomics)
NEED_FEATURE(v12, 6, shaderSharedInt64Atomics)
NEED_FEATURE(v12, 7, shaderFloat16)
NEED_FEATURE(v12, 8, shaderInt8)
NEED_FEATURE(v12, 31, scalarBlockLayout)
NEED_FEATURE(v12, 38, bufferDeviceAddress)
NEED_FEATURE(v12, 44, shaderOutputViewportIndex)
NEED_FEATURE(v12, 45, shaderOutputLayer)
NEED_FEATURE(v12, 46, subgroupBroadcastDynamicId)
NEED_FEATURE(v13, 0, robustImageAccess)
NEED_FEATURE(v13, 5, shaderDemoteToHelperInvocation)
NEED_FEATURE(v13, 14, maintenance4)
NEED_FEATURE(v14, 15, maintenance5)
NEED_FEATURE(reconvergence, 0, shaderMaximalReconvergence)

#undef NEED_EXTENSION
#undef NEED_GROUP
#undef NEED_CORE
#undef NEED_FEATURE
#undef NEED_LIMIT
