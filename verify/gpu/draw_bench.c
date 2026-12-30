// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// GPU time of single kinds of rendering, one driver against another:
//   draw_bench <driver .so, or libvulkan.so for the phone's own> mesh.vert.spv mesh.frag.spv
// Each line is the median of the time between two GPU timestamps. The GPU runs under full load before
// each of them, or it would still be raising its clock.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
enum { REPEAT = 7, W = 1280, H = 720 };
enum { PIPE = 1, SET = 2, DEPTH_ONLY = 4, PASSES = 8, CLEAR = 16, BARRIER = 32, BLEND = 64, SMALL = 128, PUSH = 256 };
static int by_value(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static int clock_mhz(void) {
   FILE *f = fopen("/sys/class/kgsl/kgsl-3d0/gpuclk", "r");
   long hz = 0;
   if (f) { if (fscanf(f, "%ld", &hz) != 1) hz = 0; fclose(f); }
   return hz / 1000000;
}

static VkShaderModule shader(PFN_vkCreateShaderModule create, VkDevice d, const char *path) {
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
   if (argc < 4) DIE("usage: draw_bench <driver .so> <mesh.vert.spv> <mesh.frag.spv>");
   void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen: %s", dlerror());
   hwvulkan_module_t *mod = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   hwvulkan_device_t *hal = NULL;
   // "libvulkan.so" is the loader of the system, with the driver of the phone
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
   if (!gipa) gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");   // on a PC, to look at the shader code
   PFN_vkCreateInstance create = gipa ? (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance") : NULL;
   if (mod && !mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) && hal) gipa = hal->GetInstanceProcAddr, create = hal->CreateInstance;
   if (!create) DIE("no Vulkan in there");
   VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
   VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
   VkInstance inst;
   OK(create(&ici, NULL, &inst));
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceProperties); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkCreateDevice); FN(vkGetDeviceQueue); FN(vkCreateShaderModule);
   FN(vkCreateDescriptorSetLayout); FN(vkCreatePipelineLayout); FN(vkCreateGraphicsPipelines); FN(vkCreateImage); FN(vkGetImageMemoryRequirements); FN(vkAllocateMemory); FN(vkBindImageMemory);
   FN(vkCreateImageView); FN(vkCreateSampler); FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets); FN(vkCreateQueryPool); FN(vkCreateCommandPool);
   FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer); FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdPushConstants); FN(vkCmdDraw); FN(vkCmdPipelineBarrier);
   FN(vkCmdResetQueryPool); FN(vkCmdWriteTimestamp); FN(vkCmdBeginRendering); FN(vkCmdEndRendering); FN(vkCmdSetViewport); FN(vkCmdSetScissor); FN(vkQueueSubmit); FN(vkQueueWaitIdle); FN(vkGetQueryPoolResults);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties pp;
   vkGetPhysicalDeviceProperties(pd, &pp);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);

   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   const VkFormat cf = VK_FORMAT_R8G8B8A8_UNORM, df = VK_FORMAT_D32_SFLOAT;
   VkImage image[3];
   VkImageView view[3];
   for (int i = 0; i < 3; i++) {      // color, depth, texture
      VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = i == 1 ? df : cf, .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1,
         .usage = i == 0 ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : i == 1 ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_SAMPLED_BIT};
      OK(vkCreateImage(dev, &ii, NULL, &image[i]));
      VkMemoryRequirements mr;
      vkGetImageMemoryRequirements(dev, image[i], &mr);
      uint32_t type = 0;
      while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory type");
      VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
      VkDeviceMemory mem;
      OK(vkAllocateMemory(dev, &mai, NULL, &mem));
      OK(vkBindImageMemory(dev, image[i], mem, 0));
      VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = image[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ii.format, .subresourceRange = {i == 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
      OK(vkCreateImageView(dev, &iv, NULL, &view[i]));
   }
   VkSamplerCreateInfo sai = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR};
   VkSampler sampler;
   OK(vkCreateSampler(dev, &sai, NULL, &sampler));
   VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2, .poolSizeCount = 1, .pPoolSizes = &ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetLayout sls[2] = {sl, sl};
   VkDescriptorSet set[2];
   VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 2, .pSetLayouts = sls};
   OK(vkAllocateDescriptorSets(dev, &dai, set));
   for (int i = 0; i < 2; i++) {
      VkDescriptorImageInfo di = {sampler, view[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set[i], .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di};
      vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   }
   struct push { float m[16], tint[4], size; };
   VkPushConstantRange pr = {VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(struct push)};
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));

   VkShaderModule vs = shader(vkCreateShaderModule, dev, argv[2]), fs = shader(vkCreateShaderModule, dev, argv[3]);
   VkPipeline pipe[3][8];      // opaque, blended, depth only
   for (int k = 0; k < 24; k++) {
      const int kind = k / 8, variant = k % 8;
      VkSpecializationMapEntry me = {0, 0, 4};
      VkSpecializationInfo si = {1, &me, 4, &variant};
      VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main", .pSpecializationInfo = &si},
         {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main", .pSpecializationInfo = &si}};
      VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
      VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
      VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
      VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
      VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = 1, .depthWriteEnable = kind != 1, .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL};
      VkPipelineColorBlendAttachmentState ba = {.blendEnable = kind == 1, .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .colorWriteMask = kind == 2 ? 0 : 15};
      VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
      VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn};
      VkPipelineRenderingCreateInfo ren = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cf, .depthAttachmentFormat = df};
      VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ren, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
         .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = pl};
      OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, NULL, &pipe[kind][variant]));
   }

   VkQueryPoolCreateInfo qpi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2};
   VkQueryPool qp;
   OK(vkCreateQueryPool(dev, &qpi, NULL, &qp));
   VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool cp;
   OK(vkCreateCommandPool(dev, &cpi, NULL, &cp));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
   VkCommandBuffer c;
   OK(vkAllocateCommandBuffers(dev, &cai, &c));

   // size: part of the width and height that a draw covers, 2 is everything
   static const struct { const char *name; int draws, vertices, what; float size; } tests[] = {
      {"2000 draws of 2 triangles", 2000, 6, 0, 0.05f}, {"+ push constants", 2000, 6, PUSH, 0.05f}, {"+ descriptor set", 2000, 6, SET, 0.05f}, {"+ pipeline", 2000, 6, PIPE, 0.05f},
      {"+ all three", 2000, 6, PUSH | SET | PIPE, 0.05f}, {"1000 draws of 200 triangles", 1000, 600, PUSH, 0.3f}, {"the same, depth only", 1000, 600, PUSH | DEPTH_ONLY, 0.3f},
      {"the same, 128 x 128 image", 1000, 600, PUSH | SMALL, 0.3f}, {"100 draws of 8000 triangles", 100, 24000, PUSH, 1.0f}, {"the same, depth only", 100, 24000, PUSH | DEPTH_ONLY, 1.0f},
      {"20 full screen layers", 20, 24576, 0, 2.0f}, {"the same, blended", 20, 24576, BLEND, 2.0f}, {"200 passes of 1 draw", 200, 6, PASSES, 0.05f}, {"+ barrier between them", 200, 6, PASSES | BARRIER, 0.05f},
      {"+ clear in each", 200, 6, PASSES | BARRIER | CLEAR, 0.05f}, {"200 passes, 128 x 128", 200, 6, PASSES | BARRIER | SMALL, 0.05f}};
   printf("device: %s\n", pp.deviceName);
   for (unsigned t = 0; t < sizeof tests / sizeof *tests; t++) {
      const int w = tests[t].what, kind = w & DEPTH_ONLY ? 2 : w & BLEND ? 1 : 0;
      double us[REPEAT];
      int lowest = 0;
      for (int k = 0; k < REPEAT; k++) {
         VkCommandBufferBeginInfo bbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
         OK(vkBeginCommandBuffer(c, &bbi));
         vkCmdResetQueryPool(c, qp, 0, 2);
         for (int i = 0; i < 3 && t == 0 && k == 0; i++) {
            VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .newLayout = i == 0 ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : i == 1 ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               .image = image[i], .subresourceRange = {i == 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
         }
         struct push p = {.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, .tint = {0.5f, 0.25f, 0.75f, 0.5f}, .size = 2};
         const VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
         const VkPipelineStageFlags att = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
         for (int run = 0; run < 2; run++) {      // 0: about 30 ms of load, 1: the test
            const int small = run && w & SMALL, passes = run && w & PASSES ? tests[t].draws : 1, draws = run ? tests[t].draws / passes : 260;
            const VkRect2D area = {{0, 0}, {small ? 128 : W, small ? 128 : H}};
            if (run) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 0);
            for (int i = 0; i < passes; i++) {
               const VkAttachmentLoadOp color_load = run && w & CLEAR ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
               const VkAttachmentLoadOp depth_load = i == 0 || (run && w & CLEAR) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
               VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[0], .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = color_load};
               VkRenderingAttachmentInfo da = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[1], .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, .loadOp = depth_load, .clearValue.depthStencil.depth = 1};
               VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = area, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ca, .pDepthAttachment = &da};
               vkCmdBeginRendering(c, &ri);
               VkViewport vp = {0, 0, area.extent.width, area.extent.height, 0, 1};
               vkCmdSetViewport(c, 0, 1, &vp);
               vkCmdSetScissor(c, 0, 1, &area);
               vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[run ? kind : 1][0]);
               vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &set[0], 0, NULL);
               p.size = run ? tests[t].size : 2;
               vkCmdPushConstants(c, pl, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof p, &p);
               for (int j = 0; j < draws; j++) {
                  if (run && w & PUSH) { p.tint[0] = j * 0.001f; vkCmdPushConstants(c, pl, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof p, &p); }
                  if (run && w & SET) vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &set[j & 1], 0, NULL);
                  if (run && w & PIPE) vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[kind][j & 7]);
                  vkCmdDraw(c, run ? tests[t].vertices : 24576, 1, 0, 0);
               }
               vkCmdEndRendering(c);
               if (run && w & BARRIER) vkCmdPipelineBarrier(c, att, att, 0, 1, &mb, 0, NULL, 0, NULL);
            }
            if (run) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
            else vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
         }
         OK(vkEndCommandBuffer(c));
         VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
         OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
         usleep(22000);
         const int mhz = clock_mhz();
         if (k == 0 || mhz < lowest) lowest = mhz;
         OK(vkQueueWaitIdle(q));
         uint64_t ts[2];
         OK(vkGetQueryPoolResults(dev, qp, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
         us[k] = (ts[1] - ts[0]) * (double)pp.limits.timestampPeriod / 1000;
      }
      qsort(us, REPEAT, sizeof *us, by_value);
      printf("%-32s %9.1f us  %4d MHz\n", tests[t].name, us[REPEAT / 2], lowest);
   }
   return 0;
}
