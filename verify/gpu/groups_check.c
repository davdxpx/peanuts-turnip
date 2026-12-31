// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Does every invocation of a dispatch run exactly once and know its place, and does a statistics query count it?
//   groups_check <driver .so> <x> <y> <z> <groups.comp.spv built for that size>
// Direct, with a base, and indirect dispatches, with odd numbers of workgroups and with none.
// subgroup.comp does the same for workgroups that use shared memory, barriers and subgroup operations.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
enum { WORDS = 1 << 20 };

int main(int argc, char **argv) {
   if (argc < 6) DIE("usage: groups_check <driver .so> <x> <y> <z> <spv>");
   const uint32_t L[3] = {atoi(argv[2]), atoi(argv[3]), atoi(argv[4])};
   void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen: %s", dlerror());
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
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkCreateDevice); FN(vkGetDeviceQueue); FN(vkCreateShaderModule); FN(vkCreateDescriptorSetLayout);
   FN(vkCreatePipelineLayout); FN(vkCreateComputePipelines); FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements); FN(vkAllocateMemory); FN(vkBindBufferMemory); FN(vkMapMemory);
   FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer);
   FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdPushConstants); FN(vkCmdDispatchBase); FN(vkCmdDispatchIndirect); FN(vkCmdPipelineBarrier); FN(vkQueueSubmit); FN(vkQueueWaitIdle);
   FN(vkCmdUpdateBuffer); FN(vkCreateQueryPool); FN(vkCmdResetQueryPool); FN(vkCmdBeginQuery); FN(vkCmdEndQuery); FN(vkGetQueryPoolResults);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .pEnabledFeatures = &(VkPhysicalDeviceFeatures){.pipelineStatisticsQuery = 1}};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   static uint32_t code[1 << 13];
   FILE *f = fopen(argv[5], "rb");
   if (!f) DIE("%s", argv[5]);
   VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = fread(code, 1, sizeof code, f), .pCode = code};
   fclose(f);
   VkShaderModule sm;
   OK(vkCreateShaderModule(dev, &smi, NULL, &sm));
   VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 28};
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .flags = VK_PIPELINE_CREATE_DISPATCH_BASE_BIT,
      .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main"}, .layout = pl};
   VkPipeline pipe;
   OK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &pipe));
   VkBuffer buf[2];
   uint32_t *map[2];
   for (int i = 0; i < 2; i++) {
      VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = i ? 64 : (WORDS + 2) * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
      OK(vkCreateBuffer(dev, &bi, NULL, &buf[i]));
      VkMemoryRequirements mr;
      vkGetBufferMemoryRequirements(dev, buf[i], &mr);
      VkPhysicalDeviceMemoryProperties mp;
      vkGetPhysicalDeviceMemoryProperties(pd, &mp);
      uint32_t type = 0;
      const VkMemoryPropertyFlags need = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      while (!(mr.memoryTypeBits >> type & 1) || (mp.memoryTypes[type].propertyFlags & need) != need) if (++type == mp.memoryTypeCount) DIE("no memory type");
      VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
      VkDeviceMemory mem;
      OK(vkAllocateMemory(dev, &mai, NULL, &mem));
      OK(vkBindBufferMemory(dev, buf[i], mem, 0));
      OK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&map[i]));
   }
   VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &sl};
   VkDescriptorSet set;
   OK(vkAllocateDescriptorSets(dev, &dai, &set));
   VkDescriptorBufferInfo dbi = {buf[0], 0, VK_WHOLE_SIZE};
   VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi};
   vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   VkQueryPoolCreateInfo qpi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS, .queryCount = 1, .pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT};
   VkQueryPool qp;
   OK(vkCreateQueryPool(dev, &qpi, NULL, &qp));
   VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool cp;
   OK(vkCreateCommandPool(dev, &cpi, NULL, &cp));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
   VkCommandBuffer c;
   OK(vkAllocateCommandBuffers(dev, &cai, &c));

   static const uint32_t groups[][3] = {{1, 1, 1}, {2, 1, 1}, {3, 1, 1}, {4, 5, 1}, {7, 3, 2}, {8, 1, 1}, {9, 9, 1}, {15, 2, 3}, {16, 16, 1}, {17, 13, 1}, {33, 1, 1}, {101, 1, 1}, {0, 1, 1}, {5, 0, 1}, {3, 2, 0},
      {383, 1, 1}, {384, 1, 1}, {385, 1, 1}, {1001, 1, 1}, {400, 0, 1}, {400, 1, 0}, {20, 20, 1}, {19, 40, 1}, {40, 19, 1}, {23, 21, 2}, {200, 3, 1}, {61, 33, 0}};   // around the driver's limits for merging
   int bad = 0, runs = 0;
   for (unsigned t = 0; t < sizeof groups / sizeof *groups; t++) for (int how = 0; how < 3; how++) {   // direct, with a base, indirect
      const uint32_t *g = groups[t], base[3] = {how == 1 ? 5 : 0, how == 1 ? 3 : 0, how == 1 ? 1 : 0};
      const uint32_t total = g[0] * L[0] * g[1] * L[1] * g[2] * L[2];
      if (total > WORDS) continue;
      memset(map[0], 0, (WORDS + 2) * 4);
      map[1][1] = 7, map[1][2] = 3, map[1][3] = 1;   // the right numbers come just before the dispatch
      VkCommandBufferBeginInfo bbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      OK(vkBeginCommandBuffer(c, &bbi));
      const uint32_t pc[7] = {g[0] * L[0], g[1] * L[1], g[2] * L[2], 0, base[0], base[1], base[2]};
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
      vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, NULL);
      vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 28, pc);
      vkCmdUpdateBuffer(c, buf[1], 4, 12, g);         // an offset that is not aligned to 16 bytes
      VkMemoryBarrier ib = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, 0, 1, &ib, 0, NULL, 0, NULL);
      vkCmdResetQueryPool(c, qp, 0, 1);
      vkCmdBeginQuery(c, qp, 0, 0);
      if (how == 2) vkCmdDispatchIndirect(c, buf[1], 4);
      else vkCmdDispatchBase(c, base[0], base[1], base[2], g[0], g[1], g[2]);
      vkCmdEndQuery(c, qp, 0);
      VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
      OK(vkEndCommandBuffer(c));
      VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
      OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      OK(vkQueueWaitIdle(q));
      uint32_t missing = 0, bits = 0, counted = 0;
      OK(vkGetQueryPoolResults(dev, qp, 0, 1, 4, &counted, 4, VK_QUERY_RESULT_WAIT_BIT));
      for (uint32_t i = 0; i < total; i++) {
         bits |= map[0][2 + i] >> 16;
         const uint32_t x = i % pc[0], y = i / pc[0] % pc[1], z = i / pc[0] / pc[1];
         missing += map[0][2 + i] != ((z % L[2]) * L[1] + y % L[1]) * L[0] + x % L[0] + 1;
      }
      runs++;
      if (map[0][0] != total || map[0][1] || missing || counted != total)
         bad++, printf("WRONG %ux%ux%u, %u x %u x %u groups, %s: %u of %u ran, %u with a wrong place, %u results wrong, bits %#x, %u counted\n", L[0], L[1], L[2], g[0], g[1], g[2],
                       how == 2 ? "indirect" : how ? "with a base" : "direct", map[0][0] & 0x7fffffff, total, map[0][1], missing, bits, counted);
   }
   printf("%ux%ux%u: %d of %d dispatches right\n", L[0], L[1], L[2], runs - bad, runs);
   return bad != 0;
}
