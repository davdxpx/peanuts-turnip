// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2027 davdxpx
//
// Black-box probe for KGSL_CONTEXT_NO_SNAPSHOT, guilty GPU fault reporting, and TU_CONTEXT_RECOVERY:
//   context_recovery_test <driver .so, or libvulkan.so>
// Verifies:
//   (a) Default context creation + queue submit + timestampPeriod within 52.08 +/- 0.10 ns.
//   (b) Real infinite-loop compute shader GPU fault with TU_CONTEXT_RECOVERY=0 returns
//       VK_ERROR_DEVICE_LOST promptly without hanging.
//   (c) TU_CONTEXT_RECOVERY=1 env parsing and device/re-init stability without crashing.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); _exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define IFN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
#define DFN(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) DIE("no " #name)

static const uint32_t ok_comp_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x0000001bu, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0006000fu, 0x00000005u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x0000000au, 0x00060010u, 0x00000004u,
   0x00000011u, 0x00000001u, 0x00000001u, 0x00000001u, 0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u,
   0x00000004u, 0x6e69616du, 0x00000000u, 0x00030005u, 0x00000008u, 0x00000042u, 0x00050006u, 0x00000008u,
   0x00000000u, 0x61746164u, 0x00000000u, 0x00030005u, 0x0000000au, 0x00000000u, 0x00040047u, 0x00000007u,
   0x00000006u, 0x00000004u, 0x00030047u, 0x00000008u, 0x00000002u, 0x00050048u, 0x00000008u, 0x00000000u,
   0x00000023u, 0x00000000u, 0x00040047u, 0x0000000au, 0x00000021u, 0x00000000u, 0x00040047u, 0x0000000au,
   0x00000022u, 0x00000000u, 0x00020013u, 0x00000002u, 0x00030021u, 0x00000003u, 0x00000002u, 0x00040015u,
   0x00000006u, 0x00000020u, 0x00000000u, 0x0003001du, 0x00000007u, 0x00000006u, 0x0003001eu, 0x00000008u,
   0x00000007u, 0x00040020u, 0x00000009u, 0x0000000cu, 0x00000008u, 0x0004003bu, 0x00000009u, 0x0000000au,
   0x0000000cu, 0x00040015u, 0x0000000bu, 0x00000020u, 0x00000001u, 0x0004002bu, 0x0000000bu, 0x0000000cu,
   0x00000000u, 0x00040020u, 0x0000000du, 0x0000000cu, 0x00000006u, 0x0004002bu, 0x00000006u, 0x00000010u,
   0x00000000u, 0x00020014u, 0x00000011u, 0x0004002bu, 0x0000000bu, 0x00000015u, 0x00000001u, 0x0004002bu,
   0x00000006u, 0x00000016u, 0x12345678u, 0x00040017u, 0x00000018u, 0x00000006u, 0x00000003u, 0x0004002bu,
   0x00000006u, 0x00000019u, 0x00000001u, 0x0006002cu, 0x00000018u, 0x0000001au, 0x00000019u, 0x00000019u,
   0x00000019u, 0x00050036u, 0x00000002u, 0x00000004u, 0x00000000u, 0x00000003u, 0x000200f8u, 0x00000005u,
   0x00060041u, 0x0000000du, 0x0000000eu, 0x0000000au, 0x0000000cu, 0x0000000cu, 0x0004003du, 0x00000006u,
   0x0000000fu, 0x0000000eu, 0x000500aau, 0x00000011u, 0x00000012u, 0x0000000fu, 0x00000010u, 0x000300f7u,
   0x00000014u, 0x00000000u, 0x000400fau, 0x00000012u, 0x00000013u, 0x00000014u, 0x000200f8u, 0x00000013u,
   0x00060041u, 0x0000000du, 0x00000017u, 0x0000000au, 0x0000000cu, 0x00000015u, 0x0003003eu, 0x00000017u,
   0x00000016u, 0x000200f9u, 0x00000014u, 0x000200f8u, 0x00000014u, 0x000100fdu, 0x00010038u,
};

static const uint32_t hang_comp_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x00000025u, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0006000fu, 0x00000005u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x0000000cu, 0x00060010u, 0x00000004u,
   0x00000011u, 0x00000001u, 0x00000001u, 0x00000001u, 0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u,
   0x00000004u, 0x6e69616du, 0x00000000u, 0x00030005u, 0x00000008u, 0x00000078u, 0x00030005u, 0x0000000au,
   0x00000042u, 0x00050006u, 0x0000000au, 0x00000000u, 0x61746164u, 0x00000000u, 0x00030005u, 0x0000000cu,
   0x00000000u, 0x00040047u, 0x00000009u, 0x00000006u, 0x00000004u, 0x00030047u, 0x0000000au, 0x00000002u,
   0x00040048u, 0x0000000au, 0x00000000u, 0x00000015u, 0x00040048u, 0x0000000au, 0x00000000u, 0x00000017u,
   0x00050048u, 0x0000000au, 0x00000000u, 0x00000023u, 0x00000000u, 0x00040047u, 0x0000000cu, 0x00000021u,
   0x00000000u, 0x00040047u, 0x0000000cu, 0x00000022u, 0x00000000u, 0x00020013u, 0x00000002u, 0x00030021u,
   0x00000003u, 0x00000002u, 0x00040015u, 0x00000006u, 0x00000020u, 0x00000000u, 0x00040020u, 0x00000007u,
   0x00000007u, 0x00000006u, 0x0003001du, 0x00000009u, 0x00000006u, 0x0003001eu, 0x0000000au, 0x00000009u,
   0x00040020u, 0x0000000bu, 0x0000000cu, 0x0000000au, 0x0004003bu, 0x0000000bu, 0x0000000cu, 0x0000000cu,
   0x00040015u, 0x0000000du, 0x00000020u, 0x00000001u, 0x0004002bu, 0x0000000du, 0x0000000eu, 0x00000000u,
   0x00040020u, 0x0000000fu, 0x0000000cu, 0x00000006u, 0x0004002bu, 0x00000006u, 0x00000018u, 0xdeadbeefu,
   0x00020014u, 0x00000019u, 0x0004002bu, 0x0000000du, 0x0000001bu, 0x00000001u, 0x0004002bu, 0x00000006u,
   0x0000001eu, 0x00000001u, 0x00040017u, 0x00000023u, 0x00000006u, 0x00000003u, 0x0006002cu, 0x00000023u,
   0x00000024u, 0x0000001eu, 0x0000001eu, 0x0000001eu, 0x00050036u, 0x00000002u, 0x00000004u, 0x00000000u,
   0x00000003u, 0x000200f8u, 0x00000005u, 0x0004003bu, 0x00000007u, 0x00000008u, 0x00000007u, 0x00060041u,
   0x0000000fu, 0x00000010u, 0x0000000cu, 0x0000000eu, 0x0000000eu, 0x0004003du, 0x00000006u, 0x00000011u,
   0x00000010u, 0x0003003eu, 0x00000008u, 0x00000011u, 0x000200f9u, 0x00000012u, 0x000200f8u, 0x00000012u,
   0x000400f6u, 0x00000014u, 0x00000015u, 0x00000000u, 0x000200f9u, 0x00000016u, 0x000200f8u, 0x00000016u,
   0x0004003du, 0x00000006u, 0x00000017u, 0x00000008u, 0x000500abu, 0x00000019u, 0x0000001au, 0x00000017u,
   0x00000018u, 0x000400fau, 0x0000001au, 0x00000013u, 0x00000014u, 0x000200f8u, 0x00000013u, 0x00060041u,
   0x0000000fu, 0x0000001cu, 0x0000000cu, 0x0000000eu, 0x0000001bu, 0x0004003du, 0x00000006u, 0x0000001du,
   0x0000001cu, 0x00050080u, 0x00000006u, 0x0000001fu, 0x0000001du, 0x0000001eu, 0x00060041u, 0x0000000fu,
   0x00000020u, 0x0000000cu, 0x0000000eu, 0x0000001bu, 0x0003003eu, 0x00000020u, 0x0000001fu, 0x00060041u,
   0x0000000fu, 0x00000021u, 0x0000000cu, 0x0000000eu, 0x0000000eu, 0x0004003du, 0x00000006u, 0x00000022u,
   0x00000021u, 0x0003003eu, 0x00000008u, 0x00000022u, 0x000200f9u, 0x00000015u, 0x000200f8u, 0x00000015u,
   0x000200f9u, 0x00000012u, 0x000200f8u, 0x00000014u, 0x000100fdu, 0x00010038u,
};

static double now_ms(void) {
   struct timespec t;
   clock_gettime(CLOCK_MONOTONIC, &t);
   return t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
}

static void open_driver(const char *path, void **out_lib, hwvulkan_device_t **out_hal,
                        PFN_vkGetInstanceProcAddr *out_gipa, PFN_vkCreateInstance *out_ci) {
   void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen %s: %s", path, dlerror());
   hwvulkan_module_t *mod = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   hwvulkan_device_t *hal = NULL;
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
   if (!gipa) gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
   PFN_vkCreateInstance ci = gipa ? (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance") : NULL;
   if (mod && !mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) && hal) {
      gipa = hal->GetInstanceProcAddr;
      ci = hal->CreateInstance;
   }
   if (!gipa || !ci) DIE("no Vulkan entrypoint in %s", path);
   *out_lib = lib;
   *out_hal = hal;
   *out_gipa = gipa;
   *out_ci = ci;
}

static void run_compute_case(const char *driver, const char *label, int expect_fault, int rounds, int reinit) {
   alarm(35);
   void *lib = NULL;
   hwvulkan_device_t *hal = NULL;
   PFN_vkGetInstanceProcAddr gipa = NULL;
   PFN_vkCreateInstance create_instance = NULL;
   open_driver(driver, &lib, &hal, &gipa, &create_instance);

   for (int cycle = 0; cycle < (reinit ? 2 : 1); cycle++) {
      VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
      VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
      VkInstance inst = VK_NULL_HANDLE;
      OK(create_instance(&ici, NULL, &inst));

      IFN(vkDestroyInstance);
      IFN(vkEnumeratePhysicalDevices);
      IFN(vkGetPhysicalDeviceProperties);
      IFN(vkGetPhysicalDeviceMemoryProperties);
      IFN(vkCreateDevice);
      IFN(vkGetDeviceProcAddr);

      uint32_t one = 1;
      VkPhysicalDevice pd = VK_NULL_HANDLE;
      VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
      if ((r && r != VK_INCOMPLETE) || !one) DIE("%s: no device (%d)", label, r);

      VkPhysicalDeviceProperties pp;
      vkGetPhysicalDeviceProperties(pd, &pp);
      if (fabsf(pp.limits.timestampPeriod - 52.08f) > 0.10f)
         DIE("%s: timestampPeriod %.4f ns outside 52.08 +/- 0.10 ns", label, pp.limits.timestampPeriod);
      if (cycle == 0)
         printf("  %s: %s (driverVersion 0x%x, timestampPeriod %.4f ns)\n",
                label, pp.deviceName, pp.driverVersion, pp.limits.timestampPeriod);

      VkPhysicalDeviceMemoryProperties mp;
      vkGetPhysicalDeviceMemoryProperties(pd, &mp);

      float prio = 1.0f;
      VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
      VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
      VkDevice dev = VK_NULL_HANDLE;
      OK(vkCreateDevice(pd, &dci, NULL, &dev));

      PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
      DFN(vkDestroyDevice);
      DFN(vkGetDeviceQueue);
      DFN(vkCreateShaderModule);
      DFN(vkDestroyShaderModule);
      DFN(vkCreateDescriptorSetLayout);
      DFN(vkDestroyDescriptorSetLayout);
      DFN(vkCreatePipelineLayout);
      DFN(vkDestroyPipelineLayout);
      DFN(vkCreateComputePipelines);
      DFN(vkDestroyPipeline);
      DFN(vkCreateBuffer);
      DFN(vkDestroyBuffer);
      DFN(vkGetBufferMemoryRequirements);
      DFN(vkAllocateMemory);
      DFN(vkFreeMemory);
      DFN(vkBindBufferMemory);
      DFN(vkMapMemory);
      DFN(vkUnmapMemory);
      DFN(vkCreateDescriptorPool);
      DFN(vkDestroyDescriptorPool);
      DFN(vkAllocateDescriptorSets);
      DFN(vkUpdateDescriptorSets);
      DFN(vkCreateCommandPool);
      DFN(vkDestroyCommandPool);
      DFN(vkAllocateCommandBuffers);
      DFN(vkResetCommandBuffer);
      DFN(vkBeginCommandBuffer);
      DFN(vkEndCommandBuffer);
      DFN(vkCmdBindPipeline);
      DFN(vkCmdBindDescriptorSets);
      DFN(vkCmdDispatch);
      DFN(vkCmdPipelineBarrier);
      DFN(vkCreateFence);
      DFN(vkDestroyFence);
      DFN(vkWaitForFences);
      DFN(vkResetFences);
      DFN(vkQueueSubmit);
      DFN(vkQueueWaitIdle);

      VkQueue q = VK_NULL_HANDLE;
      vkGetDeviceQueue(dev, 0, 0, &q);

      VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
      VkBuffer buf = VK_NULL_HANDLE;
      OK(vkCreateBuffer(dev, &bi, NULL, &buf));
      VkMemoryRequirements mr;
      vkGetBufferMemoryRequirements(dev, buf, &mr);
      uint32_t mtype = UINT32_MAX;
      const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
         if ((mr.memoryTypeBits >> i & 1u) && (mp.memoryTypes[i].propertyFlags & host) == host) {
            mtype = i;
            break;
         }
      }
      if (mtype == UINT32_MAX) DIE("%s: no host coherent memory", label);
      VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mtype};
      VkDeviceMemory mem = VK_NULL_HANDLE;
      uint32_t *data = NULL;
      OK(vkAllocateMemory(dev, &mai, NULL, &mem));
      OK(vkBindBufferMemory(dev, buf, mem, 0));
      OK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&data));

      VkShaderModuleCreateInfo smi = {
         VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
         .codeSize = expect_fault ? sizeof(hang_comp_spv) : sizeof(ok_comp_spv),
         .pCode = expect_fault ? hang_comp_spv : ok_comp_spv,
      };
      VkShaderModule sm = VK_NULL_HANDLE;
      OK(vkCreateShaderModule(dev, &smi, NULL, &sm));

      VkDescriptorSetLayoutBinding dslb = {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT};
      VkDescriptorSetLayoutCreateInfo dsli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &dslb};
      VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
      OK(vkCreateDescriptorSetLayout(dev, &dsli, NULL, &dsl));

      VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl};
      VkPipelineLayout pl = VK_NULL_HANDLE;
      OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));

      VkComputePipelineCreateInfo cpi = {
         VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
         .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main"},
         .layout = pl,
      };
      VkPipeline pipe = VK_NULL_HANDLE;
      OK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &pipe));

      VkDescriptorPoolSize dps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
      VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps};
      VkDescriptorPool dp = VK_NULL_HANDLE;
      OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));

      VkDescriptorSetAllocateInfo dsai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl};
      VkDescriptorSet dset = VK_NULL_HANDLE;
      OK(vkAllocateDescriptorSets(dev, &dsai, &dset));

      VkDescriptorBufferInfo dbi = {buf, 0, VK_WHOLE_SIZE};
      VkWriteDescriptorSet wds = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .descriptorCount = 1,
                                  .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi};
      vkUpdateDescriptorSets(dev, 1, &wds, 0, NULL);

      VkCommandPoolCreateInfo cpci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
      VkCommandPool cp = VK_NULL_HANDLE;
      OK(vkCreateCommandPool(dev, &cpci, NULL, &cp));

      VkCommandBufferAllocateInfo cbai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
      VkCommandBuffer cb = VK_NULL_HANDLE;
      OK(vkAllocateCommandBuffers(dev, &cbai, &cb));

      VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
      VkFence fence = VK_NULL_HANDLE;
      OK(vkCreateFence(dev, &fci, NULL, &fence));

      for (int k = 0; k < rounds; k++) {
         data[0] = 0u;
         data[1] = 0u;
         OK(vkResetFences(dev, 1, &fence));
         OK(vkResetCommandBuffer(cb, 0));
         VkCommandBufferBeginInfo cbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
         OK(vkBeginCommandBuffer(cb, &cbi));
         vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
         vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &dset, 0, NULL);
         vkCmdDispatch(cb, 1, 1, 1);
         if (!expect_fault) {
            VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
         }
         OK(vkEndCommandBuffer(cb));

         VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
         double t0 = now_ms();
         VkResult sr = vkQueueSubmit(q, 1, &si, fence);
         if (!expect_fault) {
            OK(sr);
            OK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ULL));
            OK(vkQueueWaitIdle(q));
            if (data[1] != 0x12345678u) DIE("%s: round %d data[1]=0x%08x", label, k, data[1]);
         } else {
            VkResult wr = sr;
            if (wr == VK_SUCCESS) wr = vkWaitForFences(dev, 1, &fence, VK_TRUE, 20000000000ULL);
            if (wr == VK_SUCCESS) wr = vkQueueWaitIdle(q);
            double dt = now_ms() - t0;
            if (wr != VK_ERROR_DEVICE_LOST)
               DIE("%s: expected VK_ERROR_DEVICE_LOST (%d), got %d after %.1f ms", label, VK_ERROR_DEVICE_LOST, wr, dt);
            printf("  %s: GPU fault returned VK_ERROR_DEVICE_LOST in %.1f ms (progress=%u)\n", label, dt, data[1]);
         }
      }

      vkDestroyFence(dev, fence, NULL);
      vkDestroyCommandPool(dev, cp, NULL);
      vkDestroyPipeline(dev, pipe, NULL);
      vkDestroyPipelineLayout(dev, pl, NULL);
      vkDestroyDescriptorPool(dev, dp, NULL);
      vkDestroyDescriptorSetLayout(dev, dsl, NULL);
      vkDestroyShaderModule(dev, sm, NULL);
      vkUnmapMemory(dev, mem);
      vkDestroyBuffer(dev, buf, NULL);
      vkFreeMemory(dev, mem, NULL);
      vkDestroyDevice(dev, NULL);
      vkDestroyInstance(inst, NULL);
   }

   if (hal && hal->common.close) hal->common.close(&hal->common);
   dlclose(lib);
   alarm(0);
}

static void run_child(const char *driver, const char *label, const char *env_val,
                      int expect_fault, int rounds, int reinit) {
   pid_t pid = fork();
   if (pid < 0) DIE("fork");
   if (pid == 0) {
      if (env_val) setenv("TU_CONTEXT_RECOVERY", env_val, 1);
      else unsetenv("TU_CONTEXT_RECOVERY");
      run_compute_case(driver, label, expect_fault, rounds, reinit);
      _exit(0);
   }
   int status = 0;
   if (waitpid(pid, &status, 0) < 0) DIE("waitpid");
   if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
      DIE("%s failed (status=0x%x)", label, status);
}

int main(int argc, char **argv) {
   if (argc < 2) DIE("usage: context_recovery_test <driver .so>");
   const char *driver = argv[1];

   puts("(a) KGSL_CONTEXT_NO_SNAPSHOT context creation + queue submit + timestampPeriod");
   run_child(driver, "(a) default-submit", NULL, 0, 3, 0);

   puts("(b) infinite-loop compute shader GPU fault with TU_CONTEXT_RECOVERY=0");
   run_child(driver, "(b) guilty-fault", "0", 1, 1, 0);

   puts("(c) TU_CONTEXT_RECOVERY=1 env parsing + device/re-init stability");
   run_child(driver, "(c) recovery-env-1", "1", 0, 10, 1);

   puts("PASS: context_recovery_test all checks OK");
   return 0;
}
