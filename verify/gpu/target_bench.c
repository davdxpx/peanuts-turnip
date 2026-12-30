// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// What does a render target cost when other formats may view it?
//   target_bench <driver .so, or libvulkan.so for the phone's own> pattern.vert.spv pingpong.frag.spv
// Two images take turns: every pass reads the one and draws over the whole of the other, two times blended.
// Same work each time, only the list of view formats differs. Prints the milliseconds of a pass, the best of 7.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
#define F(n) VK_FORMAT_##n
enum { W = 1920, H = 1080, PASSES = 40, ROUNDS = 7 };
static const struct { const char *name; VkFormat f; int mutable, n; VkFormat list[4]; } kind[] = {
   {"RGBA8, no other format", F(R8G8B8A8_UNORM)},
   {"RGBA8, list with sRGB", F(R8G8B8A8_UNORM), 1, 2, {F(R8G8B8A8_UNORM), F(R8G8B8A8_SRGB)}},
   {"RGBA8, list with R32_UINT", F(R8G8B8A8_UNORM), 1, 2, {F(R8G8B8A8_UNORM), F(R32_UINT)}},
   {"RGBA8, list with BGRA8", F(R8G8B8A8_UNORM), 1, 2, {F(R8G8B8A8_UNORM), F(B8G8R8A8_UNORM)}},
   {"RGBA8, any format", F(R8G8B8A8_UNORM), 1},
   {"RGBA16F, no other format", F(R16G16B16A16_SFLOAT)},
   {"RGBA16F, list with RG32_UINT", F(R16G16B16A16_SFLOAT), 1, 2, {F(R16G16B16A16_SFLOAT), F(R32G32_UINT)}},
   {"RGBA16F, any format", F(R16G16B16A16_SFLOAT), 1},
};

static VkShaderModule shader(PFN_vkCreateShaderModule make, VkDevice d, const char *path) {
   static uint32_t code[1 << 14];
   FILE *f = fopen(path, "rb");
   if (!f) DIE("%s", path);
   size_t n = fread(code, 1, sizeof code, f);
   fclose(f);
   VkShaderModuleCreateInfo i = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code};
   VkShaderModule m;
   OK(make(d, &i, NULL, &m));
   return m;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec * 1e-6; }

int main(int argc, char **argv) {
   void *lib = argc > 3 ? dlopen(argv[1], RTLD_NOW | RTLD_LOCAL) : NULL;
   if (!lib) DIE("usage: target_bench <driver .so> pattern.vert.spv pingpong.frag.spv (%s)", dlerror());
   hwvulkan_module_t *mod = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   hwvulkan_device_t *hal = NULL;
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
   PFN_vkCreateInstance create = gipa ? (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance") : NULL;
   if (mod && !mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) && hal) gipa = hal->GetInstanceProcAddr, create = hal->CreateInstance;
   if (!create) DIE("no Vulkan in there");
   VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
   VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
   VkInstance inst;
   OK(create(&ici, NULL, &inst));
   FN(vkEnumeratePhysicalDevices); FN(vkCreateDevice); FN(vkGetPhysicalDeviceProperties); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkGetDeviceQueue); FN(vkCreateImage);
   FN(vkGetImageMemoryRequirements); FN(vkAllocateMemory); FN(vkBindImageMemory); FN(vkCreateImageView); FN(vkDestroyImageView); FN(vkDestroyImage); FN(vkFreeMemory); FN(vkCreateSampler);
   FN(vkCreateDescriptorSetLayout); FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets); FN(vkCreatePipelineLayout); FN(vkCreateShaderModule);
   FN(vkCreateGraphicsPipelines); FN(vkDestroyPipeline); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer); FN(vkCmdPipelineBarrier);
   FN(vkCmdBeginRendering); FN(vkCmdEndRendering); FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdDraw); FN(vkQueueSubmit); FN(vkQueueWaitIdle);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties pp;
   vkGetPhysicalDeviceProperties(pd, &pp);
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   printf("%s, driver version 0x%x, %dx%d\n", pp.deviceName, pp.driverVersion, W, H);

   VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
   VkSampler sampler;
   OK(vkCreateSampler(dev, &si, NULL, &sampler));
   VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
   VkDescriptorSetLayout sl, sls[2];
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   sls[0] = sls[1] = sl;
   VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2, .poolSizeCount = 1, .pPoolSizes = &ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dsi = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 2, .pSetLayouts = sls};
   VkDescriptorSet set[2];
   OK(vkAllocateDescriptorSets(dev, &dsi, set));
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkPipelineShaderStageCreateInfo st[2];
   for (int i = 0; i < 2; i++)
      st[i] = (VkPipelineShaderStageCreateInfo){VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT,
         .module = shader(vkCreateShaderModule, dev, argv[2 + i]), .pName = "main"};
   VkCommandPoolCreateInfo cpo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool pool;
   OK(vkCreateCommandPool(dev, &cpo, NULL, &pool));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
   VkCommandBuffer c;
   OK(vkAllocateCommandBuffers(dev, &cai, &c));

   for (unsigned k = 0; k < sizeof kind / sizeof *kind; k++) {
      VkImage im[2];
      VkDeviceMemory mem[2];
      VkImageView view[2];
      long size = 0;
      for (int i = 0; i < 2; i++) {
         VkImageFormatListCreateInfo fl = {VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, .viewFormatCount = kind[k].n, .pViewFormats = kind[k].list};
         VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = kind[k].n ? &fl : NULL, .flags = kind[k].mutable ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0,
            .imageType = VK_IMAGE_TYPE_2D, .format = kind[k].f, .extent = {W, H, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT};
         OK(vkCreateImage(dev, &ii, NULL, &im[i]));
         VkMemoryRequirements mr;
         vkGetImageMemoryRequirements(dev, im[i], &mr);
         size = mr.size;
         uint32_t type = 0;
         while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory");
         VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
         OK(vkAllocateMemory(dev, &mai, NULL, &mem[i]));
         OK(vkBindImageMemory(dev, im[i], mem[i], 0));
         VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = kind[k].f,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
         OK(vkCreateImageView(dev, &iv, NULL, &view[i]));
         VkDescriptorImageInfo di = {sampler, view[i], VK_IMAGE_LAYOUT_GENERAL};
         VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set[i], .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di};
         vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
      }
      VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
      VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
      VkViewport vp = {0, 0, W, H, 0, 1};
      VkRect2D area = {{0, 0}, {W, H}};
      VkPipelineViewportStateCreateInfo vs = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &area};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
      VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
      VkPipelineColorBlendAttachmentState ba = {1, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, 15};
      VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkPipelineRenderingCreateInfo ri = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &kind[k].f};
      VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
         .pViewportState = &vs, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .layout = pl};
      VkPipeline draw;
      OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, NULL, &draw));
      VkCommandBufferBeginInfo be = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      OK(vkBeginCommandBuffer(c, &be));
      for (int i = 0; i < PASSES; i++) {
         VkImageMemoryBarrier ib[2];
         for (int j = 0; j < 2; j++)
            ib[j] = (VkImageMemoryBarrier){VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
               .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT, .oldLayout = i ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
               .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = im[j],
               .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
         const VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
         vkCmdPipelineBarrier(c, stages, stages, 0, 0, NULL, 0, NULL, 2, ib);
         VkRenderingAttachmentInfo at = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[i & 1], .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
         VkRenderingInfo rn = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = area, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &at};
         vkCmdBeginRendering(c, &rn);
         vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, draw);
         vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &set[!(i & 1)], 0, NULL);
         vkCmdDraw(c, 3, 2, 0, 0);
         vkCmdEndRendering(c);
      }
      OK(vkEndCommandBuffer(c));
      double best = 1e9;
      for (int i = 0; i < ROUNDS; i++) {
         VkSubmitInfo su = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
         double t = now();
         OK(vkQueueSubmit(q, 1, &su, VK_NULL_HANDLE));
         OK(vkQueueWaitIdle(q));
         t = (now() - t) / PASSES;
         if (t < best) best = t;
      }
      printf("%-30s %6.3f ms a pass, %ld bytes\n", kind[k].name, best, size);
      vkDestroyPipeline(dev, draw, NULL);
      for (int i = 0; i < 2; i++) vkDestroyImageView(dev, view[i], NULL), vkDestroyImage(dev, im[i], NULL), vkFreeMemory(dev, mem[i], NULL);
   }
   return 0;
}
