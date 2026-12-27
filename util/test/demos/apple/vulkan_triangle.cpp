#include <vulkan/vulkan.h>
#include "renderdoc_app.h"

#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#define VK_CHECK(call) do { VkResult result = (call); if (result != VK_SUCCESS) { \
  std::fprintf(stderr, "%s returned %d\n", #call, result); return 1; } } while (false)

int main(int argc, char **argv)
{
  if (argc != 4)
    return 2;

  const char *instanceExtensions[] = {VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME};
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "RenderDoc MoltenVK smoke test";
  app.apiVersion = VK_API_VERSION_1_2;
  VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  instanceInfo.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
  instanceInfo.pApplicationInfo = &app;
  instanceInfo.enabledExtensionCount = 1;
  instanceInfo.ppEnabledExtensionNames = instanceExtensions;
  VkInstance instance;
  VK_CHECK(vkCreateInstance(&instanceInfo, nullptr, &instance));

  uint32_t physicalCount = 0;
  VK_CHECK(vkEnumeratePhysicalDevices(instance, &physicalCount, nullptr));
  if (!physicalCount)
    return 3;
  std::vector<VkPhysicalDevice> physicalDevices(physicalCount);
  VK_CHECK(vkEnumeratePhysicalDevices(instance, &physicalCount, physicalDevices.data()));
  VkPhysicalDevice physical = physicalDevices.front();
  VkPhysicalDeviceProperties properties{};
  vkGetPhysicalDeviceProperties(physical, &properties);
  std::printf("Vulkan physical device: %s\n", properties.deviceName);

  uint32_t familyCount = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, nullptr);
  std::vector<VkQueueFamilyProperties> families(familyCount);
  vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, families.data());
  uint32_t family = 0;
  while (family < familyCount && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
    ++family;
  if (family == familyCount)
    return 4;

  uint32_t extensionCount = 0;
  VK_CHECK(vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, nullptr));
  std::vector<VkExtensionProperties> extensions(extensionCount);
  VK_CHECK(vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, extensions.data()));
  std::vector<const char *> enabledExtensions;
  for (auto &extension : extensions)
    if (!std::strcmp(extension.extensionName, "VK_KHR_portability_subset"))
      enabledExtensions.push_back(extension.extensionName);
  if (enabledExtensions.empty())
    return 5;

  float priority = 1.0f;
  VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queueInfo.queueFamilyIndex = family;
  queueInfo.queueCount = 1;
  queueInfo.pQueuePriorities = &priority;
  VkPhysicalDevicePortabilitySubsetFeaturesKHR portability{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR};
  VkPhysicalDeviceFeatures2 physicalFeatures{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  physicalFeatures.pNext = &portability;
  vkGetPhysicalDeviceFeatures2(physical, &physicalFeatures);
  if (!portability.triangleFans)
    return 5;

  // Keep one portability feature explicitly enabled to exercise its device pNext chain.
  portability = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR};
  portability.triangleFans = VK_TRUE;
  VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  deviceInfo.pNext = &portability;
  deviceInfo.queueCreateInfoCount = 1;
  deviceInfo.pQueueCreateInfos = &queueInfo;
  deviceInfo.enabledExtensionCount = uint32_t(enabledExtensions.size());
  deviceInfo.ppEnabledExtensionNames = enabledExtensions.data();
  VkDevice device;
  VK_CHECK(vkCreateDevice(physical, &deviceInfo, nullptr, &device));
  VkQueue queue;
  vkGetDeviceQueue(device, family, 0, &queue);

  void *layer = dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW);
  auto getAPI = layer ? reinterpret_cast<pRENDERDOC_GetAPI>(dlsym(layer, "RENDERDOC_GetAPI")) : nullptr;
  RENDERDOC_API_1_6_0 *rdoc = nullptr;
  if (!getAPI || !getAPI(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void **>(&rdoc)))
  {
    std::fprintf(stderr, "The implicit RenderDoc layer did not provide its capture API\n");
    return 6;
  }

  constexpr uint32_t dim = 64;
  VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  imageInfo.imageType = VK_IMAGE_TYPE_2D;
  imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
  imageInfo.extent = {dim, dim, 1};
  imageInfo.mipLevels = 1;
  imageInfo.arrayLayers = 1;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                    VK_IMAGE_USAGE_SAMPLED_BIT;
  VkImage image;
  VK_CHECK(vkCreateImage(device, &imageInfo, nullptr, &image));

  VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bufferInfo.size = dim * dim * 4;
  bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VkBuffer buffer;
  VK_CHECK(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer));

  VkPhysicalDeviceMemoryProperties memoryProperties;
  vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
  auto allocate = [&](VkMemoryRequirements req, VkMemoryPropertyFlags flags, VkDeviceMemory *mem) {
    for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i)
    {
      if ((req.memoryTypeBits & (1u << i)) &&
          (memoryProperties.memoryTypes[i].propertyFlags & flags) == flags)
      {
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, i};
        return vkAllocateMemory(device, &alloc, nullptr, mem);
      }
    }
    return VK_ERROR_FEATURE_NOT_PRESENT;
  };
  VkMemoryRequirements imageReq, bufferReq;
  vkGetImageMemoryRequirements(device, image, &imageReq);
  vkGetBufferMemoryRequirements(device, buffer, &bufferReq);
  VkDeviceMemory imageMemory, bufferMemory;
  VK_CHECK(allocate(imageReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &imageMemory));
  VK_CHECK(allocate(bufferReq, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &bufferMemory));
  VK_CHECK(vkBindImageMemory(device, image, imageMemory, 0));
  VK_CHECK(vkBindBufferMemory(device, buffer, bufferMemory, 0));

  VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  viewInfo.image = image;
  viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
  viewInfo.format = imageInfo.format;
  viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkImageView view;
  VK_CHECK(vkCreateImageView(device, &viewInfo, nullptr, &view));

  VkAttachmentDescription attachment{};
  attachment.format = imageInfo.format;
  attachment.samples = imageInfo.samples;
  attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachment.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &ref;
  VkSubpassDependency dependency{0, VK_SUBPASS_EXTERNAL,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                 VK_ACCESS_TRANSFER_READ_BIT, 0};
  VkRenderPassCreateInfo passInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  passInfo.attachmentCount = 1;
  passInfo.pAttachments = &attachment;
  passInfo.subpassCount = 1;
  passInfo.pSubpasses = &subpass;
  passInfo.dependencyCount = 1;
  passInfo.pDependencies = &dependency;
  VkRenderPass pass;
  VK_CHECK(vkCreateRenderPass(device, &passInfo, nullptr, &pass));

  VkFramebufferCreateInfo framebufferInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  framebufferInfo.renderPass = pass;
  framebufferInfo.attachmentCount = 1;
  framebufferInfo.pAttachments = &view;
  framebufferInfo.width = dim;
  framebufferInfo.height = dim;
  framebufferInfo.layers = 1;
  VkFramebuffer framebuffer;
  VK_CHECK(vkCreateFramebuffer(device, &framebufferInfo, nullptr, &framebuffer));

  auto loadShader = [&](const char *path, VkShaderModule *module) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size % sizeof(uint32_t))
      return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<uint32_t> code(static_cast<size_t>(size) / sizeof(uint32_t));
    if (!file.seekg(0).read(reinterpret_cast<char *>(code.data()), size))
      return VK_ERROR_INITIALIZATION_FAILED;

    VkShaderModuleCreateInfo shaderInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    shaderInfo.codeSize = static_cast<size_t>(size);
    shaderInfo.pCode = code.data();
    return vkCreateShaderModule(device, &shaderInfo, nullptr, module);
  };
  VkShaderModule vertex, fragment;
  VK_CHECK(loadShader(argv[2], &vertex));
  VK_CHECK(loadShader(argv[3], &fragment));
  VkPipelineShaderStageCreateInfo stages[] = {
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
       VK_SHADER_STAGE_VERTEX_BIT, vertex, "main"},
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
       VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main"},
  };

  VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  VkPipelineLayout layout;
  VK_CHECK(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout));
  VkPipelineVertexInputStateCreateInfo vertexInput{
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly{
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
  VkViewport viewport{0, 0, dim, dim, 0, 1};
  VkRect2D scissor{{0, 0}, {dim, dim}};
  VkPipelineViewportStateCreateInfo viewportInfo{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewportInfo.viewportCount = 1;
  viewportInfo.pViewports = &viewport;
  viewportInfo.scissorCount = 1;
  viewportInfo.pScissors = &scissor;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = imageInfo.samples;
  VkPipelineColorBlendAttachmentState blendAttachment{};
  blendAttachment.colorWriteMask = 0xf;
  VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blend.attachmentCount = 1;
  blend.pAttachments = &blendAttachment;
  VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pipelineInfo.stageCount = 2;
  pipelineInfo.pStages = stages;
  pipelineInfo.pVertexInputState = &vertexInput;
  pipelineInfo.pInputAssemblyState = &assembly;
  pipelineInfo.pViewportState = &viewportInfo;
  pipelineInfo.pRasterizationState = &raster;
  pipelineInfo.pMultisampleState = &multisample;
  pipelineInfo.pColorBlendState = &blend;
  pipelineInfo.layout = layout;
  pipelineInfo.renderPass = pass;
  VkPipeline pipeline;
  VK_CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline));

  VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  poolInfo.queueFamilyIndex = family;
  VkCommandPool pool;
  VK_CHECK(vkCreateCommandPool(device, &poolInfo, nullptr, &pool));
  VkCommandBufferAllocateInfo cbInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cbInfo.commandPool = pool;
  cbInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cbInfo.commandBufferCount = 1;
  VkCommandBuffer cmd;
  VK_CHECK(vkAllocateCommandBuffers(device, &cbInfo, &cmd));

  rdoc->StartFrameCapture(RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(instance), nullptr);
  if (!rdoc->IsFrameCapturing())
    return 7;

  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
  VkClearValue clear{{{0, 0, 1, 1}}};
  VkRenderPassBeginInfo passBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  passBegin.renderPass = pass;
  passBegin.framebuffer = framebuffer;
  passBegin.renderArea = scissor;
  passBegin.clearValueCount = 1;
  passBegin.pClearValues = &clear;
  vkCmdBeginRenderPass(cmd, &passBegin, VK_SUBPASS_CONTENTS_INLINE);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRenderPass(cmd);

  VkBufferImageCopy copy{};
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageExtent = {dim, dim, 1};
  vkCmdCopyImageToBuffer(cmd, image, attachment.finalLayout, buffer, 1, &copy);
  VK_CHECK(vkEndCommandBuffer(cmd));
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &cmd;
  VK_CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
  VK_CHECK(vkQueueWaitIdle(queue));
  if (!rdoc->EndFrameCapture(RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(instance), nullptr))
    return 8;

  void *pixels = nullptr;
  VK_CHECK(vkMapMemory(device, bufferMemory, 0, VK_WHOLE_SIZE, 0, &pixels));
  const unsigned char green[] = {0, 255, 0, 255};
  const unsigned char blue[] = {0, 0, 255, 255};
  const auto *bytes = static_cast<const unsigned char *>(pixels);
  if (std::memcmp(bytes + 4 * (32 * dim + 32), green, sizeof(green)) ||
      std::memcmp(bytes + 4 * (2 * dim + 2), blue, sizeof(blue)))
  {
    std::fprintf(stderr, "Unexpected pixels in the live Vulkan attachment\n");
    return 9;
  }
  std::printf("Live Vulkan readback matched the green triangle and blue background\n");
  vkUnmapMemory(device, bufferMemory);
  vkDestroyCommandPool(device, pool, nullptr);
  vkDestroyPipeline(device, pipeline, nullptr);
  vkDestroyPipelineLayout(device, layout, nullptr);
  vkDestroyShaderModule(device, fragment, nullptr);
  vkDestroyShaderModule(device, vertex, nullptr);
  vkDestroyFramebuffer(device, framebuffer, nullptr);
  vkDestroyRenderPass(device, pass, nullptr);
  vkDestroyImageView(device, view, nullptr);
  vkDestroyBuffer(device, buffer, nullptr);
  vkDestroyImage(device, image, nullptr);
  vkFreeMemory(device, bufferMemory, nullptr);
  vkFreeMemory(device, imageMemory, nullptr);
  vkDestroyDevice(device, nullptr);
  vkDestroyInstance(instance, nullptr);
  dlclose(layer);
}
