// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// A libvulkan.so that hands everything to one driver file, for programs that open a Vulkan library by its path.
// The Khronos tests with a driver that is not installed:
//   PT_DRIVER=./vulkan.ad0xxx.so ./deqp-vk --deqp-vk-library-path=./libloader.so -n 'dEQP-VK.image.mutable.*'
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

__attribute__((visibility("default"))) PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance inst, const char *name) {
   static hwvulkan_device_t *hal;
   if (!hal) {
      const char *path = getenv("PT_DRIVER");
      void *lib = path ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL;
      hwvulkan_module_t *mod = lib ? dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR) : NULL;
      if (!mod || mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) || !hal) {
         fprintf(stderr, "loader: no driver in PT_DRIVER=%s (%s)\n", path ? path : "", dlerror());
         exit(1);
      }
   }
   if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
   if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)hal->CreateInstance;
   if (!strcmp(name, "vkEnumerateInstanceExtensionProperties")) return (PFN_vkVoidFunction)hal->EnumerateInstanceExtensionProperties;
   return hal->GetInstanceProcAddr(inst, name);
}
