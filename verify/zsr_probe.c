// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2027 davdxpx
//
// Black-box Vulkan 1.3 dynamic-rendering probe for clean-room ZSR upscaler integration:
//   zsr_probe <driver .so, or libvulkan.so>
// Renders a downscaled 960x540 scene pass + 1920x1080 composite + full-res UI/HUD overlay pass
// via vkCmdBeginRendering/vkCmdEndRendering, verifies TU_ZSR=0 passthrough vs TU_ZSR=1/2 active
// scaling and HUD preservation, and checks DestroyDevice -> second CreateInstance/CreateDevice
// re-initialization without crashes.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define IFN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
#define DFN(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) DIE("no " #name)

enum {
   SW = 960, SH = 540,
   OW = 1920, OH = 1080,
   HUD_X = 32, HUD_Y = 32, HUD_W = 256, HUD_H = 64,
   FRAMES = 3
};

static const uint32_t scene_vert_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x0000002eu, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0008000fu, 0x00000000u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x0000000cu, 0x00000018u, 0x00000020u,
   0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x00030005u,
   0x00000009u, 0x00007675u, 0x00060005u, 0x0000000cu, 0x565f6c67u, 0x65747265u, 0x646e4978u, 0x00007865u,
   0x00040005u, 0x00000018u, 0x76755f76u, 0x00000000u, 0x00060005u, 0x0000001eu, 0x505f6c67u, 0x65567265u,
   0x78657472u, 0x00000000u, 0x00060006u, 0x0000001eu, 0x00000000u, 0x505f6c67u, 0x7469736fu, 0x006e6f69u,
   0x00070006u, 0x0000001eu, 0x00000001u, 0x505f6c67u, 0x746e696fu, 0x657a6953u, 0x00000000u, 0x00070006u,
   0x0000001eu, 0x00000002u, 0x435f6c67u, 0x4470696cu, 0x61747369u, 0x0065636eu, 0x00070006u, 0x0000001eu,
   0x00000003u, 0x435f6c67u, 0x446c6c75u, 0x61747369u, 0x0065636eu, 0x00030005u, 0x00000020u, 0x00000000u,
   0x00040047u, 0x0000000cu, 0x0000000bu, 0x0000002au, 0x00040047u, 0x00000018u, 0x0000001eu, 0x00000000u,
   0x00030047u, 0x0000001eu, 0x00000002u, 0x00050048u, 0x0000001eu, 0x00000000u, 0x0000000bu, 0x00000000u,
   0x00050048u, 0x0000001eu, 0x00000001u, 0x0000000bu, 0x00000001u, 0x00050048u, 0x0000001eu, 0x00000002u,
   0x0000000bu, 0x00000003u, 0x00050048u, 0x0000001eu, 0x00000003u, 0x0000000bu, 0x00000004u, 0x00020013u,
   0x00000002u, 0x00030021u, 0x00000003u, 0x00000002u, 0x00030016u, 0x00000006u, 0x00000020u, 0x00040017u,
   0x00000007u, 0x00000006u, 0x00000002u, 0x00040020u, 0x00000008u, 0x00000007u, 0x00000007u, 0x00040015u,
   0x0000000au, 0x00000020u, 0x00000001u, 0x00040020u, 0x0000000bu, 0x00000001u, 0x0000000au, 0x0004003bu,
   0x0000000bu, 0x0000000cu, 0x00000001u, 0x0004002bu, 0x0000000au, 0x0000000eu, 0x00000001u, 0x0004002bu,
   0x0000000au, 0x00000010u, 0x00000002u, 0x00040020u, 0x00000017u, 0x00000003u, 0x00000007u, 0x0004003bu,
   0x00000017u, 0x00000018u, 0x00000003u, 0x00040017u, 0x0000001au, 0x00000006u, 0x00000004u, 0x00040015u,
   0x0000001bu, 0x00000020u, 0x00000000u, 0x0004002bu, 0x0000001bu, 0x0000001cu, 0x00000001u, 0x0004001cu,
   0x0000001du, 0x00000006u, 0x0000001cu, 0x0006001eu, 0x0000001eu, 0x0000001au, 0x00000006u, 0x0000001du,
   0x0000001du, 0x00040020u, 0x0000001fu, 0x00000003u, 0x0000001eu, 0x0004003bu, 0x0000001fu, 0x00000020u,
   0x00000003u, 0x0004002bu, 0x0000000au, 0x00000021u, 0x00000000u, 0x0004002bu, 0x00000006u, 0x00000023u,
   0x40000000u, 0x0004002bu, 0x00000006u, 0x00000025u, 0x3f800000u, 0x0004002bu, 0x00000006u, 0x00000028u,
   0x3f000000u, 0x00040020u, 0x0000002cu, 0x00000003u, 0x0000001au, 0x00050036u, 0x00000002u, 0x00000004u,
   0x00000000u, 0x00000003u, 0x000200f8u, 0x00000005u, 0x0004003bu, 0x00000008u, 0x00000009u, 0x00000007u,
   0x0004003du, 0x0000000au, 0x0000000du, 0x0000000cu, 0x000500c4u, 0x0000000au, 0x0000000fu, 0x0000000du,
   0x0000000eu, 0x000500c7u, 0x0000000au, 0x00000011u, 0x0000000fu, 0x00000010u, 0x0004006fu, 0x00000006u,
   0x00000012u, 0x00000011u, 0x0004003du, 0x0000000au, 0x00000013u, 0x0000000cu, 0x000500c7u, 0x0000000au,
   0x00000014u, 0x00000013u, 0x00000010u, 0x0004006fu, 0x00000006u, 0x00000015u, 0x00000014u, 0x00050050u,
   0x00000007u, 0x00000016u, 0x00000012u, 0x00000015u, 0x0003003eu, 0x00000009u, 0x00000016u, 0x0004003du,
   0x00000007u, 0x00000019u, 0x00000009u, 0x0003003eu, 0x00000018u, 0x00000019u, 0x0004003du, 0x00000007u,
   0x00000022u, 0x00000009u, 0x0005008eu, 0x00000007u, 0x00000024u, 0x00000022u, 0x00000023u, 0x00050050u,
   0x00000007u, 0x00000026u, 0x00000025u, 0x00000025u, 0x00050083u, 0x00000007u, 0x00000027u, 0x00000024u,
   0x00000026u, 0x00050051u, 0x00000006u, 0x00000029u, 0x00000027u, 0x00000000u, 0x00050051u, 0x00000006u,
   0x0000002au, 0x00000027u, 0x00000001u, 0x00070050u, 0x0000001au, 0x0000002bu, 0x00000029u, 0x0000002au,
   0x00000028u, 0x00000025u, 0x00050041u, 0x0000002cu, 0x0000002du, 0x00000020u, 0x00000021u, 0x0003003eu,
   0x0000002du, 0x0000002bu, 0x000100fdu, 0x00010038u,
};

static const uint32_t scene_frag_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x00000036u, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0007000fu, 0x00000004u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x00000012u, 0x00000034u, 0x00030010u,
   0x00000004u, 0x00000007u, 0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u, 0x00000004u, 0x6e69616du,
   0x00000000u, 0x00040005u, 0x00000009u, 0x65736162u, 0x00000000u, 0x00040005u, 0x00000012u, 0x76755f76u,
   0x00000000u, 0x00030005u, 0x00000024u, 0x00746170u, 0x00040005u, 0x00000034u, 0x6f635f6fu, 0x00726f6cu,
   0x00040047u, 0x00000012u, 0x0000001eu, 0x00000000u, 0x00040047u, 0x00000034u, 0x0000001eu, 0x00000000u,
   0x00020013u, 0x00000002u, 0x00030021u, 0x00000003u, 0x00000002u, 0x00030016u, 0x00000006u, 0x00000020u,
   0x00040017u, 0x00000007u, 0x00000006u, 0x00000004u, 0x00040020u, 0x00000008u, 0x00000007u, 0x00000007u,
   0x0004002bu, 0x00000006u, 0x0000000au, 0x3e4ccccdu, 0x0004002bu, 0x00000006u, 0x0000000bu, 0x3f19999au,
   0x0004002bu, 0x00000006u, 0x0000000cu, 0x3ecccccdu, 0x0004002bu, 0x00000006u, 0x0000000du, 0x3f800000u,
   0x0007002cu, 0x00000007u, 0x0000000eu, 0x0000000au, 0x0000000bu, 0x0000000cu, 0x0000000du, 0x00020014u,
   0x0000000fu, 0x00040017u, 0x00000010u, 0x00000006u, 0x00000002u, 0x00040020u, 0x00000011u, 0x00000001u,
   0x00000010u, 0x0004003bu, 0x00000011u, 0x00000012u, 0x00000001u, 0x00040015u, 0x00000013u, 0x00000020u,
   0x00000000u, 0x0004002bu, 0x00000013u, 0x00000014u, 0x00000000u, 0x00040020u, 0x00000015u, 0x00000001u,
   0x00000006u, 0x0004002bu, 0x00000006u, 0x00000018u, 0x3f59999au, 0x0004002bu, 0x00000013u, 0x0000001cu,
   0x00000001u, 0x00040020u, 0x00000023u, 0x00000007u, 0x00000006u, 0x0004002bu, 0x00000006u, 0x00000027u,
   0x41800000u, 0x0004002bu, 0x00000006u, 0x0000002eu, 0x3e99999au, 0x00040020u, 0x00000033u, 0x00000003u,
   0x00000007u, 0x0004003bu, 0x00000033u, 0x00000034u, 0x00000003u, 0x00050036u, 0x00000002u, 0x00000004u,
   0x00000000u, 0x00000003u, 0x000200f8u, 0x00000005u, 0x0004003bu, 0x00000008u, 0x00000009u, 0x00000007u,
   0x0004003bu, 0x00000023u, 0x00000024u, 0x00000007u, 0x0003003eu, 0x00000009u, 0x0000000eu, 0x00050041u,
   0x00000015u, 0x00000016u, 0x00000012u, 0x00000014u, 0x0004003du, 0x00000006u, 0x00000017u, 0x00000016u,
   0x000500bau, 0x0000000fu, 0x00000019u, 0x00000017u, 0x00000018u, 0x000300f7u, 0x0000001bu, 0x00000000u,
   0x000400fau, 0x00000019u, 0x0000001au, 0x0000001bu, 0x000200f8u, 0x0000001au, 0x00050041u, 0x00000015u,
   0x0000001du, 0x00000012u, 0x0000001cu, 0x0004003du, 0x00000006u, 0x0000001eu, 0x0000001du, 0x000500bau,
   0x0000000fu, 0x0000001fu, 0x0000001eu, 0x00000018u, 0x000200f9u, 0x0000001bu, 0x000200f8u, 0x0000001bu,
   0x000700f5u, 0x0000000fu, 0x00000020u, 0x00000019u, 0x00000005u, 0x0000001fu, 0x0000001au, 0x000300f7u,
   0x00000022u, 0x00000000u, 0x000400fau, 0x00000020u, 0x00000021u, 0x00000022u, 0x000200f8u, 0x00000021u,
   0x00050041u, 0x00000015u, 0x00000025u, 0x00000012u, 0x00000014u, 0x0004003du, 0x00000006u, 0x00000026u,
   0x00000025u, 0x00050085u, 0x00000006u, 0x00000028u, 0x00000026u, 0x00000027u, 0x00050041u, 0x00000015u,
   0x00000029u, 0x00000012u, 0x0000001cu, 0x0004003du, 0x00000006u, 0x0000002au, 0x00000029u, 0x00050085u,
   0x00000006u, 0x0000002bu, 0x0000002au, 0x00000027u, 0x00050081u, 0x00000006u, 0x0000002cu, 0x00000028u,
   0x0000002bu, 0x0006000cu, 0x00000006u, 0x0000002du, 0x00000001u, 0x0000000au, 0x0000002cu, 0x0003003eu,
   0x00000024u, 0x0000002du, 0x0004003du, 0x00000006u, 0x0000002fu, 0x00000024u, 0x00050085u, 0x00000006u,
   0x00000030u, 0x0000002eu, 0x0000002fu, 0x00050081u, 0x00000006u, 0x00000031u, 0x0000000au, 0x00000030u,
   0x00050041u, 0x00000023u, 0x00000032u, 0x00000009u, 0x00000014u, 0x0003003eu, 0x00000032u, 0x00000031u,
   0x000200f9u, 0x00000022u, 0x000200f8u, 0x00000022u, 0x0004003du, 0x00000007u, 0x00000035u, 0x00000009u,
   0x0003003eu, 0x00000034u, 0x00000035u, 0x000100fdu, 0x00010038u,
};

static const uint32_t blit_frag_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x00000014u, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0008000fu, 0x00000004u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x00000009u, 0x0000000du, 0x00000011u,
   0x00030010u, 0x00000004u, 0x00000007u, 0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u, 0x00000004u,
   0x6e69616du, 0x00000000u, 0x00040005u, 0x00000009u, 0x6f635f6fu, 0x00726f6cu, 0x00040005u, 0x0000000du,
   0x65745f75u, 0x00000078u, 0x00040005u, 0x00000011u, 0x76755f76u, 0x00000000u, 0x00040047u, 0x00000009u,
   0x0000001eu, 0x00000000u, 0x00040047u, 0x0000000du, 0x00000021u, 0x00000000u, 0x00040047u, 0x0000000du,
   0x00000022u, 0x00000000u, 0x00040047u, 0x00000011u, 0x0000001eu, 0x00000000u, 0x00020013u, 0x00000002u,
   0x00030021u, 0x00000003u, 0x00000002u, 0x00030016u, 0x00000006u, 0x00000020u, 0x00040017u, 0x00000007u,
   0x00000006u, 0x00000004u, 0x00040020u, 0x00000008u, 0x00000003u, 0x00000007u, 0x0004003bu, 0x00000008u,
   0x00000009u, 0x00000003u, 0x00090019u, 0x0000000au, 0x00000006u, 0x00000001u, 0x00000000u, 0x00000000u,
   0x00000000u, 0x00000001u, 0x00000000u, 0x0003001bu, 0x0000000bu, 0x0000000au, 0x00040020u, 0x0000000cu,
   0x00000000u, 0x0000000bu, 0x0004003bu, 0x0000000cu, 0x0000000du, 0x00000000u, 0x00040017u, 0x0000000fu,
   0x00000006u, 0x00000002u, 0x00040020u, 0x00000010u, 0x00000001u, 0x0000000fu, 0x0004003bu, 0x00000010u,
   0x00000011u, 0x00000001u, 0x00050036u, 0x00000002u, 0x00000004u, 0x00000000u, 0x00000003u, 0x000200f8u,
   0x00000005u, 0x0004003du, 0x0000000bu, 0x0000000eu, 0x0000000du, 0x0004003du, 0x0000000fu, 0x00000012u,
   0x00000011u, 0x00050057u, 0x00000007u, 0x00000013u, 0x0000000eu, 0x00000012u, 0x0003003eu, 0x00000009u,
   0x00000013u, 0x000100fdu, 0x00010038u,
};

static const uint32_t hud_frag_spv[] = {
   0x07230203u, 0x00010600u, 0x0008000bu, 0x00000011u, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu,
   0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
   0x0007000fu, 0x00000004u, 0x00000004u, 0x6e69616du, 0x00000000u, 0x00000009u, 0x00000010u, 0x00030010u,
   0x00000004u, 0x00000007u, 0x00030003u, 0x00000002u, 0x000001c2u, 0x00040005u, 0x00000004u, 0x6e69616du,
   0x00000000u, 0x00040005u, 0x00000009u, 0x6f635f6fu, 0x00726f6cu, 0x00040005u, 0x00000010u, 0x76755f76u,
   0x00000000u, 0x00040047u, 0x00000009u, 0x0000001eu, 0x00000000u, 0x00040047u, 0x00000010u, 0x0000001eu,
   0x00000000u, 0x00020013u, 0x00000002u, 0x00030021u, 0x00000003u, 0x00000002u, 0x00030016u, 0x00000006u,
   0x00000020u, 0x00040017u, 0x00000007u, 0x00000006u, 0x00000004u, 0x00040020u, 0x00000008u, 0x00000003u,
   0x00000007u, 0x0004003bu, 0x00000008u, 0x00000009u, 0x00000003u, 0x0004002bu, 0x00000006u, 0x0000000au,
   0x3f800000u, 0x0004002bu, 0x00000006u, 0x0000000bu, 0x3f666666u, 0x0004002bu, 0x00000006u, 0x0000000cu,
   0x3dcccccdu, 0x0007002cu, 0x00000007u, 0x0000000du, 0x0000000au, 0x0000000bu, 0x0000000cu, 0x0000000au,
   0x00040017u, 0x0000000eu, 0x00000006u, 0x00000002u, 0x00040020u, 0x0000000fu, 0x00000001u, 0x0000000eu,
   0x0004003bu, 0x0000000fu, 0x00000010u, 0x00000001u, 0x00050036u, 0x00000002u, 0x00000004u, 0x00000000u,
   0x00000003u, 0x000200f8u, 0x00000005u, 0x0003003eu, 0x00000009u, 0x0000000du, 0x000100fdu, 0x00010038u,
};

struct sample_result {
   uint8_t scene[4];
   uint8_t edge_out[4];
   uint8_t edge_in[4];
   uint8_t hud[4];
   uint32_t hash;
};

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags want) {
   for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
      if ((bits >> i & 1u) && (mp->memoryTypes[i].propertyFlags & want) == want) return i;
   DIE("no memory type for bits=0x%x flags=0x%x", bits, want);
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
   if (mod && mod->common.methods && mod->common.methods->open &&
       !mod->common.methods->open(&mod->common, HWVULKAN_DEVICE_0, (struct hw_device_t **)&hal) && hal) {
      gipa = hal->GetInstanceProcAddr;
      ci = hal->CreateInstance;
   }
   if (!gipa || !ci) DIE("no Vulkan entrypoint in %s", path);
   *out_lib = lib;
   *out_hal = hal;
   *out_gipa = gipa;
   *out_ci = ci;
}

static void run_instance_cycle(PFN_vkGetInstanceProcAddr gipa, PFN_vkCreateInstance create_instance,
                               int cycle_idx, int mode, struct sample_result *res) {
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
   if ((r && r != VK_INCOMPLETE) || !one) DIE("cycle %d: no device (%d)", cycle_idx, r);

   VkPhysicalDeviceProperties pp;
   vkGetPhysicalDeviceProperties(pd, &pp);
   if (cycle_idx == 0) printf("  [TU_ZSR=%d] device: %s (driverVersion 0x%x)\n", mode, pp.deviceName, pp.driverVersion);

   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);

   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
   VkPhysicalDeviceVulkan13Features f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = VK_TRUE};
   VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
   VkDevice dev = VK_NULL_HANDLE;
   OK(vkCreateDevice(pd, &dci, NULL, &dev));

   PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
   DFN(vkDestroyDevice);
   DFN(vkDeviceWaitIdle);
   DFN(vkGetDeviceQueue);
   DFN(vkCreateImage);
   DFN(vkDestroyImage);
   DFN(vkGetImageMemoryRequirements);
   DFN(vkBindImageMemory);
   DFN(vkCreateImageView);
   DFN(vkDestroyImageView);
   DFN(vkCreateSampler);
   DFN(vkDestroySampler);
   DFN(vkCreateBuffer);
   DFN(vkDestroyBuffer);
   DFN(vkGetBufferMemoryRequirements);
   DFN(vkBindBufferMemory);
   DFN(vkAllocateMemory);
   DFN(vkFreeMemory);
   DFN(vkMapMemory);
   DFN(vkUnmapMemory);
   DFN(vkCreateShaderModule);
   DFN(vkDestroyShaderModule);
   DFN(vkCreateDescriptorSetLayout);
   DFN(vkDestroyDescriptorSetLayout);
   DFN(vkCreateDescriptorPool);
   DFN(vkDestroyDescriptorPool);
   DFN(vkAllocateDescriptorSets);
   DFN(vkUpdateDescriptorSets);
   DFN(vkCreatePipelineLayout);
   DFN(vkDestroyPipelineLayout);
   DFN(vkCreateGraphicsPipelines);
   DFN(vkDestroyPipeline);
   DFN(vkCreateCommandPool);
   DFN(vkDestroyCommandPool);
   DFN(vkAllocateCommandBuffers);
   DFN(vkResetCommandBuffer);
   DFN(vkBeginCommandBuffer);
   DFN(vkEndCommandBuffer);
   DFN(vkCmdPipelineBarrier);
   DFN(vkCmdBeginRendering);
   DFN(vkCmdEndRendering);
   DFN(vkCmdSetViewport);
   DFN(vkCmdSetScissor);
   DFN(vkCmdBindPipeline);
   DFN(vkCmdBindDescriptorSets);
   DFN(vkCmdDraw);
   DFN(vkCmdCopyImageToBuffer);
   DFN(vkQueueSubmit);
   DFN(vkQueueWaitIdle);

   VkQueue q = VK_NULL_HANDLE;
   vkGetDeviceQueue(dev, 0, 0, &q);

   const VkFormat cf = VK_FORMAT_R8G8B8A8_UNORM, df = VK_FORMAT_D32_SFLOAT;
   const uint32_t widths[3] = {SW, SW, OW}, heights[3] = {SH, SH, OH};
   VkImage images[3];
   VkDeviceMemory img_mem[3];
   VkImageView views[3];
   for (int i = 0; i < 3; i++) {
      const int is_depth = (i == 1);
      VkImageCreateInfo ii = {
         VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
         .flags = is_depth ? 0 : VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT,
         .imageType = VK_IMAGE_TYPE_2D,
         .format = is_depth ? df : cf,
         .extent = {widths[i], heights[i], 1},
         .mipLevels = 1,
         .arrayLayers = 1,
         .samples = VK_SAMPLE_COUNT_1_BIT,
         .tiling = VK_IMAGE_TILING_OPTIMAL,
         .usage = is_depth ? (VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)
                           : (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT),
      };
      OK(vkCreateImage(dev, &ii, NULL, &images[i]));
      VkMemoryRequirements mr;
      vkGetImageMemoryRequirements(dev, images[i], &mr);
      VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
                                  .memoryTypeIndex = find_mem_type(&mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
      OK(vkAllocateMemory(dev, &mai, NULL, &img_mem[i]));
      OK(vkBindImageMemory(dev, images[i], img_mem[i], 0));
      VkImageViewCreateInfo iv = {
         VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
         .image = images[i],
         .viewType = VK_IMAGE_VIEW_TYPE_2D,
         .format = ii.format,
         .subresourceRange = {is_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
      };
      OK(vkCreateImageView(dev, &iv, NULL, &views[i]));
   }

   VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)OW * OH * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
   VkBuffer read_buf = VK_NULL_HANDLE;
   OK(vkCreateBuffer(dev, &bi, NULL, &read_buf));
   VkMemoryRequirements bmr;
   vkGetBufferMemoryRequirements(dev, read_buf, &bmr);
   VkMemoryAllocateInfo bmai = {
      VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = bmr.size,
      .memoryTypeIndex = find_mem_type(&mp, bmr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
   };
   VkDeviceMemory read_mem = VK_NULL_HANDLE;
   uint8_t *pixels = NULL;
   OK(vkAllocateMemory(dev, &bmai, NULL, &read_mem));
   OK(vkBindBufferMemory(dev, read_buf, read_mem, 0));
   OK(vkMapMemory(dev, read_mem, 0, VK_WHOLE_SIZE, 0, (void **)&pixels));
   memset(pixels, 0, (size_t)OW * OH * 4);

   VkSamplerCreateInfo sai = {
      VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_LINEAR,
      .minFilter = VK_FILTER_LINEAR,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
   };
   VkSampler sampler = VK_NULL_HANDLE;
   OK(vkCreateSampler(dev, &sai, NULL, &sampler));

   VkDescriptorSetLayoutBinding dslb = {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
   VkDescriptorSetLayoutCreateInfo dsli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &dslb};
   VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
   OK(vkCreateDescriptorSetLayout(dev, &dsli, NULL, &dsl));

   VkDescriptorPoolSize dps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &dps};
   VkDescriptorPool dp = VK_NULL_HANDLE;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));

   VkDescriptorSetAllocateInfo dsai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &dsl};
   VkDescriptorSet dset = VK_NULL_HANDLE;
   OK(vkAllocateDescriptorSets(dev, &dsai, &dset));

   VkDescriptorImageInfo dii = {sampler, views[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
   VkWriteDescriptorSet wds = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .descriptorCount = 1,
                               .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii};
   vkUpdateDescriptorSets(dev, 1, &wds, 0, NULL);

   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &dsl};
   VkPipelineLayout pl = VK_NULL_HANDLE;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));

   const uint32_t *spv_code[4] = {scene_vert_spv, scene_frag_spv, blit_frag_spv, hud_frag_spv};
   const size_t spv_size[4] = {sizeof(scene_vert_spv), sizeof(scene_frag_spv), sizeof(blit_frag_spv), sizeof(hud_frag_spv)};
   VkShaderModule sm[4];
   for (int i = 0; i < 4; i++) {
      VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = spv_size[i], .pCode = spv_code[i]};
      OK(vkCreateShaderModule(dev, &smi, NULL, &sm[i]));
   }

   VkPipeline pipe[3]; // 0=scene, 1=blit, 2=hud
   for (int k = 0; k < 3; k++) {
      VkPipelineShaderStageCreateInfo st[2] = {
         {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sm[0], .pName = "main"},
         {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sm[k + 1], .pName = "main"},
      };
      VkPipelineVertexInputStateCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
      VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
      VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1.0f};
      VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
      VkPipelineDepthStencilStateCreateInfo ds = {
         VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
         .depthTestEnable = k == 0 ? VK_TRUE : VK_FALSE,
         .depthWriteEnable = k == 0 ? VK_TRUE : VK_FALSE,
         .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
      };
      VkPipelineColorBlendAttachmentState ba = {
         .blendEnable = k == 2 ? VK_TRUE : VK_FALSE,
         .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
         .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
         .colorBlendOp = VK_BLEND_OP_ADD,
         .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
         .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
         .alphaBlendOp = VK_BLEND_OP_ADD,
         .colorWriteMask = 0xf,
      };
      VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
      VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn};
      VkPipelineRenderingCreateInfo ren = {
         VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
         .colorAttachmentCount = 1,
         .pColorAttachmentFormats = &cf,
         .depthAttachmentFormat = k == 0 ? df : VK_FORMAT_UNDEFINED,
      };
      VkGraphicsPipelineCreateInfo gi = {
         VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
         .pNext = &ren,
         .stageCount = 2,
         .pStages = st,
         .pVertexInputState = &vi,
         .pInputAssemblyState = &ia,
         .pViewportState = &vp,
         .pRasterizationState = &rs,
         .pMultisampleState = &ms,
         .pDepthStencilState = &ds,
         .pColorBlendState = &cb,
         .pDynamicState = &dy,
         .layout = pl,
      };
      OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, NULL, &pipe[k]));
   }

   VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool cp = VK_NULL_HANDLE;
   OK(vkCreateCommandPool(dev, &cpi, NULL, &cp));
   VkCommandBufferAllocateInfo cbai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
   VkCommandBuffer cb = VK_NULL_HANDLE;
   OK(vkAllocateCommandBuffers(dev, &cbai, &cb));

   for (int f = 0; f < FRAMES; f++) {
      OK(vkResetCommandBuffer(cb, 0));
      VkCommandBufferBeginInfo cbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      OK(vkBeginCommandBuffer(cb, &cbi));

      VkImageMemoryBarrier init_bar[3] = {
         {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .oldLayout = f == 0 ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
          .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .image = images[0], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
         {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
          .oldLayout = f == 0 ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
          .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .image = images[1], .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}},
         {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          .oldLayout = f == 0 ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
          .image = images[2], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}},
      };
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, 0, 0, NULL, 0, NULL, 3, init_bar);

      // Pass 1: Downscaled 960x540 scene pass with depth
      VkRenderingAttachmentInfo sc_col = {
         VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = views[0],
         .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
         .clearValue = {.color = {.float32 = {0.0f, 0.0f, 0.25f, 1.0f}}},
      };
      VkRenderingAttachmentInfo sc_dep = {
         VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = views[1],
         .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
         .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
         .clearValue = {.depthStencil = {1.0f, 0}},
      };
      VkRenderingInfo sc_ri = {
         VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {SW, SH}}, .layerCount = 1,
         .colorAttachmentCount = 1, .pColorAttachments = &sc_col, .pDepthAttachment = &sc_dep,
      };
      vkCmdBeginRendering(cb, &sc_ri);
      VkViewport sc_vp = {0.0f, 0.0f, (float)SW, (float)SH, 0.0f, 1.0f};
      VkRect2D sc_rect = {{0, 0}, {SW, SH}};
      vkCmdSetViewport(cb, 0, 1, &sc_vp);
      vkCmdSetScissor(cb, 0, 1, &sc_rect);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[0]);
      vkCmdDraw(cb, 3, 1, 0, 0);
      vkCmdEndRendering(cb);

      VkImageMemoryBarrier to_sample = {
         VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
         .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
         .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
         .image = images[0], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
      };
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                           0, 0, NULL, 0, NULL, 1, &to_sample);

      // Pass 2: Full-resolution 1920x1080 composite pass sampling downscaled scene
      VkRenderingAttachmentInfo out_clear = {
         VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = views[2],
         .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
         .clearValue = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
      };
      VkRenderingInfo out_ri = {
         VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {OW, OH}}, .layerCount = 1,
         .colorAttachmentCount = 1, .pColorAttachments = &out_clear,
      };
      vkCmdBeginRendering(cb, &out_ri);
      VkViewport full_vp = {0.0f, 0.0f, (float)OW, (float)OH, 0.0f, 1.0f};
      VkRect2D full_rect = {{0, 0}, {OW, OH}};
      vkCmdSetViewport(cb, 0, 1, &full_vp);
      vkCmdSetScissor(cb, 0, 1, &full_rect);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[1]);
      vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &dset, 0, NULL);
      vkCmdDraw(cb, 3, 1, 0, 0);
      vkCmdEndRendering(cb);

      VkMemoryBarrier pass_mb = {
         VK_STRUCTURE_TYPE_MEMORY_BARRIER,
         .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
      };
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           0, 1, &pass_mb, 0, NULL, 0, NULL);

      // Pass 3: Full-resolution 1920x1080 UI/HUD overlay pass
      VkRenderingAttachmentInfo hud_att = {
         VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = views[2],
         .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      };
      VkRenderingInfo hud_ri = {
         VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {OW, OH}}, .layerCount = 1,
         .colorAttachmentCount = 1, .pColorAttachments = &hud_att,
      };
      vkCmdBeginRendering(cb, &hud_ri);
      VkRect2D hud_rect = {{HUD_X, HUD_Y}, {HUD_W, HUD_H}};
      vkCmdSetViewport(cb, 0, 1, &full_vp);
      vkCmdSetScissor(cb, 0, 1, &hud_rect);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe[2]);
      vkCmdDraw(cb, 3, 1, 0, 0);
      vkCmdEndRendering(cb);

      VkImageMemoryBarrier to_copy = {
         VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
         .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
         .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
         .image = images[2], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
      };
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, 0, NULL, 0, NULL, 1, &to_copy);

      VkBufferImageCopy reg = {
         .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
         .imageExtent = {OW, OH, 1},
      };
      vkCmdCopyImageToBuffer(cb, images[2], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read_buf, 1, &reg);

      VkMemoryBarrier host_mb = {
         VK_STRUCTURE_TYPE_MEMORY_BARRIER,
         .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
      };
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host_mb, 0, NULL, 0, NULL);
      OK(vkEndCommandBuffer(cb));

      VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
      OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      OK(vkQueueWaitIdle(q));
   }

   const uint8_t *p_scene = pixels + ((size_t)540 * OW + 960) * 4;
   const uint8_t *p_edge_out = pixels + ((size_t)(HUD_Y + HUD_H / 2) * OW + (HUD_X - 4)) * 4;
   const uint8_t *p_edge_in = pixels + ((size_t)(HUD_Y + HUD_H / 2) * OW + (HUD_X + 4)) * 4;
   const uint8_t *p_hud = pixels + ((size_t)(HUD_Y + HUD_H / 2) * OW + (HUD_X + HUD_W / 2)) * 4;
   memcpy(res->scene, p_scene, 4);
   memcpy(res->edge_out, p_edge_out, 4);
   memcpy(res->edge_in, p_edge_in, 4);
   memcpy(res->hud, p_hud, 4);

   uint32_t h = 2166136261u;
   for (size_t i = 0; i < (size_t)OW * OH * 4; i += 17) h = (h ^ pixels[i]) * 16777619u;
   res->hash = h;

   OK(vkDeviceWaitIdle(dev));
   vkDestroyCommandPool(dev, cp, NULL);
   for (int k = 0; k < 3; k++) vkDestroyPipeline(dev, pipe[k], NULL);
   for (int i = 0; i < 4; i++) vkDestroyShaderModule(dev, sm[i], NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   vkDestroySampler(dev, sampler, NULL);
   vkUnmapMemory(dev, read_mem);
   vkDestroyBuffer(dev, read_buf, NULL);
   vkFreeMemory(dev, read_mem, NULL);
   for (int i = 0; i < 3; i++) {
      vkDestroyImageView(dev, views[i], NULL);
      vkDestroyImage(dev, images[i], NULL);
      vkFreeMemory(dev, img_mem[i], NULL);
   }
   vkDestroyDevice(dev, NULL);
   vkDestroyInstance(inst, NULL);
}

static void check_pixels(int mode, const struct sample_result *r0, const struct sample_result *r1) {
   printf("  [TU_ZSR=%d] cycle0 scene=(%u,%u,%u,%u) hud=(%u,%u,%u,%u) edge_out=(%u,%u,%u,%u) edge_in=(%u,%u,%u,%u) hash=%08x\n",
          mode, r0->scene[0], r0->scene[1], r0->scene[2], r0->scene[3],
          r0->hud[0], r0->hud[1], r0->hud[2], r0->hud[3],
          r0->edge_out[0], r0->edge_out[1], r0->edge_out[2], r0->edge_out[3],
          r0->edge_in[0], r0->edge_in[1], r0->edge_in[2], r0->edge_in[3], r0->hash);
   printf("  [TU_ZSR=%d] cycle1 scene=(%u,%u,%u,%u) hud=(%u,%u,%u,%u) hash=%08x\n",
          mode, r1->scene[0], r1->scene[1], r1->scene[2], r1->scene[3],
          r1->hud[0], r1->hud[1], r1->hud[2], r1->hud[3], r1->hash);

   if (mode == 0) {
      if (abs((int)r0->scene[0] - 51) > 2 || abs((int)r0->scene[1] - 153) > 2 ||
          abs((int)r0->scene[2] - 102) > 2 || r0->scene[3] < 253)
         DIE("TU_ZSR=0 passthrough scene pixel mismatch");
      if (memcmp(r0, r1, sizeof(*r0)) != 0)
         DIE("TU_ZSR=0 re-init output mismatch");
   } else {
      if (r0->scene[3] < 245 || r0->scene[1] < 100 || r0->scene[1] <= r0->scene[0] || r0->scene[1] <= r0->scene[2])
         DIE("TU_ZSR=%d invalid scene output pixel", mode);
      if (r1->scene[3] < 245 || r1->scene[1] < 100)
         DIE("TU_ZSR=%d invalid scene output after re-init", mode);
   }

   for (int c = 0; c < 2; c++) {
      const struct sample_result *r = c ? r1 : r0;
      if (r->hud[0] < 245 || abs((int)r->hud[1] - 230) > 10 || r->hud[2] > 40 || r->hud[3] < 250)
         DIE("TU_ZSR=%d cycle%d HUD pixel corrupted (%u,%u,%u,%u)", mode, c, r->hud[0], r->hud[1], r->hud[2], r->hud[3]);
      if (r->edge_in[0] < 245 || r->edge_out[0] > 80)
         DIE("TU_ZSR=%d cycle%d HUD boundary not preserved (out.r=%u in.r=%u)", mode, c, r->edge_out[0], r->edge_in[0]);
   }
}

static void verify_zsr_loaded_state(const char *driver, int mode) {
   char zsr_path[512];
   const char *slash = strrchr(driver, '/');
   void *h = NULL;
   if (slash && (size_t)(slash - driver) + sizeof("/libturnip_zsr.so") < sizeof(zsr_path)) {
      size_t d = (size_t)(slash - driver);
      memcpy(zsr_path, driver, d);
      memcpy(zsr_path + d, "/libturnip_zsr.so", sizeof("/libturnip_zsr.so"));
      h = dlopen(zsr_path, RTLD_NOLOAD | RTLD_LOCAL);
   }
   if (!h)
      h = dlopen("libturnip_zsr.so", RTLD_NOLOAD | RTLD_LOCAL);

   if (mode == 0) {
      if (strstr(driver, "libturnip_zsr.so") == NULL && h != NULL) {
         dlclose(h);
         DIE("TU_ZSR=0 unexpectedly loaded libturnip_zsr.so");
      }
   } else {
      if (!h)
         DIE("TU_ZSR=%d did NOT load libturnip_zsr.so (passthrough false-PASS blocked)", mode);
      void *sym = dlsym(h, "zsr_wrap_gipa");
      dlclose(h);
      if (!sym)
         DIE("TU_ZSR=%d loaded libturnip_zsr.so but missing zsr_wrap_gipa", mode);
   }
}

static int run_single_mode(const char *driver, int mode) {
   void *lib = NULL;
   hwvulkan_device_t *hal = NULL;
   PFN_vkGetInstanceProcAddr gipa = NULL;
   PFN_vkCreateInstance ci = NULL;
   open_driver(driver, &lib, &hal, &gipa, &ci);
   struct sample_result r0, r1;
   run_instance_cycle(gipa, ci, 0, mode, &r0);
   run_instance_cycle(gipa, ci, 1, mode, &r1);
   verify_zsr_loaded_state(driver, mode);
   check_pixels(mode, &r0, &r1);
   if (hal && hal->common.close) hal->common.close(&hal->common);
   dlclose(lib);
   printf("PASS: TU_ZSR=%d dynamic rendering + HUD preservation + re-init\n", mode);
   return 0;
}

int main(int argc, char **argv) {
   if (argc < 2) DIE("usage: zsr_probe <driver .so>");
   const char *env = getenv("TU_ZSR");
   if (env) return run_single_mode(argv[1], atoi(env));

   const int modes[3] = {0, 1, 2};
   for (int i = 0; i < 3; i++) {
      pid_t pid = fork();
      if (pid < 0) DIE("fork");
      if (pid == 0) {
         char val[8];
         snprintf(val, sizeof(val), "%d", modes[i]);
         setenv("TU_ZSR", val, 1);
         _exit(run_single_mode(argv[1], modes[i]));
      }
      int status = 0;
      if (waitpid(pid, &status, 0) < 0) DIE("waitpid");
      if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
         DIE("TU_ZSR=%d child failed (status=0x%x)", modes[i], status);
   }
   puts("PASS: zsr_probe all modes (TU_ZSR=0,1,2) + re-init OK");
   return 0;
}
