// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// What a driver costs the CPU, without a game:
//   record_bench <driver .so> game.vert.spv game.frag.spv [frames] [cpu core]
// Records and submits what Breath of the Wild sends per frame through Peanuts Native (measured on an
// Adreno 845: about 430 dynamic render passes, 4000 draws, 3400 push descriptor calls, 450 pipeline
// changes, 60 submits). Prints the median time of each kind of call and, where the kernel allows it,
// the instructions, which do not depend on clocks and temperature. The passes are 16x16 pixels, so
// the GPU does not hold the CPU up.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <linux/perf_event.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
#define DFN(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) DIE("no " #name)
enum { PASSES = 430, DRAWS = 4000, SUBMITS = 60, PIPES = 16, IMAGES = 24, SETS = 4 };

static int counter = -1;
static uint64_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static uint64_t instructions(void) { uint64_t v = 0; if (counter >= 0 && read(counter, &v, 8) != 8) v = 0; return v; }
static int by_value(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return (x > y) - (x < y); }

enum { T_BEGIN, T_PASS, T_PIPE, T_PUSH, T_STATE, T_DRAW, T_END, T_SUBMIT, T_ALL, T_N };
static const char *names[T_N] = {"begin command buffer", "render pass begin+end", "bind pipeline", "push descriptors", "vertex buffer + dynamic state", "draw", "end command buffer", "submit", "whole frame"};
static uint64_t ns[T_N], ins[T_N], calls[T_N];
#define TIMED(k, n, code) do { uint64_t i0 = instructions(), t0 = now(); code; ns[k] += now() - t0; ins[k] += instructions() - i0; calls[k] += (n); } while (0)

static VkShaderModule load(PFN_vkCreateShaderModule create, VkDevice d, const char *path) {
   static uint32_t code[1 << 14];
   FILE *f = fopen(path, "rb");
   if (!f) DIE("%s", path);
   size_t n = fread(code, 1, sizeof code, f);
   fclose(f);
   VkShaderModuleCreateInfo i = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code};
   VkShaderModule m;
   OK(create(d, &i, NULL, &m));
   return m;
}

int main(int argc, char **argv) {
   if (argc < 4) DIE("usage: record_bench <driver .so> <vert.spv> <frag.spv> [frames] [cpu core]");
   int frames = argc > 4 ? atoi(argv[4]) : 200;
   if (frames < 1 || frames > 5000) DIE("frames: 1 to 5000");
   if (argc > 5) { cpu_set_t c; CPU_ZERO(&c); CPU_SET(atoi(argv[5]), &c); if (sched_setaffinity(0, sizeof c, &c)) puts("note: could not pin to that core"); }
   struct perf_event_attr pe = {.type = PERF_TYPE_HARDWARE, .size = sizeof pe, .config = PERF_COUNT_HW_INSTRUCTIONS, .exclude_kernel = 1, .exclude_hv = 1};
   counter = syscall(__NR_perf_event_open, &pe, 0, -1, -1, 0);

   void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen: %s", dlerror());
   hwvulkan_module_t *mod = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   hwvulkan_device_t *hal = NULL;
   // on a PC, with Mesa's drm-shim, the driver is a plain ICD
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
   PFN_vkCreateInstance create = gipa ? (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance") : NULL;
   if (mod && !mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) && hal) gipa = hal->GetInstanceProcAddr, create = hal->CreateInstance;
   if (!create) DIE("no Vulkan HAL in the driver");
   VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
   VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
   VkInstance inst;
   OK(create(&ici, NULL, &inst));
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceProperties); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkCreateDevice); FN(vkGetDeviceProcAddr);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties props;
   vkGetPhysicalDeviceProperties(pd, &props);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1};
   const char *ext[] = {VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = ext};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
   DFN(vkGetDeviceQueue); DFN(vkCreateShaderModule); DFN(vkCreateDescriptorSetLayout); DFN(vkCreatePipelineLayout); DFN(vkCreateGraphicsPipelines);
   DFN(vkCreateBuffer); DFN(vkGetBufferMemoryRequirements); DFN(vkAllocateMemory); DFN(vkBindBufferMemory); DFN(vkCreateImage); DFN(vkGetImageMemoryRequirements);
   DFN(vkBindImageMemory); DFN(vkCreateImageView); DFN(vkCreateSampler); DFN(vkCreateCommandPool); DFN(vkAllocateCommandBuffers); DFN(vkCreateFence); DFN(vkWaitForFences);
   DFN(vkResetFences); DFN(vkResetCommandBuffer); DFN(vkBeginCommandBuffer); DFN(vkEndCommandBuffer); DFN(vkCmdPipelineBarrier); DFN(vkCmdBeginRendering); DFN(vkCmdEndRendering);
   DFN(vkCmdBindPipeline); DFN(vkCmdPushDescriptorSetKHR); DFN(vkCmdBindVertexBuffers2); DFN(vkCmdSetViewport); DFN(vkCmdSetScissor); DFN(vkCmdSetCullMode); DFN(vkCmdSetDepthCompareOp);
   DFN(vkCmdSetDepthWriteEnable); DFN(vkCmdBindIndexBuffer); DFN(vkCmdDrawIndexed); DFN(vkQueueSubmit); DFN(vkDeviceWaitIdle);
   VkQueue queue;
   vkGetDeviceQueue(dev, 0, 0, &queue);

   const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
   VkDescriptorSetLayoutBinding b[5] = {{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both}, {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both}, {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both},
      {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, both}, {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4, both}};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR, .bindingCount = 5, .pBindings = b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl};
   VkPipelineLayout layout;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &layout));

   const VkFormat cf = VK_FORMAT_R8G8B8A8_UNORM, df = VK_FORMAT_D32_SFLOAT;
   VkShaderModule vs = load(vkCreateShaderModule, dev, argv[2]), fs = load(vkCreateShaderModule, dev, argv[3]);
   VkPipeline pipe[PIPES];
   for (int i = 0; i < PIPES; i++) {
      VkSpecializationMapEntry me = {0, 0, 4};
      VkSpecializationInfo si = {1, &me, 4, &i};
      VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main", .pSpecializationInfo = &si},
         {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
      VkVertexInputBindingDescription vb = {0, 16, VK_VERTEX_INPUT_RATE_VERTEX};
      VkVertexInputAttributeDescription va = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
      VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vb, .vertexAttributeDescriptionCount = 1, .pVertexAttributeDescriptions = &va};
      VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
      VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
      VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
      VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = 1};
      VkPipelineColorBlendAttachmentState ba = {.blendEnable = i & 1, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE, .colorWriteMask = 15};
      VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
      VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 6, .pDynamicStates = dyn};
      VkPipelineRenderingCreateInfo pr = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cf, .depthAttachmentFormat = df};
      VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &pr, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
         .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = layout};
      OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, NULL, &pipe[i]));
   }

   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 1 << 20, .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT};
   VkBuffer buf;
   OK(vkCreateBuffer(dev, &bi, NULL, &buf));
   VkMemoryRequirements mr;
   vkGetBufferMemoryRequirements(dev, buf, &mr);
   uint32_t type = 0;
   while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory type");
   VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
   VkDeviceMemory mem;
   OK(vkAllocateMemory(dev, &mai, NULL, &mem));
   OK(vkBindBufferMemory(dev, buf, mem, 0));
   VkImage image[IMAGES + 1];
   VkImageView view[IMAGES + 1];
   for (int i = 0; i <= IMAGES; i++) {      // the last one is the depth buffer
      int depth = i == IMAGES;
      VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = depth ? df : cf, .extent = {16, 16, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1,
         .usage = VK_IMAGE_USAGE_SAMPLED_BIT | (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)};
      OK(vkCreateImage(dev, &ii, NULL, &image[i]));
      vkGetImageMemoryRequirements(dev, image[i], &mr);
      type = 0;
      while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory type");
      mai.allocationSize = mr.size; mai.memoryTypeIndex = type;
      OK(vkAllocateMemory(dev, &mai, NULL, &mem));
      OK(vkBindImageMemory(dev, image[i], mem, 0));
      VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = image[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ii.format, .subresourceRange = {depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
      OK(vkCreateImageView(dev, &iv, NULL, &view[i]));
   }
   VkSamplerCreateInfo sai = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
   VkSampler sampler;
   OK(vkCreateSampler(dev, &sai, NULL, &sampler));

   VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool pool;
   OK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
   static VkCommandBuffer cmd[SETS][SUBMITS];
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = SETS * SUBMITS};
   OK(vkAllocateCommandBuffers(dev, &cai, &cmd[0][0]));
   VkFence fence[SETS];
   for (int i = 0; i < SETS; i++) { VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT}; OK(vkCreateFence(dev, &fi, NULL, &fence[i])); }

   static uint64_t t[T_N][5000], n_ins[T_N][5000];
   const int warmup = 20;
   for (int f = -warmup; f < frames; f++) {
      const int set = (f + warmup) % SETS;
      OK(vkWaitForFences(dev, 1, &fence[set], VK_TRUE, UINT64_MAX));
      OK(vkResetFences(dev, 1, &fence[set]));
      memset(ns, 0, sizeof ns); memset(ins, 0, sizeof ins); memset(calls, 0, sizeof calls);
      int pass = 0, draw = 0;
      for (int s = 0; s < SUBMITS; s++) {
         VkCommandBuffer c = cmd[set][s];
         VkCommandBufferBeginInfo bbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
         TIMED(T_BEGIN, 1, OK(vkBeginCommandBuffer(c, &bbi)));
         for (int i = 0; f == -warmup && s == 0 && i <= IMAGES; i++) {
            VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .image = image[i], .subresourceRange = {i == IMAGES ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
         }
         vkCmdBindIndexBuffer(c, buf, 0, VK_INDEX_TYPE_UINT16);
         for (; pass < (s + 1) * PASSES / SUBMITS; pass++) {
            const int target = pass % 8;    // images 0 to 7 are drawn to, 8 and up are sampled
            VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
            vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
            VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[target], .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD};
            VkRenderingAttachmentInfo da = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[IMAGES], .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD};
            VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {16, 16}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ca, .pDepthAttachment = &da};
            TIMED(T_PASS, 0, vkCmdBeginRendering(c, &ri));
            VkViewport vp = {0, 0, 16, 16, 0, 1};
            VkRect2D sc = {{0, 0}, {16, 16}};
            vkCmdSetViewport(c, 0, 1, &vp); vkCmdSetScissor(c, 0, 1, &sc);
            for (int first = 1; draw < (pass + 1) * DRAWS / PASSES; draw++, first = 0) {
               if (first) {
                  TIMED(T_PIPE, 1, vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[pass % PIPES]));
                  vkCmdSetDepthCompareOp(c, VK_COMPARE_OP_LESS_OR_EQUAL); vkCmdSetDepthWriteEnable(c, pass & 1);
               }
               if (first || draw % 7) {
                  VkDescriptorBufferInfo bu[4];
                  VkDescriptorImageInfo im[4];
                  for (int i = 0; i < 4; i++) bu[i] = (VkDescriptorBufferInfo){buf, (draw * 1024 + i * 4096) & 0x7ffff, 1024};
                  for (int i = 0; i < 4; i++) im[i] = (VkDescriptorImageInfo){sampler, view[8 + (draw / 4 + i) % 16], VK_IMAGE_LAYOUT_GENERAL};
                  VkWriteDescriptorSet w[3] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 3, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = bu},
                     {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = bu + 3},
                     {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 4, .descriptorCount = 4, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = im}};
                  // most pushes change the uniform buffers only
                  TIMED(T_PUSH, 1, vkCmdPushDescriptorSetKHR(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, first || draw % 4 == 0 ? 3 : 1, w));
               }
               VkDeviceSize off = draw * 64 & 0xffff, size = 4096, stride = 16;
               TIMED(T_STATE, 1, { vkCmdBindVertexBuffers2(c, 0, 1, &buf, &off, &size, &stride); if (draw % 8 == 0) vkCmdSetCullMode(c, draw & 1); });
               TIMED(T_DRAW, 1, vkCmdDrawIndexed(c, 3, 1, 0, 0, draw & 3));
            }
            TIMED(T_PASS, 1, vkCmdEndRendering(c));
         }
         TIMED(T_END, 1, OK(vkEndCommandBuffer(c)));
         VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
         TIMED(T_SUBMIT, 1, OK(vkQueueSubmit(queue, 1, &si, s == SUBMITS - 1 ? fence[set] : VK_NULL_HANDLE)));
      }
      calls[T_ALL] = 1;
      for (int k = 0; k < T_ALL; k++) ns[T_ALL] += ns[k], ins[T_ALL] += ins[k];
      if (f >= 0) for (int k = 0; k < T_N; k++) t[k][f] = ns[k], n_ins[k][f] = ins[k];
   }
   OK(vkDeviceWaitIdle(dev));
   printf("device: %s, %d frames, median\n%-30s %7s %10s %10s %12s\n", props.deviceName, frames, "", "calls", "ns/call", "us/frame", "instr/call");
   for (int k = 0; k < T_N; k++) {
      qsort(t[k], frames, 8, by_value); qsort(n_ins[k], frames, 8, by_value);
      printf("%-30s %7llu %10.0f %10.1f %12.0f\n", names[k], (unsigned long long)calls[k], (double)t[k][frames / 2] / calls[k], t[k][frames / 2] / 1e3, (double)n_ins[k][frames / 2] / calls[k]);
   }
   return 0;
}
