// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// What is recorded of each object of the game when it is created and deleted when it is destroyed.
#include "state.h"
#include <algorithm>

std::mutex mtx;
std::unordered_map<VkImage, Image> images;
std::unordered_map<VkImage, ZBuffer> zbufs;
std::unordered_map<VkImageView, View> views;
std::unordered_map<VkRenderPass, Pass> passes;
std::unordered_map<VkFramebuffer, Framebuffer> framebuffers;
std::unordered_map<VkSampler, SamplerInfo> samplers;
std::unordered_map<VkPipeline, Pipe> pipes;
std::unordered_map<VkDescriptorUpdateTemplate, Template> templates;
std::unordered_map<VkDescriptorSetLayout, SetLayout> layouts;
std::unordered_map<VkDescriptorSet, DescSet> dsets;
std::unordered_map<VkImage, bool> screens;
std::atomic<uint32_t> dead_pipes{0};
struct Exam { int q; uint64_t by_hand; };
static std::unordered_map<VkShaderModule, Exam> modules; // q: 1 = reads textures per pixel, 2 = discards pixels, 4 = uses the position of the pixel
static std::unordered_map<VkImage, std::pair<uint32_t, uint32_t>> image_extents;

using Padlock = std::lock_guard<std::mutex>;
constexpr VkStructureType NATIVE_BUFFER = (VkStructureType)1000010000;

template <class T> static const T *chained(const void *p, VkStructureType t) {
    for (auto *s = (const VkBaseInStructure *)p; s; s = s->pNext)
        if (s->sType == t) return (const T *)s;
    return nullptr;
}
// In the tests without Android there are no screen images: they are recognized by their width, which comes from the environment.
static bool is_screen(const VkImageCreateInfo *c) {
    static const int width = [] { const char *e = from_env("SCALER_SCREEN"); return e ? atoi(e) : 0; }();
    return chained<VkBaseInStructure>(c->pNext, NATIVE_BUFFER) || (width && (int)c->extent.width == width);
}

void reset_resources() {
    Padlock l(mtx);
    if (real.DestroySampler && device) {
        for (auto &x : samplers) {
            if (x.second.soft) real.DestroySampler(device, x.second.soft, nullptr);
        }
    }
    images.clear();
    zbufs.clear();
    views.clear();
    passes.clear();
    framebuffers.clear();
    samplers.clear();
    pipes.clear();
    templates.clear();
    layouts.clear();
    dsets.clear();
    screens.clear();
    modules.clear();
    image_extents.clear();
    dead_pipes.store(0, std::memory_order_relaxed);
}

// --- images, views and framebuffers ---
VkResult VKAPI_CALL CreateImage(VkDevice d, const VkImageCreateInfo *c, const VkAllocationCallbacks *a, VkImage *o) {
    VkResult r = real.CreateImage(d, c, a, o);
    if (r) return r;
    Padlock l(mtx);
    image_extents[*o] = {c->extent.width, c->extent.height};
    if (is_screen(c)) { screens[*o] = true; return r; }
    if (c->imageType == VK_IMAGE_TYPE_2D && (c->usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT))
        zbufs[*o] = {c->extent.width, c->extent.height, c->samples == VK_SAMPLE_COUNT_1_BIT && c->arrayLayers == 1 && c->mipLevels == 1 && (c->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0, 0, {}, c->format};
    // candidates: color, 2D, without layers, levels or samples. Below 400 nothing gets presented
    if (c->imageType != VK_IMAGE_TYPE_2D || c->extent.width < 400 || c->arrayLayers != 1 || c->mipLevels != 1 || c->samples != VK_SAMPLE_COUNT_1_BIT ||
        !(c->usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) return r;
    Image i{*c, {}};
    if (auto *f = chained<VkImageFormatListCreateInfo>(c->pNext, VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO)) i.formats.assign(f->pViewFormats, f->pViewFormats + f->viewFormatCount);
    i.ci.pNext = nullptr; i.ci.pQueueFamilyIndices = nullptr; i.ci.queueFamilyIndexCount = 0;
    images[*o] = std::move(i);
    return r;
}
void VKAPI_CALL DestroyImage(VkDevice d, VkImage i, const VkAllocationCallbacks *a) {
    { Padlock l(mtx); forget_outputs((uint64_t)i); forget_image(i); images.erase(i); zbufs.erase(i); screens.erase(i); image_extents.erase(i); }
    { Padlock l(mtx); scene_forget(i); }
    real.DestroyImage(d, i, a);
}
VkResult VKAPI_CALL CreateImageView(VkDevice d, const VkImageViewCreateInfo *c, const VkAllocationCallbacks *a, VkImageView *o) {
    VkResult r = real.CreateImageView(d, c, a, o);
    if (r) return r;
    auto *u = chained<VkImageViewUsageCreateInfo>(c->pNext, VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO);
    Padlock l(mtx);
    if (auto *m = lookup(images, c->image); m && c->format != m->ci.format && (!u || u->usage & VK_IMAGE_USAGE_SAMPLED_BIT)) m->other = true;
    uint32_t w = 0, h = 0;
    if (auto *e = lookup(image_extents, c->image)) { w = e->first; h = e->second; }
    views[*o] = {c->image, images.count(c->image) > 0, c->viewType, c->format, c->components, c->subresourceRange, u ? u->usage : 0, w, h};
    return r;
}
void VKAPI_CALL DestroyImageView(VkDevice d, VkImageView v, const VkAllocationCallbacks *a) {
    { Padlock l(mtx); forget_outputs((uint64_t)v); forget_view(v); views.erase(v); texturas_forget(v); }
    real.DestroyImageView(d, v, a);
}
VkResult VKAPI_CALL CreateFramebuffer(VkDevice d, const VkFramebufferCreateInfo *c, const VkAllocationCallbacks *a, VkFramebuffer *o) {
    VkResult r = real.CreateFramebuffer(d, c, a, o);
    if (r) return r;
    Padlock l(mtx);
    framebuffers.erase(*o);
    if ((c->flags & VK_FRAMEBUFFER_CREATE_IMAGELESS_BIT) || c->attachmentCount > MAX_ATTACHMENTS) return r;
    Framebuffer m{c->renderPass, c->width, c->height, c->layers, c->attachmentCount, {}, {}};
    for (uint32_t i = 0; i < m.n; i++) {
        m.view[i] = c->pAttachments[i];
        if (auto *v = lookup(views, m.view[i])) { m.image[i] = v->image; if (auto *x = lookup(images, v->image)) x->drawn = true; }
    }
    framebuffers[*o] = m;
    return r;
}
void VKAPI_CALL DestroyFramebuffer(VkDevice d, VkFramebuffer f, const VkAllocationCallbacks *a) {
    { Padlock l(mtx); forget_outputs((uint64_t)f); forget_framebuffer(f); framebuffers.erase(f); }
    real.DestroyFramebuffer(d, f, a);
}

// --- passes ---
static bool in_general(const VkAttachmentDescription &a) { return a.initialLayout == VK_IMAGE_LAYOUT_GENERAL && a.finalLayout == VK_IMAGE_LAYOUT_GENERAL; }
VkResult VKAPI_CALL CreateRenderPass(VkDevice d, const VkRenderPassCreateInfo *c, const VkAllocationCallbacks *a, VkRenderPass *o) {
    VkResult r = real.CreateRenderPass(d, c, a, o);
    if (r) return r;
    Pass p;
    p.n = c->attachmentCount;
    auto &s = c->pSubpasses[0];
    if (s.pDepthStencilAttachment && s.pDepthStencilAttachment->attachment != VK_ATTACHMENT_UNUSED) p.z = s.pDepthStencilAttachment->attachment;
    for (uint32_t i = 0; i < p.n; i++) {
        auto &x = c->pAttachments[i];
        bool z = (int)i == p.z;
        p.reloads &= x.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && x.storeOp == VK_ATTACHMENT_STORE_OP_STORE && in_general(x);
        if (z) p.reloads &= x.stencilLoadOp == VK_ATTACHMENT_LOAD_OP_LOAD && x.stencilStoreOp == VK_ATTACHMENT_STORE_OP_STORE;
    }
    p.reloads &= c->subpassCount == 1;
    p.simple = !c->pNext && !c->flags && c->subpassCount == 1 && (p.n == 1 || p.n == 2) && s.colorAttachmentCount == 1 && s.pColorAttachments[0].attachment == 0 &&
               s.pColorAttachments[0].layout == VK_IMAGE_LAYOUT_GENERAL && !s.inputAttachmentCount && !s.pResolveAttachments && (p.n == 2) == (p.z == 1) && in_general(c->pAttachments[0]) &&
               c->pAttachments[0].storeOp == VK_ATTACHMENT_STORE_OP_STORE && (p.n == 1 || in_general(c->pAttachments[1]));
    auto &u = c->pAttachments[0];
    p.deferrable = !c->pNext && !c->flags && c->subpassCount == 1 && p.n == 1 && p.z < 0 && s.colorAttachmentCount == 1 && s.pColorAttachments[0].attachment == 0 && s.pColorAttachments[0].layout == VK_IMAGE_LAYOUT_GENERAL &&
                  !s.inputAttachmentCount && !s.pResolveAttachments && u.storeOp == VK_ATTACHMENT_STORE_OP_STORE && u.finalLayout == VK_IMAGE_LAYOUT_GENERAL && u.samples == VK_SAMPLE_COUNT_1_BIT &&
                  (u.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD ? u.initialLayout == VK_IMAGE_LAYOUT_GENERAL : u.loadOp == VK_ATTACHMENT_LOAD_OP_DONT_CARE); // Eden opens the 1280 x 720 one without keeping what was there
    if (p.simple) {
        for (uint32_t i = 0; i < p.n; i++) p.attachment[i] = c->pAttachments[i];
        p.color = s.pColorAttachments[0];
        if (p.n == 2) p.depth = *s.pDepthStencilAttachment;
        p.dependencies.assign(c->pDependencies, c->pDependencies + c->dependencyCount);
    }
    Padlock l(mtx);
    forget_pass(*o);
    passes[*o] = std::move(p);
    return r;
}
VkResult VKAPI_CALL CreateRenderPass2(VkDevice d, const VkRenderPassCreateInfo2 *c, const VkAllocationCallbacks *a, VkRenderPass *o) {
    VkResult r = real.CreateRenderPass2(d, c, a, o);
    if (r) return r;
    Pass p; // Eden does not create them like this: just enough is recorded to leave it alone and give back whatever is needed before opening it
    p.n = c->attachmentCount; p.reloads = false;
    Padlock l(mtx);
    forget_pass(*o);
    passes[*o] = std::move(p);
    return r;
}

// --- shaders and pipelines ---
// Walks the SPIR-V: does it read textures per pixel or ask for their size? does it discard pixels? does it read gl_FragCoord.x or .y? for which ones does it choose the level by hand?
static Exam examine(const uint32_t *p, size_t n) {
    enum { DECORATE = 71, CONSTANT = 43, LOAD = 61, ACCESS_CHAIN = 65, IN_BOUNDS_ACCESS_CHAIN = 66, FETCH = 95, TYPE_IMAGE = 25, SIZE_LOD = 103, SIZE = 104, KILL = 252, TERMINATE = 4416, DEMOTE = 5380, VARIABLE = 59, SAMPLED_IMAGE = 86, IMAGE = 100, COPY = 83, EXPLICIT = 88, PROJ_DREF_EXPLICIT = 94, QUERY_LOD = 105, LEVEL = 2 };
    std::vector<uint32_t> count_; // which variables have already been read from
    const uint32_t cap = n > 4 && p[3] < (1u << 22) ? p[3] : 0; std::vector<uint32_t> from(cap), slot(cap, 63); uint64_t by_hand = cap ? 0 : ~0ull; // which variable each value comes from, and which binding it is on
    auto leaves = [&](uint32_t r, uint32_t x) { if (r < cap && x < cap) from[r] = from[x]; };
    int q = 0;
    uint32_t position = 0; // the variable gl_FragCoord
    std::unordered_map<uint32_t, uint32_t> constants;
    for (size_t i = 5; i < n;) {
        uint32_t op = p[i] & 0xffff, length = p[i] >> 16;
        if (!length || i + length > n) break;
        if (op == FETCH || op == SIZE_LOD || op == SIZE) q |= 1;
        else if (op == TYPE_IMAGE) q |= 8;
        else if (op == KILL || op == TERMINATE || op == DEMOTE) q |= 2;
        else if (op == DECORATE && length == 4 && p[i + 2] == 11 && p[i + 3] == 15) position = p[i + 1]; // BuiltIn FragCoord
        else if (op == CONSTANT && length == 4) constants[p[i + 2]] = p[i + 3];
        else if (position && op == LOAD && p[i + 3] == position) q |= 4;
        else if (position && (op == ACCESS_CHAIN || op == IN_BOUNDS_ACCESS_CHAIN) && length >= 5 && p[i + 3] == position) {
            auto *k = lookup(constants, p[i + 4]);
            if (!k || *k < 2) q |= 4; // the depth and the w do not change with the size
        }
        if ((op >= 87 && op <= 97 && op != FETCH) && length >= 5) { // reads: it repeats if it is the second of the same texture, if it looks at the neighbors or if it carries an offset
            const uint32_t v = p[i + 3] < cap ? from[p[i + 3]] : 0, k = op >= 96 ? 6 : op == 89 || op == 90 || op == 93 || op == 94 ? 6 : 5;
            if (!v || op >= 96 || std::find(count_.begin(), count_.end(), v) != count_.end() || (length > k && p[i + k] & 0x38)) q |= 16;
            count_.push_back(v);
        }
        if (op == VARIABLE && length >= 4 && p[i + 2] < cap) from[p[i + 2]] = p[i + 2];
        else if (op == DECORATE && length == 4 && p[i + 2] == 33 && p[i + 1] < cap) slot[p[i + 1]] = std::min(p[i + 3], 63u);
        else if ((op == LOAD || op == ACCESS_CHAIN || op == IN_BOUNDS_ACCESS_CHAIN || op == SAMPLED_IMAGE || op == IMAGE || op == COPY) && length >= 4) leaves(p[i + 2], p[i + 3]);
        else if ((op >= EXPLICIT && op <= PROJ_DREF_EXPLICIT && !(op & 1)) || op == QUERY_LOD) { // the even ones are those of explicit level; of them, the ones that give derivatives instead of a level do depend on the size
            const uint32_t k = op == 90 || op == 94 ? 6 : 5; // where whatever comes with the sample goes: the ones that compare carry one more value
            if (op == QUERY_LOD || (length > k && p[i + k] & LEVEL)) { const uint32_t v = length > 3 && p[i + 3] < cap ? from[p[i + 3]] : 0; by_hand |= v ? 1ull << slot[v] : ~0ull; }
        }
        i += length;
    }
    return {q, by_hand};
}
VkResult VKAPI_CALL CreateShaderModule(VkDevice d, const VkShaderModuleCreateInfo *c, const VkAllocationCallbacks *a, VkShaderModule *o) {
    VkResult r = real.CreateShaderModule(d, c, a, o);
    if (r) return r;
    const Exam q = examine(c->pCode, c->codeSize / 4); Copier k; const bool copy = copy_examine(c->pCode, c->codeSize / 4, k);
    Padlock l(mtx);
    modules[*o] = q; copy_module(*o, copy ? &k : nullptr);
    return r;
}
// what is unknown is taken as the worst case
static int from_module(VkShaderModule m) { auto *q = lookup(modules, m); return q ? q->q : 31; }

static Pipe describe(const VkGraphicsPipelineCreateInfo &c) {
    Pipe t;
    if (auto *z = c.pDepthStencilState) {
        bool depth_n = (z->depthTestEnable && (z->depthCompareOp != VK_COMPARE_OP_ALWAYS || z->depthWriteEnable)) || z->depthBoundsTestEnable;
        t.uses = (depth_n ? 1 : 0) | (z->stencilTestEnable ? 2 : 0);
        t.writes = (z->depthTestEnable && z->depthWriteEnable ? 1 : 0) | (z->stencilTestEnable ? 2 : 0); // with the test off nothing is written
        t.looks = ((z->depthTestEnable && z->depthCompareOp != VK_COMPARE_OP_ALWAYS) || z->depthBoundsTestEnable ? 1 : 0) |
                 (z->stencilTestEnable && (z->front.compareOp != VK_COMPARE_OP_ALWAYS || z->back.compareOp != VK_COMPARE_OP_ALWAYS) ? 2 : 0);
    } else t.uses = t.writes = t.looks = 0;
    if (c.pViewportState) for (auto *p = (const VkBaseInStructure *)c.pViewportState->pNext; p; p = p->pNext) if (p->sType == VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT) t.convention = ((const VkPipelineViewportDepthClipControlCreateInfoEXT *)p)->negativeOneToOne ? 1 : 2;
    if (auto *y = c.pDynamicState)
        for (uint32_t i = 0; i < y->dynamicStateCount; i++) switch (y->pDynamicStates[i]) {
            case VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE: case VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE: case VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE:
            case VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE: case VK_DYNAMIC_STATE_DEPTH_COMPARE_OP: t.uses = t.writes = t.looks = 3; break;
            case VK_DYNAMIC_STATE_STENCIL_OP: t.looks = 3; break; // the comparison goes there too
            default: break;
        }
    t.covers = true;
    if (auto *b = c.pColorBlendState)
        if (b->attachmentCount) t.covers = !b->pAttachments[0].blendEnable && b->pAttachments[0].colorWriteMask == 15 && !b->logicOpEnable;
    t.reads_pixel = t.repeats = t.coords = t.textures = false; t.by_hand = 0;
    for (uint32_t i = 0; i < c.stageCount; i++) {
        int q = from_module(c.pStages[i].module);
        if (auto *e = lookup(modules, c.pStages[i].module)) t.by_hand |= e->by_hand; else t.by_hand = ~0ull;
        t.reads_pixel |= q & 1; t.repeats |= (q & 16) != 0;
        t.textures |= (q & 8) != 0;
        if (c.pStages[i].stage != VK_SHADER_STAGE_FRAGMENT_BIT) continue;
        if (q & 2) t.covers = false;
        t.coords = q & 4;
    }
    return t;
}
VkResult VKAPI_CALL CreateGraphicsPipelines(VkDevice d, VkPipelineCache k, uint32_t n, const VkGraphicsPipelineCreateInfo *c, const VkAllocationCallbacks *a, VkPipeline *o) {
    VkResult r = real.CreateGraphicsPipelines(d, k, n, c, a, o);
    Padlock l(mtx);
    for (uint32_t i = 0; i < n; i++) if (o[i]) pipes[o[i]] = describe(c[i]), pipe_born(o[i], true), copy_pipe(o[i], c[i]);
    return r;
}
VkResult VKAPI_CALL CreateComputePipelines(VkDevice d, VkPipelineCache k, uint32_t n, const VkComputePipelineCreateInfo *c, const VkAllocationCallbacks *a, VkPipeline *o) {
    VkResult r = real.CreateComputePipelines(d, k, n, c, a, o);
    Padlock l(mtx);
    for (uint32_t i = 0; i < n; i++) if (o[i]) { Pipe t; t.uses = t.writes = t.looks = 0; t.reads_pixel = from_module(c[i].stage.module) & 1; pipes[o[i]] = t; pipe_born(o[i], true); }
    return r;
}

void VKAPI_CALL DestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) {
    if (p) { Padlock l(mtx); forget_outputs((uint64_t)p); copy_forget_pipe(p); if (pipes.erase(p)) pipe_born(p, false), dead_pipes++; }
    real.DestroyPipeline(d, p, a);
}
void VKAPI_CALL DestroyRenderPass(VkDevice d, VkRenderPass p, const VkAllocationCallbacks *a) {
    if (p) { Padlock l(mtx); forget_outputs((uint64_t)p); }
    real.DestroyRenderPass(d, p, a);
}

// --- samplers ---
// Some games copy the scene into the final image with nearest neighbor: at its size it is exact, but in the twin it would repeat pixels.
VkResult VKAPI_CALL CreateSampler(VkDevice d, const VkSamplerCreateInfo *c, const VkAllocationCallbacks *a, VkSampler *o) {
    VkResult r = real.CreateSampler(d, c, a, o);
    if (!r) texturas_sampler(*o, *c, a);
    if (r || (c->magFilter != VK_FILTER_NEAREST && c->minFilter != VK_FILTER_NEAREST) || c->compareEnable || c->unnormalizedCoordinates) return r;
    for (auto *p = (const VkBaseInStructure *)c->pNext; p; p = p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO && ((const VkSamplerReductionModeCreateInfo *)p)->reductionMode != VK_SAMPLER_REDUCTION_MODE_WEIGHTED_AVERAGE) return r;
    VkSamplerCreateInfo s = *c;
    s.magFilter = s.minFilter = VK_FILTER_LINEAR;
    VkSampler soft;
    if (real.CreateSampler(d, &s, a, &soft)) return r;
    Padlock l(mtx);
    samplers[*o] = {soft};
    return r;
}
void VKAPI_CALL DestroySampler(VkDevice d, VkSampler s, const VkAllocationCallbacks *a) {
    if (s) {
        Padlock l(mtx);
        forget_outputs((uint64_t)s);
        texturas_forget(s, a);
        if (auto i = samplers.find(s); i != samplers.end()) { real.DestroySampler(d, i->second.soft, a); samplers.erase(i); }
    }
    real.DestroySampler(d, s, a);
}

// --- descriptors: only the ones that are images matter ---
static bool is_image(VkDescriptorType t) { return t == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || t == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || t == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; }
static size_t bytes_of(VkDescriptorType t) {
    switch (t) {
    case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER: case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER: return sizeof(VkBufferView);
    default: return sizeof(VkDescriptorImageInfo); // same as VkDescriptorBufferInfo: 24
    }
}
VkResult VKAPI_CALL CreateDescriptorSetLayout(VkDevice d, const VkDescriptorSetLayoutCreateInfo *c, const VkAllocationCallbacks *a, VkDescriptorSetLayout *o) {
    VkResult r = real.CreateDescriptorSetLayout(d, c, a, o);
    if (r) return r;
    SetLayout k;
    k.copyable = !c->flags && !c->pNext;
    for (uint32_t i = 0; i < c->bindingCount; i++) if (c->pBindings[i].descriptorCount) k.slots.push_back({c->pBindings[i].binding, c->pBindings[i].descriptorType, c->pBindings[i].descriptorCount, c->pBindings[i].stageFlags});
    Padlock l(mtx);
    layouts[*o] = std::move(k);
    return r;
}
VkResult VKAPI_CALL CreateDescriptorUpdateTemplate(VkDevice d, const VkDescriptorUpdateTemplateCreateInfo *c, const VkAllocationCallbacks *a, VkDescriptorUpdateTemplate *o) {
    VkResult r = real.CreateDescriptorUpdateTemplate(d, c, a, o);
    if (r) return r;
    Template p;
    p.point = c->pipelineBindPoint;
    SetLayout layout;
    { Padlock l(mtx); if (auto *k = lookup(layouts, c->descriptorSetLayout)) layout = *k; } // Eden also gives it when it pushes the descriptors
    for (uint32_t i = 0; i < c->descriptorUpdateEntryCount; i++) {
        auto &e = c->pDescriptorUpdateEntries[i];
        if (!e.descriptorCount) continue;
        p.bytes = std::max(p.bytes, e.offset + (e.descriptorCount - 1) * e.stride + bytes_of(e.descriptorType));
        if (is_image(e.descriptorType)) p.images.push_back({e.dstBinding, e.dstArrayElement, e.descriptorCount, e.descriptorType, e.offset, e.stride});
        else if (e.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
            VkShaderStageFlags s = VK_SHADER_STAGE_ALL;
            for (auto &x : layout.slots) if (x.slot == e.dstBinding) s = x.stages;
            p.blocks.push_back({e.dstBinding, e.dstArrayElement, e.descriptorCount, e.descriptorType, e.offset, e.stride, s});
            if (s & VK_SHADER_STAGE_VERTEX_BIT) for (uint32_t j = 0; j < e.descriptorCount && p.vertices < 24; j++) p.vertex[p.vertices++] = {(uint32_t)(e.offset + j * e.stride), e.dstBinding + j};
        }
    }
    Padlock l(mtx);
    camera_template(*o, p); texturas_template(*o, p);
    templates[*o] = std::move(p);
    return r;
}
VkResult VKAPI_CALL AllocateDescriptorSets(VkDevice d, const VkDescriptorSetAllocateInfo *a, VkDescriptorSet *o) {
    VkResult r = real.AllocateDescriptorSets(d, a, o);
    if (r) return r;
    Padlock l(mtx);
    for (uint32_t i = 0; i < a->descriptorSetCount; i++) dsets[o[i]] = {a->pSetLayouts[i], {}};
    return r;
}
static void set(DescSet &c, uint32_t slot, uint32_t element, VkDescriptorType t, const VkDescriptorImageInfo &i) {
    if (on_trial.load(std::memory_order_relaxed) || pending_n.load(std::memory_order_relaxed)) if (View *v = lookup(views, i.imageView)) veto_output(v->image);
    for (auto &x : c.images) if (x.slot == slot && x.element == element) { x.type = t; x.info = i; return; }
    c.images.push_back({slot, element, t, i});
}
void VKAPI_CALL UpdateDescriptorSets(VkDevice d, uint32_t n, const VkWriteDescriptorSet *w, uint32_t m, const VkCopyDescriptorSet *k) {
    {
        Padlock l(mtx);
        for (uint32_t i = 0; i < n; i++) if (is_image(w[i].descriptorType))
            if (auto *c = lookup(dsets, w[i].dstSet)) for (uint32_t j = 0; j < w[i].descriptorCount; j++) set(*c, w[i].dstBinding, w[i].dstArrayElement + j, w[i].descriptorType, w[i].pImageInfo[j]);
        for (uint32_t i = 0; i < m; i++) {
            auto *o = lookup(dsets, k[i].srcSet), *q = lookup(dsets, k[i].dstSet);
            if (!o || !q) continue;
            auto copy = o->images; // source and destination may be the same
            for (auto &x : copy) if (x.slot == k[i].srcBinding && x.element >= k[i].srcArrayElement && x.element < k[i].srcArrayElement + k[i].descriptorCount)
                set(*q, k[i].dstBinding, k[i].dstArrayElement + x.element - k[i].srcArrayElement, x.type, x.info);
        }
    }
    real.UpdateDescriptorSets(d, n, w, m, k);
}
void VKAPI_CALL UpdateDescriptorSetWithTemplate(VkDevice d, VkDescriptorSet s, VkDescriptorUpdateTemplate t, const void *data) {
    struct Later { VkDescriptorSet s; VkDescriptorUpdateTemplate t; const void *d; ~Later() { if (camera_running()) camera_fill(s, t, d); } } later{s, t, data}; // once the driver has read them
    {
        Padlock l(mtx);
        auto *p = lookup(templates, t);
        auto *c = p && !p->images.empty() ? lookup(dsets, s) : nullptr;
        if (c) for (auto &e : p->images) for (uint32_t j = 0; j < e.n; j++)
            set(*c, e.slot, e.element + j, e.type, *(const VkDescriptorImageInfo *)((const uint8_t *)data + e.start + j * e.step));
    }
    if (cfg.textures && open_list) data = texturas_review(*open_list, t, data, false).data;
    real.UpdateDescriptorSetWithTemplate(d, s, t, data);
}
