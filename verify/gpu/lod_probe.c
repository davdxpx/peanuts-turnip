// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Does a driver sample the level of detail that was asked for?
//   lod_probe <driver .so, or libvulkan.so for the phone's own> lod.comp.spv
// Level n of a 256x256 image holds the number n, so a sample returns the level that was read. A driver that
// adds a bias, drops the blend between levels or skips anisotropy gives other numbers. Exit 1 if it does.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
enum { LEVELS = 9, SAMPLES = 25 };

int main(int argc, char **argv) {
   void *lib = argc > 2 ? dlopen(argv[1], RTLD_NOW | RTLD_LOCAL) : NULL;
   if (!lib) DIE("usage: lod_probe <driver .so> lod.comp.spv (%s)", dlerror());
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
   FN(vkEnumeratePhysicalDevices); FN(vkCreateDevice); FN(vkGetPhysicalDeviceProperties); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkGetDeviceQueue);
   FN(vkCreateImage); FN(vkGetImageMemoryRequirements); FN(vkBindImageMemory); FN(vkCreateImageView); FN(vkCreateSampler); FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements);
   FN(vkBindBufferMemory); FN(vkAllocateMemory); FN(vkMapMemory); FN(vkCreateShaderModule); FN(vkCreateDescriptorSetLayout); FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets);
   FN(vkUpdateDescriptorSets); FN(vkCreatePipelineLayout); FN(vkCreateComputePipelines); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer);
   FN(vkCmdPipelineBarrier); FN(vkCmdClearColorImage); FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdDispatch); FN(vkQueueSubmit); FN(vkQueueWaitIdle);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties pp;
   vkGetPhysicalDeviceProperties(pd, &pp);
   printf("%s, driver version 0x%x\n", pp.deviceName, pp.driverVersion);
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkPhysicalDeviceFeatures feat = {.samplerAnisotropy = 1};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .pEnabledFeatures = &feat};
   VkDevice d;
   OK(vkCreateDevice(pd, &dci, NULL, &d));
   VkQueue q;
   vkGetDeviceQueue(d, 0, 0, &q);

   VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R16G16B16A16_SFLOAT, .extent = {256, 256, 1}, .mipLevels = LEVELS, .arrayLayers = 1,
      .samples = 1, .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT};
   VkImage im;
   OK(vkCreateImage(d, &ii, NULL, &im));
   VkMemoryRequirements mr;
   vkGetImageMemoryRequirements(d, im, &mr);
   uint32_t type = 0;
   while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory type");
   VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
   VkDeviceMemory mem;
   OK(vkAllocateMemory(d, &mai, NULL, &mem));
   OK(vkBindImageMemory(d, im, mem, 0));
   const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, LEVELS, 0, 1};
   VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ii.format, .subresourceRange = all};
   VkImageView view;
   OK(vkCreateImageView(d, &iv, NULL, &view));

   VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
   VkBuffer buf;
   OK(vkCreateBuffer(d, &bi, NULL, &buf));
   vkGetBufferMemoryRequirements(d, buf, &mr);
   const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
   type = 0;
   while (!(mr.memoryTypeBits >> type & 1) || (mp.memoryTypes[type].propertyFlags & host) != host) if (++type == mp.memoryTypeCount) DIE("no host memory");
   mai.allocationSize = mr.size; mai.memoryTypeIndex = type;
   VkDeviceMemory bmem;
   float *out;
   OK(vkAllocateMemory(d, &mai, NULL, &bmem));
   OK(vkBindBufferMemory(d, buf, bmem, 0));
   OK(vkMapMemory(d, bmem, 0, VK_WHOLE_SIZE, 0, (void **)&out));

   static uint32_t code[1 << 14];
   FILE *f = fopen(argv[2], "rb");
   if (!f) DIE("%s", argv[2]);
   VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = fread(code, 1, sizeof code, f), .pCode = code};
   fclose(f);
   VkShaderModule sm;
   OK(vkCreateShaderModule(d, &smi, NULL, &sm));
   VkDescriptorSetLayoutBinding b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT}, {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT}};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(d, &sli, NULL, &sl));
   VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(d, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dsi = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &sl};
   VkDescriptorSet set;
   OK(vkAllocateDescriptorSets(d, &dsi, &set));
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(d, &pli, NULL, &pl));
   VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl,
      .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main"}};
   VkPipeline pipe;
   OK(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &cpi, NULL, &pipe));
   VkCommandPoolCreateInfo cpo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool pool;
   OK(vkCreateCommandPool(d, &cpo, NULL, &pool));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
   VkCommandBuffer c;
   OK(vkAllocateCommandBuffers(d, &cai, &c));

   static const struct { const char *name; int blend; float aniso, bias; } kind[] = {
      {"blend of two levels", 1, 1, 0}, {"nearest level", 0, 1, 0}, {"blend, bias -1", 1, 1, -1}, {"anisotropy 4", 1, 4, 0}, {"anisotropy 16", 1, 16, 0},
   };
   int bad = 0;
   for (unsigned k = 0; k < sizeof kind / sizeof *kind; k++) {
      VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .maxLod = VK_LOD_CLAMP_NONE, .mipLodBias = kind[k].bias,
         .mipmapMode = kind[k].blend ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST, .anisotropyEnable = kind[k].aniso > 1, .maxAnisotropy = kind[k].aniso};
      VkSampler s;
      OK(vkCreateSampler(d, &si, NULL, &s));
      VkDescriptorImageInfo di = {s, view, VK_IMAGE_LAYOUT_GENERAL};
      VkDescriptorBufferInfo db = {buf, 0, VK_WHOLE_SIZE};
      VkWriteDescriptorSet w[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di},
         {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &db}};
      vkUpdateDescriptorSets(d, 2, w, 0, NULL);
      VkCommandBufferBeginInfo be = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      OK(vkBeginCommandBuffer(c, &be));
      VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = im, .subresourceRange = all};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
      for (uint32_t l = 0; l < LEVELS; l++) {
         VkClearColorValue v = {.float32 = {l, l, l, l}};
         VkImageSubresourceRange level = {VK_IMAGE_ASPECT_COLOR_BIT, l, 1, 0, 1};
         vkCmdClearColorImage(c, im, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &level);
      }
      ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; ib.dstAccessMask = VK_ACCESS_SHADER_READ_BIT; ib.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
      vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, NULL);
      vkCmdDispatch(c, 1, 1, 1);
      VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
      OK(vkEndCommandBuffer(c));
      VkSubmitInfo su = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
      OK(vkQueueSubmit(q, 1, &su, VK_NULL_HANDLE));
      OK(vkQueueWaitIdle(q));
      // a footprint of n texels by one is n samples of level 0 with enough anisotropy, and level log2(n) without
      const float lost = 4 - log2f(kind[k].aniso);
      float worst[2] = {0, 0};
      printf("%s\n   round footprint:", kind[k].name);
      for (int i = 0; i < 2 * SAMPLES; i++) {
         float want = i % SAMPLES * 0.25f + kind[k].bias + (i < SAMPLES ? 0 : lost);
         want = fminf(fmaxf(want, 0), LEVELS - 1);
         const float off = out[i] - want;
         if (fabsf(off) > fabsf(worst[i / SAMPLES])) worst[i / SAMPLES] = off;
         if (i == SAMPLES) printf("\n   16 to 1:        ");
         if (i % SAMPLES % 2 == 0) printf(" %.2f", out[i]);
      }
      // rounding to a level is half a level off at most, and hardware may shorten a long footprint a little
      const int wrong = fabsf(worst[0]) > (kind[k].blend ? 0.1f : 0.51f);
      printf("\n   largest difference: round %+.2f, 16 to 1 %+.2f%s\n", worst[0], worst[1], wrong ? "  BAD" : "");
      bad |= wrong;
   }
   return bad;
}
