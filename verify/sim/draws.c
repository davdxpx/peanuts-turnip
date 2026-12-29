// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// For GPUs I have no device of. Build Mesa for the PC with -Dvulkan-drivers=freedreno
// -Dfreedreno-kmds=msm -Dtools=drm-shim -Db_ndebug=false, compile the shaders with glslangValidator, then:
//   FD_CHIP_ID=44041430 FD_RD_DUMP=enable,full FD_RD_DUMP_PATH=out MESA_SHADER_CACHE_DISABLE=1 \
//   LD_PRELOAD=libfreedreno_noop_drm_shim.so ./draws libvulkan_freedreno.so params.spv plain.spv color.spv
//   python3 read_rd.py out/*.rd
// Runs the driver on a simulated GPU (Mesa's drm-shim) and records every kind of draw with vertex
// shaders that do and do not read the draw parameters. Nothing is rendered.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(c) do { VkResult r_ = (c); if (r_) DIE("%s = %d", #c, r_); } while (0)
#define FN(n) PFN_##n n = (PFN_##n)gipa(inst, #n); if (!n) DIE("no " #n)
static VkShaderModule load(PFN_vkCreateShaderModule f, VkDevice d, const char *p) {
   FILE *h = fopen(p, "rb"); if (!h) DIE("%s", p); static uint32_t b[1 << 16]; size_t n = fread(b, 1, sizeof b, h); fclose(h);
   VkShaderModuleCreateInfo i = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = b}; VkShaderModule m; OK(f(d, &i, NULL, &m)); return m; }
int main(int c, char **v) {
   void *lib = dlopen(v[1], RTLD_NOW); if (!lib) DIE("%s", dlerror());
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
   PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
   VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3}; VkInstanceCreateInfo ii = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai}; VkInstance inst; OK(ci(&ii, NULL, &inst));
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceProperties); FN(vkCreateDevice); FN(vkGetDeviceQueue); FN(vkCreateShaderModule); FN(vkCreatePipelineLayout); FN(vkCreateGraphicsPipelines);
   FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer); FN(vkCmdBindPipeline); FN(vkCmdDraw); FN(vkCmdDrawIndexed); FN(vkCmdDrawIndirect); FN(vkCmdDrawIndexedIndirect); FN(vkCmdDrawIndirectCount); FN(vkCmdBindIndexBuffer);
   FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements); FN(vkAllocateMemory); FN(vkBindBufferMemory); FN(vkCreateImage); FN(vkGetImageMemoryRequirements); FN(vkBindImageMemory); FN(vkCreateImageView); FN(vkCmdBeginRendering); FN(vkCmdEndRendering); FN(vkQueueSubmit); FN(vkQueueWaitIdle); FN(vkGetDeviceProcAddr);
   uint32_t n = 1; VkPhysicalDevice pd; VkResult r = vkEnumeratePhysicalDevices(inst, &n, &pd); if (r < 0 || !n) DIE("no device %d", r);
   VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp); printf("device: %s\n", pp.deviceName);
   float one = 1; VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &one};
   VkPhysicalDeviceMultiDrawFeaturesEXT fm = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT, .multiDraw = 1};
   VkPhysicalDeviceVulkan13Features f3 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &fm, .dynamicRendering = 1};
   VkPhysicalDeviceVulkan12Features f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f3, .drawIndirectCount = 1};
   VkPhysicalDeviceVulkan11Features f1 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f2, .shaderDrawParameters = 1};
   VkPhysicalDeviceFeatures f0 = {.multiDrawIndirect = 1, .drawIndirectFirstInstance = 1}; const char *ex[] = {"VK_EXT_multi_draw"};
   VkDeviceCreateInfo di = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f1, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 1, .ppEnabledExtensionNames = ex, .pEnabledFeatures = &f0}; VkDevice d; OK(vkCreateDevice(pd, &di, NULL, &d)); VkQueue q; vkGetDeviceQueue(d, 0, 0, &q);
   PFN_vkCmdDrawMultiEXT multi = (void *)vkGetDeviceProcAddr(d, "vkCmdDrawMultiEXT"); PFN_vkCmdDrawMultiIndexedEXT multix = (void *)vkGetDeviceProcAddr(d, "vkCmdDrawMultiIndexedEXT"); if (!multi || !multix) DIE("no multi draw");
   VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; VkPipelineLayout pl; OK(vkCreatePipelineLayout(d, &li, NULL, &pl));
   VkPipeline pipe[2]; VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM; VkShaderModule fs = load(vkCreateShaderModule, d, v[4]);
   for (int k = 0; k < 2; k++) {
      VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = 1, .module = load(vkCreateShaderModule, d, v[2 + k]), .pName = "main"}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = 16, .module = fs, .pName = "main"}};
      VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = 3};
      VkViewport vp = {0, 0, 256, 256, 0, 1}; VkRect2D sc = {{0, 0}, {256, 256}}; VkPipelineViewportStateCreateInfo vs = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1}; VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
      VkPipelineColorBlendAttachmentState ba = {.colorWriteMask = 15}; VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkPipelineRenderingCreateInfo pr = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt};
      VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &pr, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vs, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .layout = pl};
      OK(vkCreateGraphicsPipelines(d, 0, 1, &gi, NULL, &pipe[k])); }
   VkMemoryRequirements mr; VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 65536, .usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT}; VkBuffer buf; OK(vkCreateBuffer(d, &bi, NULL, &buf)); vkGetBufferMemoryRequirements(d, buf, &mr); VkMemoryAllocateInfo ma = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size}; VkDeviceMemory m; OK(vkAllocateMemory(d, &ma, NULL, &m)); OK(vkBindBufferMemory(d, buf, m, 0));
   VkImageCreateInfo im = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = 1, .format = fmt, .extent = {256, 256, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT}; VkImage img; OK(vkCreateImage(d, &im, NULL, &img)); vkGetImageMemoryRequirements(d, img, &mr); ma.allocationSize = mr.size; OK(vkAllocateMemory(d, &ma, NULL, &m)); OK(vkBindImageMemory(d, img, m, 0));
   VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = 1, .format = fmt, .subresourceRange = {1, 0, 1, 0, 1}}; VkImageView view; OK(vkCreateImageView(d, &iv, NULL, &view));
   VkCommandPoolCreateInfo ki = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; VkCommandPool kp; OK(vkCreateCommandPool(d, &ki, NULL, &kp)); VkCommandBufferAllocateInfo ka = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = kp, .commandBufferCount = 1}; VkCommandBuffer b; OK(vkAllocateCommandBuffers(d, &ka, &b));
   VkCommandBufferBeginInfo bb = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; OK(vkBeginCommandBuffer(b, &bb));
   VkRenderingAttachmentInfo at = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view, .imageLayout = 2, .loadOp = 1, .storeOp = 0}; VkRenderingInfo re = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {256, 256}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &at};
   vkCmdBeginRendering(b, &re); vkCmdBindIndexBuffer(b, buf, 0, 0);
   VkMultiDrawInfoEXT md[3] = {{1, 3}, {2, 3}, {3, 3}}; VkMultiDrawIndexedInfoEXT mx[3] = {{0, 3, 4}, {3, 3, 5}, {6, 3, 6}};
   for (int k = 0; k < 2; k++) {        // 0: reads the parameters, 1: does not
      vkCmdBindPipeline(b, 0, pipe[k]);
      vkCmdDraw(b, 1001 + k, 2, 77, 88); vkCmdDraw(b, 1001 + k, 2, 0, 0); vkCmdDrawIndexed(b, 1011 + k, 2, 7, 55, 66);
      multi(b, 3, md, 1, 9, sizeof md[0]); multix(b, 3, mx, 1, 9, sizeof mx[0], NULL);
      vkCmdDrawIndirect(b, buf, 256, 2, 16); vkCmdDrawIndexedIndirect(b, buf, 512, 2, 20); vkCmdDrawIndirectCount(b, buf, 256, buf, 1024, 4, 16); }
   vkCmdEndRendering(b); OK(vkEndCommandBuffer(b));
   VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &b}; OK(vkQueueSubmit(q, 1, &si, 0)); OK(vkQueueWaitIdle(q)); puts("recorded and submitted"); return 0; }
