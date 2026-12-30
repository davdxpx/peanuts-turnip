// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Do small dispatches without a barrier between them run at the same time?
//   overlap_bench <driver .so, or libvulkan.so> work.comp.spv [rounds]
//   overlap_bench <driver> kinds.comp.spv <rounds> kinds      one dispatch of each kind of work
//   overlap_bench <driver> loops.comp.spv <rounds> check      no timing: checksums of eight loop shapes
// Times 256 dispatches of one workgroup against one dispatch of 256 workgroups, with GPU timestamps
// around the whole row only. Then adds what games change between dispatches, one thing at a time.
// The single dispatches of other sizes, with few rounds, show how fast workgroups are launched.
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
enum { N = 256, REPEAT = 7 };
enum { ONE = 1, PUSH = 2, PIPE = 4, SET = 8, BARRIER = 16 };
static int by_value(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static int clock_mhz(void) {
   FILE *f = fopen("/sys/class/kgsl/kgsl-3d0/gpuclk", "r");
   long hz = 0;
   if (f) { if (fscanf(f, "%ld", &hz) != 1) hz = 0; fclose(f); }
   return hz / 1000000;
}

int main(int argc, char **argv) {
   if (argc < 3) DIE("usage: overlap_bench <driver .so> <work.comp.spv> [rounds]");
   uint32_t rounds = argc > 3 ? atoi(argv[3]) : 400;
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
   FN(vkCreateDescriptorSetLayout); FN(vkCreatePipelineLayout); FN(vkCreateComputePipelines); FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements); FN(vkAllocateMemory); FN(vkBindBufferMemory);
   FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets); FN(vkCreateQueryPool); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer);
   FN(vkEndCommandBuffer); FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdPushConstants); FN(vkCmdDispatch); FN(vkCmdPipelineBarrier); FN(vkCmdResetQueryPool); FN(vkCmdWriteTimestamp);
   FN(vkQueueSubmit); FN(vkQueueWaitIdle); FN(vkGetQueryPoolResults);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties pp;
   vkGetPhysicalDeviceProperties(pd, &pp);
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   static uint32_t code[1 << 13];
   FILE *f = fopen(argv[2], "rb");
   if (!f) DIE("%s", argv[2]);
   size_t len = fread(code, 1, sizeof code, f);
   fclose(f);
   VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = len, .pCode = code};
   VkShaderModule sm;
   OK(vkCreateShaderModule(dev, &smi, NULL, &sm));
   VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 8};
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   const int check = argc > 4 && !strcmp(argv[4], "check"), kinds = argc > 4 && !check;
   VkPipeline pipe[12];
   for (uint32_t i = 0; i < 12; i++) {
      const VkSpecializationMapEntry me[2] = {{0, 0, 4}, {1, 4, 4}};
      const uint32_t value[2] = {kinds ? 1 : i, i};
      VkSpecializationInfo si = {2, me, 8, value};
      VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main", .pSpecializationInfo = &si}, .layout = pl};
      OK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &pipe[i]));
   }
   VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 2048 * 64 * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
   VkBuffer buf;
   OK(vkCreateBuffer(dev, &bi, NULL, &buf));
   VkMemoryRequirements mr;
   vkGetBufferMemoryRequirements(dev, buf, &mr);
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   uint32_t type = 0;
   const VkMemoryPropertyFlags need = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
   while (!(mr.memoryTypeBits >> type & 1) || (mp.memoryTypes[type].propertyFlags & need) != need) if (++type == mp.memoryTypeCount) DIE("no memory type");
   VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
   VkDeviceMemory mem;
   OK(vkAllocateMemory(dev, &mai, NULL, &mem));
   OK(vkBindBufferMemory(dev, buf, mem, 0));
   VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2, .poolSizeCount = 1, .pPoolSizes = &ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetLayout sls[2] = {sl, sl};
   VkDescriptorSet set[2];
   VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 2, .pSetLayouts = sls};
   OK(vkAllocateDescriptorSets(dev, &dai, set));
   for (int i = 0; i < 2; i++) {
      VkDescriptorBufferInfo dbi = {buf, 0, VK_WHOLE_SIZE};
      VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set[i], .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi};
      vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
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

   // x, y: one dispatch of that many groups instead of the row
   static const struct { const char *name; int what; uint32_t x, y; } tests[] = {
      {"one dispatch of 256 groups", ONE, 256, 1}, {"one of 1 group", ONE, 1, 1}, {"one of 32 groups", ONE, 32, 1}, {"one of 2048 groups", ONE, 2048, 1}, {"one of 64 x 64 groups", ONE, 64, 64}, {"one of 160 x 90 groups", ONE, 160, 90}, {"256 dispatches, nothing changes", 0}, {"+ push constants", PUSH}, {"+ descriptor set", SET},
      {"+ pipeline", PIPE}, {"+ all three", PUSH | SET | PIPE}, {"a barrier after each", BARRIER}};
   if (check) {
      FN(vkMapMemory);
      uint32_t *map;
      OK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&map));
      memset(map, 0, 2048 * 64 * 4);
      VkCommandBufferBeginInfo bbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      OK(vkBeginCommandBuffer(c, &bbi));
      const uint32_t pc[2] = {0, rounds};
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[0]);
      vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set[0], 0, NULL);
      vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
      vkCmdDispatch(c, 256, 1, 1);
      VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
      OK(vkEndCommandBuffer(c));
      VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
      OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      OK(vkQueueWaitIdle(q));
      printf("%s, rounds %u:", pp.deviceName, rounds);
      for (int k = 0; k < 8; k++) {
         uint32_t h = 2166136261u;
         for (int i = 0; i < 256 * 64; i++) h = (h ^ map[i * 8 + k]) * 16777619u;
         printf(" %08x", h);
      }
      puts("");
      return 0;
   }
   static const char *const kind_names[12] = {"32 bit integer", "float multiply-add", "special functions", "dependent loads", "independent loads", "divergent branches", "half precision", "min, max, select", "lighting math", "load with a bounds check", "branch with some math", "math on both sides"};
   printf("device: %s, %u rounds\n", pp.deviceName, rounds);
   double base = 0;
   for (unsigned t = 0; t < (kinds ? 12 : sizeof tests / sizeof *tests); t++) {
      double us[REPEAT];
      const int w = kinds ? ONE : tests[t].what;
      int lowest = 0;
      for (int k = 0; k < REPEAT; k++) {
         VkCommandBufferBeginInfo bbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
         OK(vkBeginCommandBuffer(c, &bbi));
         vkCmdResetQueryPool(c, qp, 0, 2);
         uint32_t pc[2] = {0, rounds};
         vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[kinds ? 0 : 1]);
         vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set[0], 0, NULL);
         vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
         // The GPU raises its clock only after a while of full load, and short tests would run at
         // whatever clock it has. The first timestamp waits for this one.
         uint32_t warm[2] = {0, 12000};
         vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, warm);
         vkCmdDispatch(c, 2048, 1, 1);
         vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
         if (kinds) vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[t]);
         VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
         vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
         vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 0);
         if (w & ONE) vkCmdDispatch(c, kinds ? 64 : tests[t].x, kinds ? 64 : tests[t].y, 1);
         else for (int i = 0; i < N; i++) {
            if (w & PUSH) { pc[0] = i * 64; vkCmdPushConstants(c, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc); }
            if (w & SET) vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set[i & 1], 0, NULL);
            if (w & PIPE) vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[i & 7]);
            vkCmdDispatch(c, 1, 1, 1);
            if (w & BARRIER) vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
         }
         vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
         OK(vkEndCommandBuffer(c));
         VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
         OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
         usleep(25000);
         int mhz = clock_mhz();
         if (k == 0 || mhz < lowest) lowest = mhz;
         OK(vkQueueWaitIdle(q));
         uint64_t ts[2];
         OK(vkGetQueryPoolResults(dev, qp, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
         us[k] = (ts[1] - ts[0]) * (double)pp.limits.timestampPeriod / 1000;
      }
      qsort(us, REPEAT, sizeof *us, by_value);
      if (t == 0) base = us[REPEAT / 2];
      printf("%-34s %9.1f us  %6.2f x  %4d MHz\n", kinds ? kind_names[t] : tests[t].name, us[REPEAT / 2], us[REPEAT / 2] / base, lowest);
   }
   return 0;
}
