// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Compiles compute shaders without running them, to compare what two compilers make of real shaders:
//   IR3_SHADER_DEBUG=cs shader_stats <driver .so> <spv>...
// The driver writes MESA_SPIRV_DUMP_PATH=<dir> in a game and can take the files here on a simulated GPU.
// The descriptor layout comes from the shader itself, so the push constants may sit elsewhere than in the game.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
enum { SETS = 8, MANY = 1024 };

typedef struct { uint32_t set, binding, block; const uint32_t *def; } Id;   // what the shader says about one id

static int descriptor(const Id *id, uint32_t bound, const uint32_t *var, VkDescriptorSetLayoutBinding *b) {
   const uint32_t cls = var[3];
   if (cls != 0 && cls != 2 && cls != 12) return 0;   // UniformConstant, Uniform, StorageBuffer
   const uint32_t *t = id[var[1]].def;                 // OpTypePointer
   t = t ? id[t[3]].def : NULL;
   uint32_t count = 1;
   while (t && ((*t & 0xffff) == 28 || (*t & 0xffff) == 29)) {   // OpTypeArray, OpTypeRuntimeArray
      const uint32_t *len = (*t & 0xffff) == 28 ? id[t[3]].def : NULL;
      count *= len ? len[3] : MANY;
      t = t[2] < bound ? id[t[2]].def : NULL;
   }
   if (!t) return 0;
   VkDescriptorType ty;
   switch (*t & 0xffff) {
   case 25: ty = t[3] == 5 ? (t[7] == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER)
                           : (t[7] == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE); break;
   case 26: ty = VK_DESCRIPTOR_TYPE_SAMPLER; break;
   case 27: ty = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; break;
   case 30: ty = cls == 12 || id[t[1]].block == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; break;
   default: return 0;
   }
   *b = (VkDescriptorSetLayoutBinding){id[var[2]].binding, ty, count, VK_SHADER_STAGE_COMPUTE_BIT};
   return 1;
}

int main(int argc, char **argv) {
   if (argc < 3) DIE("usage: shader_stats <driver .so> <spv>...");
   void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
   if (!lib) DIE("dlopen: %s", dlerror());
   PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
   if (!gipa) DIE("no Vulkan in there");
   PFN_vkCreateInstance create = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
   VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
   VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
   VkInstance inst;
   OK(create(&ici, NULL, &inst));
   FN(vkEnumeratePhysicalDevices); FN(vkGetPhysicalDeviceFeatures2); FN(vkCreateDevice); FN(vkCreateShaderModule); FN(vkCreateDescriptorSetLayout); FN(vkCreatePipelineLayout); FN(vkCreateComputePipelines);
   uint32_t one = 1;
   VkPhysicalDevice pd;
   VkResult r = vkEnumeratePhysicalDevices(inst, &one, &pd);
   if ((r && r != VK_INCOMPLETE) || !one) DIE("no device (%d)", r);
   VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
   VkPhysicalDeviceVulkan12Features f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13};
   VkPhysicalDeviceVulkan11Features f11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12};
   VkPhysicalDeviceFeatures2 f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11};
   vkGetPhysicalDeviceFeatures2(pd, &f2);
   f2.features.robustBufferAccess = 0, f13.robustImageAccess = 0;
   float prio = 1;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
   VkDevice dev;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));

   for (int a = 2; a < argc; a++) {
      FILE *f = fopen(argv[a], "rb");
      if (!f) DIE("%s", argv[a]);
      fseek(f, 0, SEEK_END);
      const size_t len = ftell(f) & ~3ul, words = len / 4;
      rewind(f);
      uint32_t *w = malloc(len);
      if (fread(w, 1, len, f) != len || words < 5 || w[0] != 0x07230203) DIE("%s is no SPIR-V", argv[a]);
      fclose(f);
      const uint32_t bound = w[3];
      Id *id = calloc(bound, sizeof *id);
      static VkDescriptorSetLayoutBinding b[SETS][4096];
      uint32_t n[SETS] = {0}, model = ~0u;
      char entry[256] = "";
      for (size_t i = 5; i < words && w[i] >> 16; i += w[i] >> 16) {
         const uint32_t op = w[i] & 0xffff, *o = w + i;
         if (i + (*o >> 16) > words) break;
         if (op == 15 && !*entry) model = o[1], snprintf(entry, sizeof entry, "%s", (const char *)(o + 3));
         if (op == 71 && o[1] < bound) {   // OpDecorate
            if (o[2] == 34) id[o[1]].set = o[3];
            if (o[2] == 33) id[o[1]].binding = o[3];
            if (o[2] == 2 || o[2] == 3) id[o[1]].block = o[2] - 1;
         }
         if (op >= 19 && op <= 39 && o[1] < bound) id[o[1]].def = o;                                   // types
         if (op >= 41 && op <= 52 && (*o >> 16) > 3 && o[2] < bound) id[o[2]].def = o;                 // constants
         if (op == 59 && id[o[2]].set < SETS && n[id[o[2]].set] < 4096) n[id[o[2]].set] += descriptor(id, bound, o, &b[id[o[2]].set][n[id[o[2]].set]]);
      }
      if (model != 5) { free(w); free(id); continue; }   // compute only
      uint32_t sets = SETS;
      while (sets && !n[sets - 1]) sets--;
      VkDescriptorSetLayout sl[SETS];
      for (uint32_t s = 0; s < sets; s++) {
         uint32_t u = 0;   // two variables may name the same binding: keep the larger
         for (uint32_t i = 0; i < n[s]; i++) {
            uint32_t k = 0;
            while (k < u && b[s][k].binding != b[s][i].binding) k++;
            if (k == u) b[s][u++] = b[s][i];
            else if (b[s][i].descriptorCount > b[s][k].descriptorCount) b[s][k] = b[s][i];
         }
         VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = u, .pBindings = b[s]};
         OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl[s]));
      }
      VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 256};
      VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = sets, .pSetLayouts = sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
      VkPipelineLayout pl;
      OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
      VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = len, .pCode = w};
      VkShaderModule sm;
      OK(vkCreateShaderModule(dev, &smi, NULL, &sm));
      VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = entry}, .layout = pl};
      VkPipeline pipe;
      fprintf(stderr, "SPV %s\n", argv[a]);
      r = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &pipe);
      if (r) printf("%s: vkCreateComputePipelines = %d\n", argv[a], r);
      free(w); free(id);
   }
   return 0;
}
