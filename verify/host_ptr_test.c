// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Checks VK_EXT_external_memory_host on a phone, straight through the driver:
//   host_ptr_test <driver .so> [rounds]
// The GPU must see what the CPU wrote to imported pages and the other way round, both without a
// flush. The pages must stay mapped, and the heap budget must be the same after many imports.
// Every other round the pages sit in the SVM window of KGSL, where the GPU address must be the same
// as the CPU address.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <vulkan/vulkan.h>

#define SIZE (4u << 20)
#define WORDS (SIZE / 4)
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)

static uint32_t pattern(uint32_t i, uint32_t seed) { return i * 2654435761u ^ seed; }

static uint32_t wrong_words(const uint32_t *p, uint32_t seed) {
   uint32_t n = 0;
   for (uint32_t i = 0; i < WORDS; i++) n += p[i] != pattern(i, seed);
   return n;
}

int main(int argc, char **argv) {
   if (argc < 2) DIE("usage: host_ptr_test <driver .so> [rounds]");
   int rounds = argc > 2 ? atoi(argv[2]) : 200;
   void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen: %s", dlerror());
   hwvulkan_module_t *mod = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
   hwvulkan_device_t *hal = NULL;
   if (!mod || mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) || !hal) DIE("no Vulkan HAL in the driver");

   VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
   VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
   VkInstance inst;
   OK(hal->CreateInstance(&ici, NULL, &inst));
   PFN_vkGetInstanceProcAddr gipa = hal->GetInstanceProcAddr;
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceProperties); FN(vkGetPhysicalDeviceMemoryProperties2);
   FN(vkEnumerateDeviceExtensionProperties); FN(vkCreateDevice); FN(vkGetDeviceQueue); FN(vkCreateBuffer);
   FN(vkDestroyBuffer); FN(vkGetBufferMemoryRequirements); FN(vkAllocateMemory); FN(vkFreeMemory);
   FN(vkBindBufferMemory); FN(vkMapMemory); FN(vkUnmapMemory); FN(vkCreateCommandPool);
   FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer); FN(vkCmdCopyBuffer);
   FN(vkCmdPipelineBarrier); FN(vkQueueSubmit); FN(vkQueueWaitIdle); FN(vkGetDeviceProcAddr);

   uint32_t n = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &n, &pd);
   if ((r && r != VK_INCOMPLETE) || !n) DIE("no device (%d)", r);
   VkPhysicalDeviceProperties props;
   vkGetPhysicalDeviceProperties(pd, &props);
   printf("device: %s\n", props.deviceName);

   VkExtensionProperties exts[512];
   n = 512;
   OK(vkEnumerateDeviceExtensionProperties(pd, NULL, &n, exts));
   int host = 0;
   for (uint32_t i = 0; i < n; i++) host |= !strcmp(exts[i].extensionName, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME);
   if (!host) { puts("SKIP: the driver does not offer VK_EXT_external_memory_host here"); return 0; }

   VkPhysicalDeviceBufferDeviceAddressFeatures bda = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES, .bufferDeviceAddress = VK_TRUE};
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   const char *want[] = {VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &bda, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = want};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   PFN_vkGetMemoryHostPointerPropertiesEXT host_props = (PFN_vkGetMemoryHostPointerPropertiesEXT)vkGetDeviceProcAddr(dev, "vkGetMemoryHostPointerPropertiesEXT");
   PFN_vkGetBufferDeviceAddress address = (PFN_vkGetBufferDeviceAddress)vkGetDeviceProcAddr(dev, "vkGetBufferDeviceAddress");
   if (!host_props || !address) DIE("no vkGetMemoryHostPointerPropertiesEXT");

   VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
   VkPhysicalDeviceMemoryProperties2 mp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &budget};

   // A normal buffer the GPU copies into and out of
   VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = SIZE, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
   VkBuffer plain;
   OK(vkCreateBuffer(dev, &bci, NULL, &plain));
   VkMemoryRequirements req;
   vkGetBufferMemoryRequirements(dev, plain, &req);
   vkGetPhysicalDeviceMemoryProperties2(pd, &mp);
   uint32_t type = UINT32_MAX;
   for (uint32_t i = 0; i < mp.memoryProperties.memoryTypeCount; i++)
      if ((req.memoryTypeBits >> i & 1) && (mp.memoryProperties.memoryTypes[i].propertyFlags & 14) == 14 && type == UINT32_MAX) type = i;   // visible, coherent, cached
   if (type == UINT32_MAX) DIE("no cached coherent memory type");
   VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = type};
   VkDeviceMemory plain_mem;
   uint32_t *plain_map;
   OK(vkAllocateMemory(dev, &mai, NULL, &plain_mem));
   OK(vkBindBufferMemory(dev, plain, plain_mem, 0));
   OK(vkMapMemory(dev, plain_mem, 0, VK_WHOLE_SIZE, 0, (void **)&plain_map));

   VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool pool;
   OK(vkCreateCommandPool(dev, &pci, NULL, &pool));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
   VkCommandBuffer cb;
   OK(vkAllocateCommandBuffers(dev, &cai, &cb));

   vkGetPhysicalDeviceMemoryProperties2(pd, &mp);
   VkDeviceSize used_before = budget.heapUsage[0];
   uint32_t stale_gpu = 0, stale_cpu = 0, uncached = 0, same = 0, windows = 0;
   for (int k = 0; k < rounds; k++) {
      uint32_t *page = mmap(k & 1 ? (void *)0x3000000000 : NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (page == MAP_FAILED) DIE("mmap");
      for (uint32_t i = 0; i < WORDS; i++) page[i] = pattern(i, ~k);
      VkMemoryHostPointerPropertiesEXT hp = {VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
      OK(host_props(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, page, &hp));
      for (uint32_t i = 0; i < mp.memoryProperties.memoryTypeCount; i++)
         uncached += (hp.memoryTypeBits >> i & 1) && !(mp.memoryProperties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT);

      VkExternalMemoryBufferCreateInfo ebci = {VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT};
      bci.pNext = &ebci;
      bci.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
      VkBuffer buf;
      OK(vkCreateBuffer(dev, &bci, NULL, &buf));
      VkMemoryAllocateFlagsInfo mfi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
      VkImportMemoryHostPointerInfoEXT imp = {VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .pNext = &mfi, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = page};
      VkMemoryAllocateInfo iai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = SIZE, .memoryTypeIndex = type};
      VkDeviceMemory mem;
      OK(vkAllocateMemory(dev, &iai, NULL, &mem));
      OK(vkBindBufferMemory(dev, buf, mem, 0));
      if ((uintptr_t)page >= 0x1000000000 && (uintptr_t)page + SIZE <= 0x4000000000) {
         VkBufferDeviceAddressInfo ai = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buf};
         windows++;
         same += address(dev, &ai) == (uintptr_t)page;
      }

      for (uint32_t i = 0; i < WORDS; i++) page[i] = pattern(i, k);   // no flush: the type is coherent
      for (int back = 0; back < 2; back++) {
         if (back) for (uint32_t i = 0; i < WORDS; i++) plain_map[i] = pattern(i, k + 0x5000);
         VkCommandBufferBeginInfo cbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
         OK(vkBeginCommandBuffer(cb, &cbi));
         VkBufferCopy all = {.size = SIZE};
         vkCmdCopyBuffer(cb, back ? plain : buf, back ? buf : plain, 1, &all);
         VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
         vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
         OK(vkEndCommandBuffer(cb));
         VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
         OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
         OK(vkQueueWaitIdle(q));
         if (back) stale_cpu += wrong_words(page, k + 0x5000);
         else stale_gpu += wrong_words(plain_map, k);
      }

      void *map;
      OK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, &map));
      if (map != page) DIE("mapped at %p, the pages are at %p", map, (void *)page);
      vkUnmapMemory(dev, mem);
      vkDestroyBuffer(dev, buf, NULL);
      vkFreeMemory(dev, mem, NULL);
      if (msync(page, SIZE, MS_ASYNC)) DIE("round %d: the driver unmapped the application's pages", k);
      if (wrong_words(page, k + 0x5000) && !stale_cpu) DIE("round %d: the pages changed after the free", k);
      munmap(page, SIZE);
   }
   vkGetPhysicalDeviceMemoryProperties2(pd, &mp);
   int64_t drift = (int64_t)(budget.heapUsage[0] - used_before);
   printf("rounds %d: words the GPU read stale %u, words the CPU read stale %u, uncached types offered %u, heap usage drift %lld bytes, same address %u of %u\n",
          rounds, stale_gpu, stale_cpu, uncached, (long long)drift, same, windows);
   int bad = stale_gpu || stale_cpu || uncached || drift > (int64_t)SIZE || drift < -(int64_t)SIZE || same != windows;
   puts(bad ? "FAIL" : "PASS");
   return bad;
}
