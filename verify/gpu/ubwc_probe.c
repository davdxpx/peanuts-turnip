// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 davdxpx
//
// Which images does a driver compress when their view list holds a second format?
//   ubwc_probe <driver .so, or libvulkan.so for the phone's own> [pattern.vert.spv pattern.frag.spv fetch.comp.spv fetchf.comp.spv]
// A compressed image has a flag buffer and is larger than one without. Prints both sizes and, for each
// second format, yes or no. "?" is a size that fits neither. With the shaders it also draws a pattern into
// a linear image, which nothing compresses, into one with the second format in its list, and into ones that any
// format may view. There the view in the second format turns up at different times. It reads each in both
// formats, and counts the texels that differ from the linear one.
#include <dlfcn.h>
#include <hardware/hwvulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define DIE(...) do { printf("FAIL: " __VA_ARGS__); puts(""); exit(1); } while (0)
#define OK(call) do { VkResult r_ = (call); if (r_) DIE("%s = %d", #call, r_); } while (0)
#define FN(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) DIE("no " #name)
#define F(n) {VK_FORMAT_##n, #n}
static const struct { VkFormat f; const char *name; } fmt[] = {
   F(R8G8B8A8_UNORM), F(R8G8B8A8_SRGB), F(R8G8B8A8_UINT), F(B8G8R8A8_UNORM), F(A2B10G10R10_UNORM_PACK32), F(B10G11R11_UFLOAT_PACK32),
   F(R32_UINT), F(R32_SFLOAT), F(R16G16_SFLOAT), F(R16G16_UINT), F(R16G16B16A16_SFLOAT), F(R16G16B16A16_UINT), F(R32G32_UINT),
   F(R8_UNORM), F(R8_UINT), F(R8G8_UNORM), F(R16_UINT), F(R16_SFLOAT),
   F(A2B10G10R10_UINT_PACK32), F(B8G8R8A8_UINT), F(R32G32_SFLOAT), F(R16G16_UNORM), F(R16G16B16A16_UNORM), F(R16_UNORM), F(R8G8_UINT),
};
static const int size[] = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 8, 8, 8, 1, 1, 2, 2, 2, 4, 4, 8, 4, 8, 2, 2};
enum { N = sizeof fmt / sizeof *fmt };

static PFN_vkCreateImage create_image;
static PFN_vkGetImageMemoryRequirements requirements;
static PFN_vkDestroyImage destroy_image;

static long bytes(VkDevice d, VkImageUsageFlags usage, int n, const VkFormat *list) {
   VkImageFormatListCreateInfo fl = {VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, .viewFormatCount = n, .pViewFormats = list};
   VkImageCreateInfo i = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = n > 1 ? &fl : NULL, .flags = n != 1 ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0, .imageType = VK_IMAGE_TYPE_2D, .format = list[0],
      .extent = {1280, 720, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = usage};
   VkImage im;
   if (create_image(d, &i, NULL, &im)) return -1;
   VkMemoryRequirements r;
   requirements(d, im, &r);
   destroy_image(d, im, NULL);
   return r.size;
}

enum { W = 1280, H = 720 };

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

static int check(PFN_vkGetInstanceProcAddr gipa, VkInstance inst, VkPhysicalDevice pd, VkDevice dev, char **spv) {
   FN(vkGetDeviceQueue); FN(vkGetPhysicalDeviceMemoryProperties); FN(vkCreateShaderModule); FN(vkAllocateMemory); FN(vkFreeMemory); FN(vkBindImageMemory); FN(vkMapMemory);
   FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements); FN(vkBindBufferMemory); FN(vkCreateImageView); FN(vkDestroyImageView); FN(vkCreateSampler);
   FN(vkCreateDescriptorSetLayout); FN(vkCreateDescriptorPool); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets); FN(vkCreatePipelineLayout);
   FN(vkCreateGraphicsPipelines); FN(vkCreateComputePipelines); FN(vkDestroyPipeline); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkBeginCommandBuffer);
   FN(vkEndCommandBuffer); FN(vkCmdPipelineBarrier); FN(vkCmdBeginRendering); FN(vkCmdEndRendering); FN(vkCmdBindPipeline); FN(vkCmdBindDescriptorSets); FN(vkCmdDraw);
   FN(vkCmdDispatch); FN(vkQueueSubmit); FN(vkQueueWaitIdle);
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
   VkSampler sampler;
   OK(vkCreateSampler(dev, &si, NULL, &sampler));
   VkDescriptorSetLayoutBinding b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT}, {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT}};
   VkDescriptorSetLayoutCreateInfo sli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b};
   VkDescriptorSetLayout sl;
   OK(vkCreateDescriptorSetLayout(dev, &sli, NULL, &sl));
   VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2}};
   VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2, .poolSizeCount = 2, .pPoolSizes = ps};
   VkDescriptorPool dp;
   OK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dsi = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 2, .pSetLayouts = (VkDescriptorSetLayout[]){sl, sl}};
   VkDescriptorSet set[2];
   OK(vkAllocateDescriptorSets(dev, &dsi, set));
   VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl};
   VkPipelineLayout pl;
   OK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkPipelineShaderStageCreateInfo st[4];
   for (int i = 0; i < 4; i++)
      st[i] = (VkPipelineShaderStageCreateInfo){VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : i == 1 ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT,
         .module = shader(vkCreateShaderModule, dev, spv[i]), .pName = "main"};
   VkPipeline fetch[2];   // in its own format, in the second one
   for (int i = 0; i < 2; i++) {
      VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = st[3 - i], .layout = pl};
      OK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &fetch[i]));
   }
   const size_t bytes_out = W * H * 16;
   VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = bytes_out * 2, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
   VkBuffer buf;
   OK(vkCreateBuffer(dev, &bi, NULL, &buf));
   VkMemoryRequirements mr;
   vkGetBufferMemoryRequirements(dev, buf, &mr);
   uint32_t type = 0;
   const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
   while (!(mr.memoryTypeBits >> type & 1) || (mp.memoryTypes[type].propertyFlags & host) != host) if (++type == mp.memoryTypeCount) DIE("no host memory");
   VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = type};
   VkDeviceMemory bmem;
   uint32_t *out;
   OK(vkAllocateMemory(dev, &mai, NULL, &bmem));
   OK(vkBindBufferMemory(dev, buf, bmem, 0));
   OK(vkMapMemory(dev, bmem, 0, VK_WHOLE_SIZE, 0, (void **)&out));
   uint32_t *want = malloc(bytes_out * 2);
   VkCommandPoolCreateInfo cpo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
   VkCommandPool pool;
   OK(vkCreateCommandPool(dev, &cpo, NULL, &pool));
   VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
   VkCommandBuffer c;
   OK(vkAllocateCommandBuffers(dev, &cai, &c));

   const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
   // the second format comes: after the drawing, with a list of formats and without; before it; between recording and submit;
   // in the middle of the command buffer; after the drawing, and then it is drawn again
   enum { LISTED = 1, ANY, FIRST, RECORDED, ONE_BUFFER, AGAIN, KINDS };
   static const char *const what[] = {"", "listed:    ", "any format:", "view first:", "recorded:  ", "one buffer:", "again:     "};
   int images = 0;
   int bad = 0;
   for (int a = 0; a < N; a++) {
      if (strstr(fmt[a].name, "UINT")) continue;     // the pattern is made of floats
      VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
      VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
      VkViewport vp = {0, 0, W, H, 0, 1};
      VkRect2D area = {{0, 0}, {W, H}};
      VkPipelineViewportStateCreateInfo vs = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &area};
      VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
      VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
      VkPipelineColorBlendAttachmentState ba = {.colorWriteMask = 15};
      VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
      VkPipelineRenderingCreateInfo ri = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt[a].f};
      VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
         .pViewportState = &vs, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .layout = pl};
      VkPipeline draw;
      OK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, NULL, &draw));
      for (int v = 0; v < N; v++) {
         if (size[a] != size[v] || !strstr(fmt[v].name, "UINT")) continue;
         const VkFormat list[2] = {fmt[a].f, fmt[v].f};
         if (bytes(dev, usage, 2, list) < 0) continue;   // no such format here
         for (int kind = 0; kind < KINDS; kind++) {   // 0 is linear
            if (kind && bytes(dev, usage, kind == LISTED ? 2 : 0, list) <= W * H * size[a]) { printf("%-26s as %-18s %s not compressed\n", fmt[a].name, fmt[v].name, what[kind]); continue; }
            VkImageFormatListCreateInfo fl = {VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, .viewFormatCount = 2, .pViewFormats = list};
            // no two images have the same height, so that a driver can not know the image from the one before
            VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = kind == LISTED ? &fl : NULL, .flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT, .imageType = VK_IMAGE_TYPE_2D, .format = fmt[a].f, .tiling = kind ? VK_IMAGE_TILING_OPTIMAL : VK_IMAGE_TILING_LINEAR,
               .extent = {W, H + images++, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = usage};
            VkImage im;
            OK(create_image(dev, &ii, NULL, &im));
            requirements(dev, im, &mr);
            type = 0;
            while (!(mr.memoryTypeBits >> type & 1) || !(mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) if (++type == mp.memoryTypeCount) DIE("no memory type");
            mai.allocationSize = mr.size; mai.memoryTypeIndex = type;
            VkDeviceMemory mem;
            OK(vkAllocateMemory(dev, &mai, NULL, &mem));
            OK(vkBindImageMemory(dev, im, mem, 0));
            VkImageView view[2];
            // an integer view can not be rendered to by this pipeline, and is only read
#define VIEW(i) do { \
               VkImageViewUsageCreateInfo vu = {VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, .usage = i ? VK_IMAGE_USAGE_SAMPLED_BIT : usage}; \
               VkImageViewCreateInfo iv = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .pNext = &vu, .image = im, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = list[i], .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}}; \
               OK(vkCreateImageView(dev, &iv, NULL, &view[i])); \
            } while (0)
#define DESCRIPTOR(i) do { \
               VkDescriptorImageInfo di = {sampler, view[i], VK_IMAGE_LAYOUT_GENERAL}; \
               VkDescriptorBufferInfo db = {buf, i ? 0 : bytes_out, bytes_out}; \
               VkWriteDescriptorSet w[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set[i], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di}, \
                  {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set[i], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &db}}; \
               vkUpdateDescriptorSets(dev, 2, w, 0, NULL); \
            } while (0)
#define FOREIGN(when) do { if (kind == when) { VIEW(1); DESCRIPTOR(1); } } while (0)
#define SUBMIT() do { OK(vkQueueSubmit(q, 1, &su, VK_NULL_HANDLE)); OK(vkQueueWaitIdle(q)); } while (0)
#define BARRIER(from, from_access, to, to_access) do { \
               VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = from_access, .dstAccessMask = to_access, .oldLayout = layout, .newLayout = VK_IMAGE_LAYOUT_GENERAL, \
                  .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = im, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}}; \
               vkCmdPipelineBarrier(c, from, to, 0, 0, NULL, 0, NULL, 1, &ib); \
               layout = VK_IMAGE_LAYOUT_GENERAL; \
            } while (0)
            VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
            VkCommandBufferBeginInfo be = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            VkSubmitInfo su = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &c};
            memset(out, 0xaa, bytes_out * 2);
            VIEW(0);
            DESCRIPTOR(0);
            FOREIGN(FIRST);
            for (int round = 0; round < (kind == AGAIN ? 2 : 1); round++) {
               OK(vkBeginCommandBuffer(c, &be));
               for (int pass = !round; pass < 2; pass++) {   // the second round clears it, then draws again
                  BARRIER(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT);
                  VkRenderingAttachmentInfo at = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view[0], .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = round && pass ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
                  VkRenderingInfo rn = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = area, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &at};
                  vkCmdBeginRendering(c, &rn);
                  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, draw);
                  if (pass) vkCmdDraw(c, 3, 1, 0, 0);
                  vkCmdEndRendering(c);
               }
               if (kind != ONE_BUFFER) {
                  OK(vkEndCommandBuffer(c));
                  FOREIGN(RECORDED);
                  SUBMIT();
                  FOREIGN(0); FOREIGN(LISTED); FOREIGN(ANY); if (!round) FOREIGN(AGAIN);
                  OK(vkBeginCommandBuffer(c, &be));
               }
               BARRIER(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
               FOREIGN(ONE_BUFFER);
               for (int i = 0; i < 2; i++) {
                  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, fetch[i]);
                  vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set[i], 0, NULL);
                  vkCmdDispatch(c, W / 8, H / 8, 1);
               }
               VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
               vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
               OK(vkEndCommandBuffer(c));
               SUBMIT();
            }
            for (int i = 0; i < 2; i++) vkDestroyImageView(dev, view[i], NULL);
            destroy_image(dev, im, NULL);
            vkFreeMemory(dev, mem, NULL);
            if (!kind) { memcpy(want, out, bytes_out * 2); continue; }
            int wrong = 0, own = 0, distinct = 0;
            for (int i = 0; i < W * H; i++) {
               wrong += memcmp(out + i * 4, want + i * 4, 16) != 0;
               own += memcmp(out + (W * H + i) * 4, want + (W * H + i) * 4, 16) != 0;
               distinct += i && memcmp(want + i * 4, want + i * 4 - 4, 16) != 0;
            }
            printf("%-26s as %-18s %s %s, %d of %d texels wrong, %d in its own format (%d edges in the pattern)\n", fmt[a].name, fmt[v].name, what[kind], wrong || own ? "BAD" : "ok", wrong, W * H, own, distinct);
            bad += wrong || own;
         }
      }
      vkDestroyPipeline(dev, draw, NULL);
   }
   return bad != 0;
}

int main(int argc, char **argv) {
   void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW | RTLD_LOCAL) : NULL;
   if (!lib) DIE("usage: ubwc_probe <driver .so> (%s)", dlerror());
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
   FN(vkEnumeratePhysicalDevices); FN(vkCreateDevice); FN(vkGetPhysicalDeviceProperties);
   FN(vkCreateImage); FN(vkGetImageMemoryRequirements); FN(vkDestroyImage);
   create_image = vkCreateImage; requirements = vkGetImageMemoryRequirements; destroy_image = vkDestroyImage;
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
   printf("%s, driver version 0x%x\n", pp.deviceName, pp.driverVersion);
   if (argc > 5) return check(gipa, inst, pd, dev, argv + 2);
   for (int storage = 0; storage < 2; storage++) {
      VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | (storage ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
      printf("== rendered and sampled%s\n", storage ? ", storage" : "");
      for (int a = 0; a < N; a++) {
         long with = bytes(dev, usage, 1, &fmt[a].f), without = bytes(dev, usage, 0, &fmt[a].f);
         printf("%-26s alone %ld, any format %ld:", fmt[a].name, with, without);
         for (int b = 0; b < N; b++) {
            if (a == b || size[a] != size[b]) continue;
            VkFormat list[2] = {fmt[a].f, fmt[b].f};
            long s = bytes(dev, usage, 2, list);
            printf(" %s=%s", fmt[b].name, with == without ? "same" : s == with ? "yes" : s == without ? "no" : "?");
         }
         puts("");
      }
   }
   return 0;
}
