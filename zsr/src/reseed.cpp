// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Piece 7, reseed. When something needs the small one, the twin is given back to it reduced; on the way up again, everything used to be upscaled, and what was already crisp was lost.
// When it is given back, a copy of how the small one was left is stored (the receipt). On the way up again, a compute shader compares the small one with the receipt, pixel by pixel:
// where the game has not touched anything, the twin keeps its own; where it has, it is smoothly upscaled, as in a normal seeding.
// Comparing has a cost, and if the game has painted the whole image again it saves nothing: then it is seeded as usual.
#include "state.h"
#include <cmath>
#include <map>

constexpr VkImageLayout GENERAL = VK_IMAGE_LAYOUT_GENERAL;

static const uint32_t CODE[] = {
#include "shaders/reseed.inc"
};
static struct { VkDescriptorSetLayout layout{}; VkPipelineLayout playout{}; VkPipeline pipe[2]{}; VkSampler soft{}; bool impossible = false; } workshop;

// The scratch image where the result is written, one per size and format: it only holds something while a reseed lasts.
struct Scratch { VkImage image{}; VkDeviceMemory memory{}; VkImageView view{}; bool list = false; };
static std::map<std::tuple<VkFormat, uint32_t, uint32_t>, Scratch> scratches;

void reset_reseed() {
    if (device) {
        for (auto &kv : scratches) {
            Scratch &o = kv.second;
            if (o.view && real.DestroyImageView) real.DestroyImageView(device, o.view, nullptr);
            if (o.image && real.DestroyImage) real.DestroyImage(device, o.image, nullptr);
            if (o.memory) release_memory(o.memory);
        }
        for (VkPipeline p : workshop.pipe) if (p && real.DestroyPipeline) real.DestroyPipeline(device, p, nullptr);
        if (workshop.soft && real.DestroySampler) real.DestroySampler(device, workshop.soft, nullptr);
        if (workshop.playout && real.DestroyPipelineLayout) real.DestroyPipelineLayout(device, workshop.playout, nullptr);
        if (workshop.layout && real.DestroyDescriptorSetLayout) real.DestroyDescriptorSetLayout(device, workshop.layout, nullptr);
    }
    scratches.clear();
    workshop = {};
}

static bool prepare_workshop() {
    if (workshop.pipe[1]) return true;
    if (workshop.impossible) return false;
    workshop.impossible = true;
    VkDescriptorSetLayoutBinding b[4];
    for (uint32_t i = 0; i < 4; i++) b[i] = {i, i < 3 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 4, b};
    if (real.CreateDescriptorSetLayout(device, &c, nullptr, &workshop.layout)) return false;
    VkPipelineLayoutCreateInfo l{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &workshop.layout, 0, nullptr};
    if (real.CreatePipelineLayout(device, &l, nullptr, &workshop.playout)) return false;
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, nullptr, 0, VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    if (real.CreateSampler(device, &s, nullptr, &workshop.soft)) return false;
    VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, sizeof CODE, CODE};
    VkShaderModule x;
    if (real.CreateShaderModule(device, &m, nullptr, &x)) return false;
    const VkBool32 soft[2] = {VK_FALSE, VK_TRUE};
    const VkSpecializationMapEntry e{0, 0, sizeof(VkBool32)};
    VkSpecializationInfo k[2];
    VkComputePipelineCreateInfo p[2];
    for (int i = 0; i < 2; i++) {
        k[i] = {1, &e, sizeof(VkBool32), soft + i};
        p[i] = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, x, "main", k + i}, workshop.playout, VK_NULL_HANDLE, -1};
    }
    bool bad = real.CreateComputePipelines(device, VK_NULL_HANDLE, 2, p, nullptr, workshop.pipe);
    real.DestroyShaderModule(device, x, nullptr);
    if (bad) { workshop.pipe[1] = VK_NULL_HANDLE; return false; }
    workshop.impossible = false;
    return true;
}
static VkImageView looks(VkImage i, VkFormat f, VkImageUsageFlags u) {
    VkImageViewUsageCreateInfo usage{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, u};
    VkImageViewCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &usage, 0, i, VK_IMAGE_VIEW_TYPE_2D, f, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView v;
    return real.CreateImageView(device, &c, nullptr, &v) ? VK_NULL_HANDLE : v;
}
static Scratch *scratch_of(VkFormat f, uint32_t w, uint32_t h) {
    Scratch &o = scratches[{f, w, h}];
    if (o.view || o.image) return o.view ? &o : nullptr;
    VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, f, {w, h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkDeviceSize bytes = 0;
    if (!create_image(c, o.image, o.memory, &bytes)) return nullptr;
    o.view = looks(o.image, f, VK_IMAGE_USAGE_STORAGE_BIT);
    stats.MB_own += lround(bytes / 1e6);
    LOG("scratch of %ux%u, format %d, %.1f MB", w, h, f, bytes / 1e6);
    return o.view ? &o : nullptr;
}
// The formats we know how to write with a compute shader. Not the sRGB ones: those are seeded as usual.
static bool format_valid(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_A8B8G8R8_UNORM_PACK32: case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_B10G11R11_UFLOAT_PACK32: case VK_FORMAT_R16G16B16A16_SFLOAT: return true;
    default: return false;
    }
}
void forget_receipt(Receipt &r) {
    if (r.pool) real.DestroyDescriptorPool(device, r.pool, nullptr);
    for (VkImageView v : {r.small, r.copy, r.big}) if (v) real.DestroyImageView(device, v, nullptr);
    if (r.image) { real.DestroyImage(device, r.image, nullptr); release_memory(r.memory); stats.MB_own -= r.MB; }
    r = Receipt();
}
static bool prepare_receipt(Twin &g) {
    Receipt &r = g.big.receipt;
    if (r.dset) return true;
    if (r.impossible) return false;
    Image *m = lookup(images, g.image);
    VkFormat f = m ? m->ci.format : VK_FORMAT_UNDEFINED;
    bool does = format_valid(f) && m->ci.usage & VK_IMAGE_USAGE_SAMPLED_BIT && prepare_workshop();
    VkDeviceSize bytes = 0;
    if (does) {
        VkImageCreateInfo c = m->ci;
        c.pNext = nullptr; c.flags = 0; c.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; c.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        does = create_image(c, r.image, r.memory, &bytes);
    }
    if (does) {
        r.MB = lround(bytes / 1e6); stats.MB_own += r.MB;
        r.small = looks(g.image, f, VK_IMAGE_USAGE_SAMPLED_BIT); r.copy = looks(r.image, f, VK_IMAGE_USAGE_SAMPLED_BIT); r.big = looks(g.big.image, f, VK_IMAGE_USAGE_SAMPLED_BIT);
        VkDescriptorPoolSize t[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1}};
        VkDescriptorPoolCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 2, t};
        does = r.small && r.copy && r.big && !real.CreateDescriptorPool(device, &c, nullptr, &r.pool);
        VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, r.pool, 1, &workshop.layout};
        does = does && !real.AllocateDescriptorSets(device, &a, &r.dset);
    }
    if (!does) { forget_receipt(r); r.impossible = true; LOG("no receipt for the image of %ux%u: reseeding by repeating pixels", g.w, g.h); return false; }
    VkDescriptorImageInfo i[3] = {{workshop.soft, r.small, VK_IMAGE_LAYOUT_GENERAL}, {workshop.soft, r.copy, VK_IMAGE_LAYOUT_GENERAL}, {workshop.soft, r.big, VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet w[3];
    for (uint32_t k = 0; k < 3; k++) w[k] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, r.dset, k, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, i + k, nullptr, nullptr};
    real.UpdateDescriptorSets(device, 3, w, 0, nullptr);
    LOG("receipt of %ux%u, format %d, %.1f MB", g.w, g.h, m->ci.format, bytes / 1e6);
    return true;
}
// The small one has just received the reduced twin, and there is already a barrier in place.
void store_receipt(List &l, Twin &g) {
    Receipt &r = g.big.receipt;
    r.valid = false;
    if (!cfg.reseed || !prepare_receipt(g)) return;
    if (!r.list) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, r.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        real.CmdPipelineBarrier(l.c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        r.list = true;
    }
    VkImageCopy q{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {g.w, g.h, 1}};
    real.CmdCopyImage(l.c, g.image, VK_IMAGE_LAYOUT_GENERAL, r.image, VK_IMAGE_LAYOUT_GENERAL, 1, &q);
    barrier(l.c);
    r.valid = true;
}
// Outside a pass. False if there is no valid receipt: it has to be seeded as usual.
bool reseed(List &l, Twin &g, bool soft) {
    Receipt &r = g.big.receipt;
    if (!cfg.reseed || !r.valid) return false;
    Big &t = g.big;
    Scratch *q = scratch_of(lookup(images, g.image)->ci.format, t.w, t.h);
    if (!q) return false;
    if (!r.with_scratch) {
        VkDescriptorImageInfo i{VK_NULL_HANDLE, q->view, GENERAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, r.dset, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &i, nullptr, nullptr};
        real.UpdateDescriptorSets(device, 1, &w, 0, nullptr);
        r.with_scratch = true;
    }
    if (!q->list) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, q->image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        real.CmdPipelineBarrier(l.c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        q->list = true;
    }
    if (l.conditional.active) real.CmdEndConditionalRenderingEXT(l.c);
    barrier(l.c);
    real.CmdBindPipeline(l.c, VK_PIPELINE_BIND_POINT_COMPUTE, workshop.pipe[soft]);
    real.CmdBindDescriptorSets(l.c, VK_PIPELINE_BIND_POINT_COMPUTE, workshop.playout, 0, 1, &r.dset, 0, nullptr);
    real.CmdDispatch(l.c, (t.w + 7) / 8, (t.h + 7) / 8, 1);
    barrier(l.c);
    VkImageCopy z{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {t.w, t.h, 1}};
    real.CmdCopyImage(l.c, q->image, GENERAL, t.image, GENERAL, 1, &z);
    barrier(l.c);
    if (l.compute_pipe) real.CmdBindPipeline(l.c, VK_PIPELINE_BIND_POINT_COMPUTE, l.compute_pipe); // Eden binds the compute sets in every command
    if (l.conditional.active) real.CmdBeginConditionalRenderingEXT(l.c, &l.conditional.info);
    stats.reseeds++;
    return true;
}
