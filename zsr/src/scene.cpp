// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 2, pieces 4 (split view, scaler_scene) and 5 (one touch).
// When the scene ends and passes to the final image, a pass of ours is drawn: it takes the previous frame to where everything is now, with the camera's bridge and the game's depth, and stores the current one, upscaled and without jitter, for the next.
// The split view shows the previous one, already moved, on the left half and the current one on the right, and counts what does not match. It is a test: it checks the bridge on the console. The place is the same one the history of day 3 uses.
// If any piece of data is missing, the scene is upscaled as on day 1. Nothing is decided by looking at pixels.
//
// The scene enters the twin by two paths, and both go through here:
//   - the game draws it full screen in a final image already at full size: the image it reads is swapped for ours;
//   - the final image started small and now goes up: instead of upscaling it (seeding), our pass is drawn on top.
// The pass goes in a secondary command list: that way, in Turnip, the state set by the game is not touched.
#include "state.h"
#include <cmath>
#include <map>

constexpr VkImageLayout GENERAL = VK_IMAGE_LAYOUT_GENERAL;
static const uint32_t VERTEX[] =
#include "shaders/scene_vert.inc"
;
// Day 3 (scaler_scene=2): the history, and the prepass that judges how much it is worth
static const uint32_t H_VERTEX[] =
#include "shaders/history_vert.inc"
;
static const uint32_t H_PIXEL[] =
#include "shaders/history_frag.inc"
;
static const uint32_t P_PIXEL[] =
#include "shaders/prepass_frag.inc"
;
// Day 4 (scaler_zones and scaler_light): how much each zone of 24 x 24 pixels fails, and how much its light has changed
static const uint32_t Z_PIXEL[] =
#include "shaders/zones_frag.inc"
;
static const uint32_t S_PIXEL[] =
#include "shaders/own_frag.inc"
;
constexpr int TURNS = 32; constexpr VkDeviceSize STEP = 64; // sixteen counters for each turn
struct Push { float pu[16], t[4], d[4], j[4], m[4]; };

static struct {
    bool list = false, impossible = false;
    VkDescriptorSetLayout layout{}; VkPipelineLayout playout{}; VkSampler soft{}, point{}; VkShaderModule v{}, hv{}, hp{}, pp{}, zp{}, sp{};
    VkCommandPool cmd_pool{}; VkDescriptorPool dsets_pool{};
    VkCommandBuffer c[2 * TURNS]{}; VkDescriptorSet s[4 * TURNS]{}; // the second half, for the prepass
    long usage[TURNS]{}; int turn = 0;
    VkBuffer counts{}; VkDeviceMemory counts_mem{}; const uint32_t *n_reads = nullptr;
    VkQueryPool timestamps{}; int measurement[TURNS]{}; // the timer: for each turn, the time at the start and at the end, and what kind of pass it was
    std::map<std::pair<VkFormat, int>, VkPipeline> pipes; // the key: how + 8 if two spots + 16 if a single image + 32 if it reads ahead + 64 if it counts; from 256 on, those of day 3
    std::map<std::pair<VkImage, VkFormat>, VkImageView> views; // of the game's images and of their twins
} desk;
struct Canvas { // one for each size and format of the scene
    uint32_t w, h, W, H; VkFormat f;
    VkFormat fg;                       // which format it is stored in: the scene's or, with a curve, the same one in sRGB
    bool single;                          // the stored one is the one the game reads
    Big pair[2];                     // with a single image, the two stored ones are like the game's, so that its views are valid
    VkImage store[2]{}; VkDeviceMemory memory[2]{}; VkImageView view[2]{}; // the stored image and the one being stored
    VkImage zone_map[2]{}; VkDeviceMemory map_mem[2]{}; VkImageView vm[2]{}; VkFormat fm{}; long of_chunk = -1; int map_set = 0; bool fresh_map = true; // day 4: the score of the zones for this frame and for the previous one; and which chunk the last ones belong to
    VkImage lights{}; VkDeviceMemory lights_mem{}; VkImageView vl{}; // and how much the light has changed in each one, only for this frame
    VkBuffer blocks{}; VkDeviceMemory blocks_mem{}; long MB = 0; // MB: what all of it takes. Blocks: the ones the prepass records for the zones, and behind them the list of those that ask for light and what each one remembers of the four previous frames
    VkImage prepass{}; VkDeviceMemory own_{}; VkImageView sees{}; // day 3: the scene already compressed, and how much the history is worth at each sample
    int which = 0; long n = -1, photo = LONG_MIN / 2; // which one is the last, which chunk it belongs to and when it was made
    bool impossible = false, set_on = false; long no_map = 0; // no_map: there was no memory for the zones; it is not requested again until that frame
};
static std::vector<Canvas *> canvases; static Canvas *last_ = nullptr; static long made = -1;
struct Borrowed { VkImage i{}; VkDeviceMemory m{}; VkImageView v{}; VkFormat f{}; uint32_t w = 0, h = 0; }; static Borrowed borrows[2]; // the game's blend, just as it left it
struct Owed { VkImage leaves{}; int from = 0; }; static Owed owes[8]; static int n_owes = 0; // which images it has to be given back to before it blends again
static double timer_so_far[4]{}, timer_steps[4]{};
static long merge_usage[TURNS]{}; static int merge_turn = 0; static int merge_di = 0;
static struct { float x, y; long usage; } spot_hist[10]{}; static int spot_n = 0; static long spot_mute = 0;
static long spot_one = -9999; static int spot_so_far = 0;
static long pass_n_of = 0; static uint32_t pass_said = 0; static int not_entering_times = 0;

void reset_scene() {
    if (device) {
        auto drop = [](VkImage &im, VkDeviceMemory &m, VkImageView &v) {
            if (v && real.DestroyImageView) real.DestroyImageView(device, v, nullptr);
            if (im && real.DestroyImage) real.DestroyImage(device, im, nullptr);
            if (m) release_memory(m);
            im = VK_NULL_HANDLE; m = VK_NULL_HANDLE; v = VK_NULL_HANDLE;
        };
        for (Canvas *zp : canvases) {
            Canvas &z = *zp;
            for (int k = 0; k < 2; k++) {
                if (z.single) {
                    if (z.view[k] && real.DestroyImageView) real.DestroyImageView(device, z.view[k], nullptr);
                    release(z.pair[k]);
                } else {
                    drop(z.store[k], z.memory[k], z.view[k]);
                }
                drop(z.zone_map[k], z.map_mem[k], z.vm[k]);
            }
            drop(z.lights, z.lights_mem, z.vl);
            drop(z.prepass, z.own_, z.sees);
            if (z.blocks && real.DestroyBuffer) real.DestroyBuffer(device, z.blocks, nullptr);
            if (z.blocks_mem) release_memory(z.blocks_mem);
            delete zp;
        }
        for (auto &b : borrows) drop(b.i, b.m, b.v);
        for (auto &kv : desk.views) if (kv.second && real.DestroyImageView) real.DestroyImageView(device, kv.second, nullptr);
        for (auto &kv : desk.pipes) if (kv.second && real.DestroyPipeline) real.DestroyPipeline(device, kv.second, nullptr);
        for (VkShaderModule sm : {desk.v, desk.hv, desk.hp, desk.pp, desk.zp, desk.sp}) {
            if (sm && real.DestroyShaderModule) real.DestroyShaderModule(device, sm, nullptr);
        }
        if (desk.timestamps && real.DestroyQueryPool) real.DestroyQueryPool(device, desk.timestamps, nullptr);
        if (desk.counts && real.DestroyBuffer) real.DestroyBuffer(device, desk.counts, nullptr);
        if (desk.counts_mem) release_memory(desk.counts_mem);
        if (desk.dsets_pool && real.DestroyDescriptorPool) real.DestroyDescriptorPool(device, desk.dsets_pool, nullptr);
        if (desk.cmd_pool && real.DestroyCommandPool) real.DestroyCommandPool(device, desk.cmd_pool, nullptr);
        if (desk.soft && real.DestroySampler) real.DestroySampler(device, desk.soft, nullptr);
        if (desk.point && real.DestroySampler) real.DestroySampler(device, desk.point, nullptr);
        if (desk.playout && real.DestroyPipelineLayout) real.DestroyPipelineLayout(device, desk.playout, nullptr);
        if (desk.layout && real.DestroyDescriptorSetLayout) real.DestroyDescriptorSetLayout(device, desk.layout, nullptr);
    } else {
        for (Canvas *zp : canvases) delete zp;
    }
    canvases.clear();
    last_ = nullptr;
    made = -1;
    borrows[0] = Borrowed{}; borrows[1] = Borrowed{};
    n_owes = 0;
    desk = {};
    std::fill(std::begin(timer_so_far), std::end(timer_so_far), 0.0);
    std::fill(std::begin(timer_steps), std::end(timer_steps), 0.0);
    std::fill(std::begin(merge_usage), std::end(merge_usage), 0L);
    merge_turn = 0; merge_di = 0;
    for (auto &sh : spot_hist) sh = {};
    spot_n = 0; spot_mute = 0; spot_one = -9999; spot_so_far = 0;
    pass_n_of = 0; pass_said = 0; not_entering_times = 0;
}

long scene_stored() { return cfg.scene && last_ && last_->photo + 8 >= frame ? last_->n : -1; }
// What is done with the scene: 0, upscale it; 1, filter it; 2, join the frames. If the game already moves its lens ours cannot be moved, and joining identical frames gives no new detail: it costs and gains nothing (on the PC, the same when still and somewhat worse in motion)
int scene_mode() { return camera_foreign() ? 0 : cfg.scene; }
bool scene_quarters() { return last_ && last_->w && last_->W * 3 == last_->w * 4 && last_->H * 3 == last_->h * 4; }
int scene_side() { return last_ && last_->w && last_->W * 2 >= last_->w * 5 ? 3 : 2; }
bool scene_alive() { return cfg.scene && last_ && last_->photo + 2 >= frame; }

static bool prepare_desk() {
    if (desk.list) return true;
    if (desk.impossible) return false;
    desk.impossible = true;
    VkDescriptorSetLayoutBinding b[8];
    for (uint32_t i = 0; i < 8; i++) b[i] = {i, i != 3 && i != 6 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, (VkShaderStageFlags)(i == 6 ? VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
    VkDescriptorSetLayoutCreateInfo c{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 8, b};
    VkPushConstantRange k{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo l{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &desk.layout, 1, &k};
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, nullptr, 0, VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE}, q = s;
    q.magFilter = q.minFilter = VK_FILTER_NEAREST;
    VkShaderModuleCreateInfo v{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, sizeof VERTEX, VERTEX};
    if (real.CreateDescriptorSetLayout(device, &c, nullptr, &desk.layout) || real.CreatePipelineLayout(device, &l, nullptr, &desk.playout) || real.CreateSampler(device, &s, nullptr, &desk.soft) || real.CreateSampler(device, &q, nullptr, &desk.point) ||
        real.CreateShaderModule(device, &v, nullptr, &desk.v)) return false;
    { auto set = [&](const uint32_t *x, size_t t, VkShaderModule *m) { VkShaderModuleCreateInfo ki{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, t, x}; return real.CreateShaderModule(device, &ki, nullptr, m) == VK_SUCCESS; }; if (!set(H_VERTEX, sizeof H_VERTEX, &desk.hv) || !set(H_PIXEL, sizeof H_PIXEL, &desk.hp) || !set(P_PIXEL, sizeof P_PIXEL, &desk.pp) || !set(Z_PIXEL, sizeof Z_PIXEL, &desk.zp) || !set(S_PIXEL, sizeof S_PIXEL, &desk.sp)) return false; }
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
    if (real.CreateCommandPool(device, &cp, nullptr, &desk.cmd_pool)) return false;
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, desk.cmd_pool, VK_COMMAND_BUFFER_LEVEL_SECONDARY, 2 * TURNS};
    VkDescriptorPoolSize t[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 24 * TURNS}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 8 * TURNS}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 4 * TURNS, 2, t};
    if (real.AllocateCommandBuffers(device, &ca, desk.c) || real.CreateDescriptorPool(device, &dp, nullptr, &desk.dsets_pool)) return false;
    std::vector<VkDescriptorSetLayout> layouts_(4 * TURNS, desk.layout);
    VkDescriptorSetAllocateInfo gives{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, desk.dsets_pool, 4 * TURNS, layouts_.data()};
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, TURNS * STEP, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr}; VkMemoryRequirements r; void *d;
    if (real.AllocateDescriptorSets(device, &gives, desk.s) || real.CreateBuffer(device, &bi, nullptr, &desk.counts)) return false;
    real.GetBufferMemoryRequirements(device, desk.counts, &r);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
    if (need(&ai, &desk.counts_mem) || real.BindBufferMemory(device, desk.counts, desk.counts_mem, 0) || real.MapMemory(device, desk.counts_mem, 0, VK_WHOLE_SIZE, 0, &d)) return false;
    memset(d, 0, TURNS * STEP); desk.n_reads = (const uint32_t *)d;
    std::fill(desk.usage, desk.usage + TURNS, LONG_MIN / 2); std::fill(desk.measurement, desk.measurement + TURNS, -1);
    VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, TURNS * 5, 0}; if (real.CreateQueryPool(device, &qp, nullptr, &desk.timestamps)) desk.timestamps = VK_NULL_HANDLE;
    desk.list = true; desk.impossible = false;
    return true;
}
static VkPipeline build(VkShaderModule v, VkShaderModule p, VkFormat f, int n, const int *value, uint32_t how_many, VkFormat f2 = VK_FORMAT_UNDEFINED) { // a full-screen triangle, with its constants
    VkSpecializationMapEntry e[28]; for (uint32_t i = 0; i < how_many; i++) e[i] = {i, 4 * i, 4}; const VkSpecializationInfo k{how_many, e, 4 * how_many, value}; VkPipeline o = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo s[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, v, "main", &k}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, p, "main", &k}};
    VkPipelineVertexInputStateCreateInfo seen_{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, nullptr, 0, VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState a[2]{}; a[0].colorWriteMask = a[1].colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0, VK_FALSE, VK_LOGIC_OP_COPY, (uint32_t)n, a, {}};
    const VkDynamicState d[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR}; VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, d};
    const VkFormat fs[2] = {f, f2 ? f2 : f}; VkPipelineRenderingCreateInfo r{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, (uint32_t)n, fs, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED};
    VkGraphicsPipelineCreateInfo c{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &r, 0, 2, s, &seen_, &ia, nullptr, &vp, &rs, &ms, &ds, &cb, &dy, desk.playout, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1};
    if (real.CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &c, nullptr, &o)) { o = VK_NULL_HANDLE; LOG("scene: no pipeline for format %d", f); }
    return o;
}
// Day 3. exists: there is already a previous image. In the key, 256 = the history and 512 = the prepass
static const float DETAIL = .18f, FLOOR = .05f, WEIGHT = .15f, SHARP = 2.885f, SNAP = .01f;
static bool with_lights(VkFormat f) { return f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 || f == VK_FORMAT_R16G16B16A16_SFLOAT; } // the scene can go above 1
static bool with_luma(VkFormat f) { return cfg.alpha && f >= VK_FORMAT_R8G8B8A8_UNORM && f <= VK_FORMAT_A8B8G8R8_SRGB_PACK32; } // the fourth channel, if it has 8 bits: blending a 2-bit one would invent values
static VkPipeline history_pipe(VkFormat f, VkFormat fg, bool still, bool found, bool single, bool stats_, int stretch, int fine, int light, int zones, bool quad, bool pattern) {
    VkPipeline &o = desk.pipes[{f, 256 | still | found << 1 | single << 2 | stats_ << 3 | stretch << 10 | fine << 13 | light << 14 | zones << 15 | (fg != f) << 17 | quad << 18 | with_luma(f) << 19 | pattern << 20}]; if (o) return o;
    int value[28] = {still, found ? 5 : 0, f == VK_FORMAT_B10G11R11_UFLOAT_PACK32, stretch, stats_, with_lights(f)}; value[16] = fine; value[17] = light; value[21] = zones; value[25] = quad ? 2 : 0; value[20] = with_luma(f); value[27] = pattern; memcpy(value + 8, &SNAP, 4); memcpy(value + 11, &WEIGHT, 4); memcpy(value + 12, &SHARP, 4);
    return o = build(desk.hv, desk.hp, fg, single ? 1 : 2, value, 28, f);
}
static VkPipeline zones_pipe(VkFormat f, bool light, bool stats_, bool hits, VkFormat fm, bool eight) { VkPipeline &o = desk.pipes[{f, 1024 << 10 | light | stats_ << 1 | hits << 2 | (fm == VK_FORMAT_R16_SFLOAT) << 3 | eight << 4}]; if (o) return o; int value[28]{}; value[27] = eight; const float mute = .01f, plain = .015f; value[4] = stats_; value[17] = light; memcpy(value + 23, &mute, 4); memcpy(value + 24, &plain, 4); value[26] = hits; return o = build(desk.hv, desk.zp, fm, light ? 2 : 1, value, 28, VK_FORMAT_R16G16B16A16_SFLOAT); }
static VkPipeline prepass_pipe(VkFormat f, bool stretch, bool record, bool zones, bool other, bool hits, bool pattern) { VkPipeline &o = desk.pipes[{f, 512 | stretch << 10 | record << 11 | zones << 12 | other << 13 | hits << 15 | pattern << 20}]; if (o) return o; int value[28] = {stretch, with_lights(f), 0, 0}; value[17] = other; value[18] = record; value[19] = other; value[21] = zones; value[26] = hits; value[27] = pattern; memcpy(value + 2, &DETAIL, 4); memcpy(value + 3, &FLOOR, 4); return o = build(desk.hv, desk.pp, VK_FORMAT_R16G16B16A16_SFLOAT, 1, value, 28); }
static VkImageView new_view(VkImage i, VkFormat f, VkImageAspectFlags as, VkImageUsageFlags u) {
    VkImageViewUsageCreateInfo usage{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, u};
    VkImageViewCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &usage, 0, i, VK_IMAGE_VIEW_TYPE_2D, f, {}, {as, 0, 1, 0, 1}}; VkImageView v;
    return real.CreateImageView(device, &c, nullptr, &v) ? VK_NULL_HANDLE : v;
}
static VkImageView view_of(VkImage i, VkFormat f, VkImageAspectFlags as, VkImageUsageFlags u) { VkImageView &v = desk.views[{i, f}]; return v ? v : v = new_view(i, f, as, u); }
void scene_forget(VkImage i) { // the game destroys an image, or a twin is released
    for (int q = 0; q < n_owes; q++) if (owes[q].leaves == i) owes[q--] = owes[--n_owes];
    for (auto v = desk.views.lower_bound({i, VK_FORMAT_UNDEFINED}); v != desk.views.end() && v->first.first == i; v = desk.views.erase(v)) if (v->second) real.DestroyImageView(device, v->second, nullptr);
}
void scene_forget_view(VkImageView v) { for (auto *z : canvases) for (Big *g : {&z->pair[0], &z->pair[1]}) if (auto *x = lookup(g->views, v)) { real.DestroyImageView(device, *x, nullptr); g->views.erase(v); } }

static bool like_its_own(Big &t, const Image &m, uint32_t W, uint32_t H, VkDeviceSize *b, VkFormat srgb = VK_FORMAT_UNDEFINED);
static VkFormat with_srgb(VkFormat f) { return f == VK_FORMAT_R8G8B8A8_UNORM ? VK_FORMAT_R8G8B8A8_SRGB : f == VK_FORMAT_B8G8R8A8_UNORM ? VK_FORMAT_B8G8R8A8_SRGB : f == VK_FORMAT_A8B8G8R8_UNORM_PACK32 ? VK_FORMAT_A8B8G8R8_SRGB_PACK32 : f; }
static Canvas *canvas(uint32_t w, uint32_t h, uint32_t W, uint32_t H, VkFormat f, VkFormat fg, const Image *single) {
    for (auto *x : canvases) if (x->w == w && x->h == h && x->W == W && x->H == H && x->f == f && x->fg == fg && x->single == !!single) return x->impossible ? nullptr : x;
    if (canvases.size() >= 6) return nullptr;
    Canvas *x = new Canvas{w, h, W, H, f, fg, single != nullptr}; canvases.push_back(x);
    VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, fg, {W, H, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
    VkDeviceSize b = 0, B = 0;
    for (int i = 0; i < 2 && !x->impossible; i++) { if (single) { x->impossible = !like_its_own(x->pair[i], *single, W, H, &b, fg != f ? fg : VK_FORMAT_UNDEFINED); x->store[i] = x->pair[i].image; } else x->impossible = !create_image(c, x->store[i], x->memory[i], &b);
        x->impossible = x->impossible || !(x->view[i] = new_view(x->store[i], fg, VK_IMAGE_ASPECT_COLOR_BIT, c.usage)); B += b; }
    stats.MB_own += x->MB = lround(B / 1e6);
    LOG("scene: from %ux%u to %ux%u, format %d, stored in %d, %.1f MB%s", w, h, W, H, f, fg, B / 1e6, x->impossible ? ", no memory" : "");
    return x->impossible ? nullptr : x;
}
#ifndef OLD
#define OLD 900
#endif
void scene_release_old() {
    for (size_t i = 0; i < canvases.size(); i++) { Canvas &z = *canvases[i]; if (&z == last_ || z.impossible || z.photo < 0 || z.photo + OLD > frame) continue;
        auto drop = [](VkImage &im, VkDeviceMemory &m, VkImageView &v) { if (v) real.DestroyImageView(device, v, nullptr); if (im) scene_forget(im), real.DestroyImage(device, im, nullptr), release_memory(m); im = VK_NULL_HANDLE; v = VK_NULL_HANDLE; };
        for (int k = 0; k < 2; k++) { if (z.single) { if (z.view[k]) real.DestroyImageView(device, z.view[k], nullptr); release(z.pair[k]); } else drop(z.store[k], z.memory[k], z.view[k]); drop(z.zone_map[k], z.map_mem[k], z.vm[k]); }
        drop(z.lights, z.lights_mem, z.vl); drop(z.prepass, z.own_, z.sees); if (z.blocks) real.DestroyBuffer(device, z.blocks, nullptr), release_memory(z.blocks_mem);
        stats.MB_own -= z.MB; stats.freed++; LOG("scene: releasing the one from %ux%u to %ux%u, %ld MB", z.w, z.h, z.W, z.H, z.MB); delete &z; canvases.erase(canvases.begin() + i--); }
}
static bool like_its_own(Big &t, const Image &m, uint32_t W, uint32_t H, VkDeviceSize *b, VkFormat srgb) {
    VkImageCreateInfo c = m.ci; c.extent = {W, H, 1}; c.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; c.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VkImageFormatListCreateInfo f{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, nullptr, (uint32_t)m.formats.size(), m.formats.data()}; c.pNext = f.viewFormatCount ? &f : nullptr;
    const VkFormat two[2] = {c.format, srgb}; if (srgb) { f.viewFormatCount = 2; f.pViewFormats = two; c.pNext = &f; c.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT; t.srgb = srgb; }
    t.impossible = !create_image(c, t.image, t.memory, b); if (t.impossible) t.image = VK_NULL_HANDLE; t.w = W; t.h = H;
    return t.image;
}
static Push count_bridge(const Path &c, const Canvas &z) {
    Push e{}; const double s = c.v.height < 0 ? -1 : 1, H = std::fabs(c.v.height), up = std::min<double>(c.v.y, c.v.y + c.v.height), D = c.v.maxDepth - c.v.minDepth;
    const double k1 = (c.convention == 1 ? 2 : 1) / (D ? D : 1), k0 = -c.v.minDepth * k1 - (c.convention == 1), b = c.b ? c.b : 1, al = k1 / b, be = (k0 - c.a) / b;
    double r[3][4]; for (int i = 0; i < 3; i++) { auto *p = c.p[i]; r[i][0] = 2 * p[0]; r[i][1] = 2 * s * p[1]; r[i][2] = p[3] * al; r[i][3] = p[2] - p[0] - s * p[1] + p[3] * be; }
    for (int j = 0; j < 4; j++) { e.pu[4 * j] = (float)((r[0][j] + r[2][j]) / 2); e.pu[4 * j + 1] = (float)((s * r[1][j] + r[2][j]) / 2); e.pu[4 * j + 3] = (float)r[2][j]; }
    e.t[0] = 1.f / z.W; e.t[1] = 1.f / z.H; e.t[2] = z.W; e.t[3] = z.H;
    e.d[0] = c.v.width / c.w; e.d[1] = (float)(H / c.h); e.d[2] = (c.v.x + c.tx) / c.w; e.d[3] = (float)((up + c.ty) / c.h);
    e.j[0] = c.tx / c.v.width; if (c.foreign && std::fabs(e.j[0]) < 1e-6f) e.j[0] = 1e-6f; e.j[1] = (float)(c.ty / H); e.j[2] = al > 0 ? -1 : 1; e.j[3] = (float)(-be / al); e.m[0] = .49f / c.w; e.m[1] = .49f / c.h;
    return e;
}
struct Bars { double s[2], o[2]; bool found; };
static Bars bars(const Path &c) {
    const double y = std::min(c.v.y, c.v.y + c.v.height); const bool x_ = c.v.x >= 1, y_ = y >= 1;
    return {{x_ ? c.v.width / c.w : 1, y_ ? std::fabs(c.v.height) / c.h : 1}, {x_ ? c.v.x / c.w : 0, y_ ? y / c.h : 0}, cfg.bars && (x_ || y_)};
}
static void to_image(Push &e, const Path &, const Bars &r) {
    const double *s = r.s, *o = r.o;
    double m[4][4]; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) m[j][i] = e.pu[4 * j + i];
    for (int q = 0; q < 2; q++) for (int i = 0; i < 4; i++) m[q][i] /= s[q], m[3][i] -= m[q][i] * o[q];
    for (int j = 0; j < 4; j++) for (int q = 0; q < 2; q++) m[j][q] = m[j][q] * s[q] + m[j][3] * o[q];
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) e.pu[4 * j + i] = (float)m[j][i];
    for (int q = 0; q < 2; q++) e.j[q] = (float)(e.j[q] * s[q]), e.d[q + 2] -= (float)(e.d[q] * o[q] / s[q]), e.d[q] = (float)(e.d[q] / s[q]);
}
static void collect(int k) {
    uint32_t *n = const_cast<uint32_t *>(desk.n_reads) + k * STEP / 4;
    stats.looked += n[0]; stats.mismatch += n[1]; stats.mismatch_still += n[2]; stats.leaves_screen += n[3]; stats.second_spot += n[4];
    if (n[6]) { stats.light_photos++; stats.light_zones += n[6]; ++(n[6] < 4 ? stats.light_1 : n[6] < 21 ? stats.light_4 : n[6] < 201 ? stats.light_21 : stats.light_201); }
    if (n[9]) stats.zones_looked++, stats.zones_failure += n[9];
    memset(n, 0, 64); n[5] = 6;
    if (int &q = desk.measurement[k]; q >= 0) {
        uint64_t t[5];
        if (!real.GetQueryPoolResults(device, desk.timestamps, 5 * k, 5, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) && t[4] > t[0]) {
            const int i = q; std::atomic<long> *u[4] = {&stats.timer_one_us, &stats.timer_turning_us, &stats.timer_still_us, &stats.timer_other_us}, *v[4] = {&stats.timer_one, &stats.timer_turning, &stats.timer_still, &stats.timer_other};
            timer_so_far[i] += (t[4] - t[0]) / 19.2; const long us = (long)timer_so_far[i]; timer_so_far[i] -= us; *u[i] += us; ++*v[i];
            std::atomic<long> *w[4] = {&stats.pass_prepass_us, &stats.pass_zones_us, &stats.pass_light_us, &stats.pass_blend_us}; if (i < 3) for (int j = 0; j < 4; j++) { timer_steps[j] += (t[j + 1] - t[j]) / 19.2; const long x = (long)timer_steps[j]; timer_steps[j] -= x; *w[j] += x; }
        }
        q = -1;
    }
}
static bool prepare_prepass(Canvas &z) {
    if (z.sees) return true;
    VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, {z.w, z.h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT}; VkDeviceSize b = 0;
    if (!create_image(c, z.prepass, z.own_, &b) || !(z.sees = new_view(z.prepass, c.format, VK_IMAGE_ASPECT_COLOR_BIT, c.usage))) return false;
    z.MB += lround(b / 1e6); stats.MB_own += lround(b / 1e6); return true;
}
static bool assemble_map(Canvas &z) {
    if (z.vl) return true; if (!z.fm) z.fm = cfg.hits || cfg.live ? VK_FORMAT_R16G16_SFLOAT : VK_FORMAT_R16_SFLOAT; const uint32_t x = (z.W + 23) / 24, y = (z.H + 23) / 24; VkDeviceSize b = 0;
    VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, z.fm, {x, y, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
    if (const VkDeviceSize n = (VkDeviceSize)x * y * (z.W * 3 == z.w * 4 && z.H * 3 == z.h * 4 ? 27 : cfg.noblend || cfg.live ? 21 : 15) * 16; !z.blocks) { VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, n, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr}; VkBuffer u; VkMemoryRequirements r; VkDeviceMemory m;
        if (real.CreateBuffer(device, &bi, nullptr, &u)) return false; real.GetBufferMemoryRequirements(device, u, &r); VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)__builtin_ctz(r.memoryTypeBits)};
        if (need(&ai, &m)) { real.DestroyBuffer(device, u, nullptr); return false; } if (real.BindBufferMemory(device, u, m, 0)) { real.DestroyBuffer(device, u, nullptr); release_memory(m); return false; } z.blocks = u; z.blocks_mem = m; b += r.size; }
    for (int i = 0; i < 2; i++) if (!z.vm[i] && (!create_image(c, z.zone_map[i], z.map_mem[i], &b) || !(z.vm[i] = new_view(z.zone_map[i], c.format, VK_IMAGE_ASPECT_COLOR_BIT, c.usage)))) return false;
    c.format = VK_FORMAT_R16G16B16A16_SFLOAT; return create_image(c, z.lights, z.lights_mem, &b) && (z.vl = new_view(z.lights, c.format, VK_IMAGE_ASPECT_COLOR_BIT, c.usage));
}
static bool prepare_map(Canvas &z) { if (z.vl) return true; if (z.no_map > frame) return false; if (assemble_map(z)) return true; z.no_map = frame + 600; LOG("scene: no memory for the zones"); return false; }
static void paint(VkCommandBuffer o, VkPipeline p, VkDescriptorSet s, const Push &e, const VkImageView *v, uint32_t n, uint32_t W, uint32_t H, VkDeviceSize order = 0, VkPipeline outside = VK_NULL_HANDLE, VkRect2D den = {}, VkDescriptorSet sf = VK_NULL_HANDLE) {
    VkRenderingAttachmentInfo a[2]; for (uint32_t q = 0; q < n; q++) { a[q] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}; a[q].imageView = v[q]; a[q].imageLayout = GENERAL; a[q].loadOp = order ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE; a[q].storeOp = VK_ATTACHMENT_STORE_OP_STORE; }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO}; ri.renderArea = {{0, 0}, {W, H}}; ri.layerCount = 1; ri.colorAttachmentCount = n; ri.pColorAttachments = a; const VkViewport vp{0, 0, (float)W, (float)H, 0, 1};
    real.CmdBeginRendering(o, &ri); real.CmdBindPipeline(o, VK_PIPELINE_BIND_POINT_GRAPHICS, p); real.CmdSetViewport(o, 0, 1, &vp); real.CmdSetScissor(o, 0, 1, &ri.renderArea);
    real.CmdBindDescriptorSets(o, VK_PIPELINE_BIND_POINT_GRAPHICS, desk.playout, 0, 1, &s, 0, nullptr); real.CmdPushConstants(o, desk.playout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof e, &e);
    if (outside) real.CmdSetScissor(o, 0, 1, &den);
    if (order) real.CmdDrawIndirect(o, desk.counts, order, 1, 16); else real.CmdDraw(o, 3, 1, 0, 0);
    if (outside) { const uint32_t x = den.offset.x, y = den.offset.y, a_ = x + den.extent.width, b = y + den.extent.height; const VkRect2D r[4] = {{{0, 0}, {W, y}}, {{0, (int32_t)b}, {W, H - b}}, {{0, (int32_t)y}, {x, b - y}}, {{(int32_t)a_, (int32_t)y}, {W - a_, b - y}}}; real.CmdBindPipeline(o, VK_PIPELINE_BIND_POINT_GRAPHICS, outside); real.CmdBindDescriptorSets(o, VK_PIPELINE_BIND_POINT_GRAPHICS, desk.playout, 0, 1, &sf, 0, nullptr); for (auto &q : r) if (q.extent.width && q.extent.height) real.CmdSetScissor(o, 0, 1, &q), real.CmdDraw(o, 3, 1, 0, 0); }
    real.CmdEndRendering(o); barrier(o);
}
static void copy(VkCommandBuffer o, VkImage from, VkImage a, uint32_t w, uint32_t h) { const VkImageCopy r{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {w, h, 1}}; real.CmdCopyImage(o, from, GENERAL, a, GENERAL, 1, &r); }
bool scene_merge(List &l, const Image &m) {
    const int n = l.blend.n, k = merge_turn; const VkFormat f = m.ci.format; const uint32_t w = m.ci.extent.width, h = m.ci.extent.height; float tx = 0, ty = 0; n_owes = 0; if (!camera_jitter(tx, ty)) return false;
    if (n > 2 || !desk.list || !last_ || !last_->sees || last_->photo + 2 < frame || last_->w != w || last_->h != h || merge_usage[k] + 8 > frame) return false;
    VkImage leaves[MAX_ATTACHMENTS]; int which[MAX_ATTACHMENTS], ns = 0; for (uint32_t i = 0; i < l.n; i++) if (Image *y = lookup(images, l.image[i]); y && y->ci.format == f && y->ci.extent.width == w && y->ci.extent.height == h) leaves[ns] = l.image[i], which[ns++] = i;
    if (ns < n) return false;
    struct Paint { int leaves, own, layout; bool store; } so_far[4]; int nv = 0; for (int j = n; j < ns && nv < 2; j++) if (!(l.blend.returns >> which[j] & 1)) so_far[nv++] = {j, 0, 0, false};
    const bool aside = nv > 0; if (!aside) for (int j = 0; j < n && nv < 2; j++) so_far[nv++] = {j, j, j, true};
    VkPipeline &p = desk.pipes[{f, 2048 << 10}]; if (!p) p = build(desk.v, desk.sp, f, 1, nullptr, 0); if (!p) return false;
    VkImageMemoryBarrier new_one[2]; uint32_t nn = 0; VkImageView vs[4], vn[4], vm[4]; const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    for (int a = 0; a < nv; a++) {
        const Paint &r = so_far[a]; if (!(vs[a] = view_of(leaves[r.leaves], f, VK_IMAGE_ASPECT_COLOR_BIT, u)) || !(vn[a] = view_of(l.blend.new_one[r.layout], f, VK_IMAGE_ASPECT_COLOR_BIT, u))) return false;
        if (!r.store) { if (!(vm[a] = view_of(leaves[r.own], f, VK_IMAGE_ASPECT_COLOR_BIT, u))) return false; continue; }
        Borrowed &q = borrows[r.layout]; if (q.i && (q.f != f || q.w != w || q.h != h)) return false;
        if (!q.i) { VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, f, {w, h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT}; VkDeviceSize b = 0;
            if (!create_image(ci, q.i, q.m, &b) || !(q.v = new_view(q.i, f, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_USAGE_SAMPLED_BIT))) { q.i = VK_NULL_HANDLE; return false; } q.f = f; q.w = w; q.h = h; stats.MB_own += lround(b / 1e6);
            new_one[nn++] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, q.i, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}}; }
        vm[a] = q.v;
    }
    const VkCommandBuffer o = desk.c[TURNS + k]; VkCommandBufferInheritanceInfo inherit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO}; VkCommandBufferBeginInfo be{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, &inherit}; if (real.BeginCommandBuffer(o, &be)) return false;
    merge_usage[k] = frame; merge_turn = (k + 1) % TURNS; if (nn) real.CmdPipelineBarrier(o, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, nn, new_one);
    barrier(o); { bool c = false; for (int a = 0; a < nv; a++) if (so_far[a].store) copy(o, leaves[so_far[a].own], borrows[so_far[a].layout].i, w, h), owes[n_owes++] = {leaves[so_far[a].leaves], so_far[a].layout}, c = true; if (c) barrier(o); }
    Push e{}; e.t[0] = 1.f / w; e.t[1] = 1.f / h; e.j[0] = tx; e.j[1] = ty; { if (merge_di < 3) merge_di++, LOG_VERBOSE("blend: jitter %.3f %.3f; %d outputs, coming back %x, %d composed%s", tx, ty, ns, l.blend.returns, nv, aside ? "" : ", storing"); }
    for (int a = 0; a < nv; a++) { const VkDescriptorSet s = desk.s[(2 + (a & 1)) * TURNS + k]; VkDescriptorImageInfo x[3] = {{desk.soft, vm[a], GENERAL}, {desk.point, vn[a], GENERAL}, {desk.point, last_->sees, GENERAL}}; VkWriteDescriptorSet d[3]; const uint32_t at[3] = {1, 2, 4}; for (int q = 0; q < 3; q++) d[q] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s, at[q], 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, x + q, nullptr, nullptr};
        real.UpdateDescriptorSets(device, 3, d, 0, nullptr); paint(o, p, s, e, &vs[a], 1, w, h); }
    if (real.EndCommandBuffer(o)) { n_owes = 0; return false; }
    real.CmdExecuteCommands(l.c, 1, &o); return true;
}
struct Spot { int which = 0, n = 0; };
static Spot which_spot(const Path &c) {
    if (frame < spot_mute) return {};
    for (int i = 0; i < spot_n; i++) if (std::fabs(spot_hist[i].x - c.tx) < .01f && std::fabs(spot_hist[i].y - c.ty) < .01f) { spot_hist[i].usage = frame; return {i, spot_n}; }
    if (spot_n == 10) { int v = 0; for (int i = 1; i < 10; i++) if (spot_hist[i].usage < spot_hist[v].usage) v = i; if (spot_hist[v].usage + 24 > frame) { if (frame > spot_one + 600) spot_one = frame, spot_so_far = 0; spot_n = 0; if (++spot_so_far > 4) spot_mute = frame + 600; return {}; } spot_hist[v] = {c.tx, c.ty, frame}; return {v, spot_n}; }
    spot_hist[spot_n] = {c.tx, c.ty, frame}; return {spot_n, ++spot_n};
}
static bool in_quarters(const Path &c, const Canvas &z) { return cfg.spots && !c.foreign && (c.tx || c.ty) && z.W * 3 == z.w * 4 && z.H * 3 == z.h * 4; }
static Spot of_sixteen(const Path &c) { auto q = [](float x) { return std::min(3, std::max(0, (int)std::floor((x + .5f) * 4))); }; return {q(c.tx) + 4 * q(c.ty), 16}; }
static bool unstretched(const Image &m, const Path &c) { const float w = std::fabs(c.v.width), h = std::fabs(c.v.height); return cfg.corner && (w + 1 < c.w || h + 1 < c.h) && std::fabs(c.v.x) < 1 && std::fabs(std::min(c.v.y, c.v.y + c.v.height)) < 1 && std::fabs(m.part_w - w) < 1.5f && std::fabs(m.part_h - h) < 1.5f; }
static bool draw_pass(List &l, const Twin &g, VkImage i, VkFormat f, VkImage dest, uint32_t W, uint32_t H, Canvas *&z, Big *&reads, const Stretch &done = {}) {
    const Path &c = camera_path(); Image *m = lookup(images, i);
    if (!cfg.bridge || c.final != g.image || c.n < 0 || c.n == made || c.photo + 1 < frame || !c.z || !m || m->ci.extent.width != c.w || m->ci.extent.height != c.h || !(m->ci.usage & VK_IMAGE_USAGE_SAMPLED_BIT) || !prepare_desk()) return false;
    const bool single = !dest;
    z = canvas(c.w, c.h, W, H, f, !(single && m->other) ? with_srgb(f) : f, single ? m : nullptr); ZBuffer *fo = lookup(zbufs, c.z);
    if (!z || !fo) return false;
    const bool found = c.valid && c.before == z->n && z->photo + 8 >= frame;
    const int k = desk.turn; const bool due = cfg.counts > 0 && cfg.report && pass_n_of++ % cfg.counts == 0;
    if (!prepare_prepass(*z)) return false;
    const bool still = found && c.still, prepass = found, zones = prepass && cfg.zones, light = prepass && cfg.light, zone_map = (zones || light) && prepare_map(*z), hits = cfg.hits && zones && zone_map && z->fm == VK_FORMAT_R16G16_SFLOAT;
    const Spot spot = zone_map && cfg.noblend && blend_removed() ? which_spot(c) : zone_map && zones && in_quarters(c, *z) ? of_sixteen(c) : Spot();
    const bool release_st = unstretched(*m, c);
    uint32_t gw = c.w, gh = c.h; const bool corner = std::fabs(c.v.x) < 1 && std::fabs(std::min(c.v.y, c.v.y + c.v.height)) < 1;
    int stretch = 0; if (prepass && cfg.stretch && corner && !release_st) { const uint32_t x = (uint32_t)std::min<long>(std::max(lround(std::fabs(c.v.width)), 1l), c.w), y = (uint32_t)std::min<long>(std::max(lround(std::fabs(c.v.height)), 1l), c.h);
        if (x < c.w || y < c.h) gw = x, gh = y, stretch = 1 | (single ? 0 : (x < c.w ? 2 : 0) | (y < c.h ? 4 : 0)); }
    const bool measurement = stretch & 1 && std::fabs(done.width * c.w - gw) < 1.5f && std::fabs(done.height * c.h - gh) < 1.5f;
    const float part[2] = {measurement ? done.width : (float)gw / c.w, measurement ? done.height : (float)gh / c.h}; stats.measures += measurement;
    { const uint32_t x = (uint32_t)(int)c.v.width << 16 | (uint32_t)std::fabs(c.v.height); if (prepass && pass_said != x) { pass_said = x; LOG_VERBOSE("the scene takes %.0fx%.0f, from %.0f,%.0f, of an image of %ux%u%s", c.v.width, c.v.height, c.v.x, c.v.y, c.w, c.h, release_st ? ": not stretched" : stretch ? ": stretched" : ""); } }
    const bool pattern = still && prepass && in_quarters(c, *z);
    const VkPipeline p = history_pipe(f, z->fg, still, found, single, due, stretch, prepass && cfg.fine, light && zone_map, still && zones && zone_map, prepass && cfg.noblend >= 4 && blend_removed(), pattern), pp = prepass ? prepass_pipe(f, stretch & 1, zone_map, zones && zone_map, false, hits, pattern) : VK_NULL_HANDLE, pz = zone_map ? zones_pipe(f, light, due, hits, z->fm, spot.n > 0) : VK_NULL_HANDLE, pl = zone_map && light ? prepass_pipe(f, stretch & 1, false, zones, true, hits, pattern) : VK_NULL_HANDLE;
    if (!p || (prepass && !pp) || (zone_map && !pz) || (zone_map && light && !pl) || desk.usage[k] + 8 > frame) return false;
    const int does = 1 - z->which;
    VkImageView seen_ = view_of(i, f, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_USAGE_SAMPLED_BIT), vz = view_of(c.z, fo->format, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_USAGE_SAMPLED_BIT), vs = dest ? view_of(dest, f, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) : z->view[does];
    if (!seen_ || !vz || !vs) return false;
    collect(k); desk.usage[k] = frame; desk.turn = (k + 1) % TURNS;
    auto record = [&](VkDescriptorSet s, VkImageView before, VkImageView scene, bool three, bool judges) {
        VkDescriptorImageInfo x[8] = {{desk.point, vz, GENERAL}, {desk.soft, before, GENERAL}, {desk.soft, scene, GENERAL}, {}, {three ? desk.soft : desk.point, judges && zone_map ? z->vm[1 - z->map_set] : three ? seen_ : before, GENERAL}, {desk.soft, zone_map ? z->vl : seen_, GENERAL}, {}, {desk.soft, zone_map ? z->vm[z->map_set] : seen_, GENERAL}}; VkDescriptorBufferInfo y{desk.counts, (VkDeviceSize)k * STEP, STEP}, y6{zone_map ? z->blocks : desk.counts, 0, VK_WHOLE_SIZE}; VkWriteDescriptorSet w[8]; const uint32_t n = zone_map ? 8 : 6;
        for (uint32_t q = 0; q < n; q++) w[q] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s, q, 0, 1, q != 3 && q != 6 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, q != 3 && q != 6 ? x + q : nullptr, q == 3 ? &y : q == 6 ? &y6 : nullptr, nullptr};
        real.UpdateDescriptorSets(device, n, w, 0, nullptr); };
    record(desk.s[k], z->view[z->which], prepass ? z->sees : seen_, true, false); if (prepass) record(desk.s[TURNS + k], z->view[z->which], seen_, true, true);
    const VkCommandBuffer o = desk.c[k]; VkCommandBufferInheritanceInfo inherit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO}; VkCommandBufferBeginInfo be{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, &inherit};
    if (real.BeginCommandBuffer(o, &be)) return false;
    VkImageMemoryBarrier new_one[8]; uint32_t nn = 0; auto debut = [&](VkImage im) { new_one[nn++] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, im, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}}; };
    if (!z->set_on) { debut(z->store[0]); debut(z->store[1]); debut(z->prepass); z->set_on = true; }
    if (zone_map && z->fresh_map) { debut(z->zone_map[0]); debut(z->zone_map[1]); debut(z->lights); z->fresh_map = false; }
    if (nn) real.CmdPipelineBarrier(o, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, nn, new_one);
    const bool timer = cfg.timer && desk.timestamps; if (timer) { desk.measurement[k] = !found ? 3 : c.still ? 2 : c.rotates; real.CmdResetQueryPool(o, desk.timestamps, 5 * k, 5); }
    uint32_t so_far = 0; auto wall_time = [&] { if (timer) real.CmdWriteTimestamp(o, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, desk.timestamps, 5 * k + so_far++); };
    barrier(o); if (n_owes) { for (int q = 0; q < n_owes; q++) copy(o, borrows[owes[q].from].i, owes[q].leaves, borrows[owes[q].from].w, borrows[owes[q].from].h); n_owes = 0; barrier(o); } wall_time();
    const VkImageView goes_[2] = {z->view[does], vs}; Push e = count_bridge(c, *z); const Bars fr = release_st ? Bars{{std::fabs(c.v.width) / c.w, std::fabs(c.v.height) / c.h}, {0, 0}, true} : bars(c); if (fr.found) to_image(e, c, fr); if (measurement) { const float r[2] = {part[0] * c.w / gw, part[1] * c.h / gh}; for (int q = 0; q < 2; q++) { for (int u = 0; u < 4; u++) e.pu[4 * q + u] *= r[q]; for (int u = 0; u < 4; u++) e.pu[4 * u + q] /= r[q]; e.d[q] *= r[q]; e.j[q] /= r[q]; } } if (spot.n) e.pu[2] = (float)spot.which, e.pu[6] = (float)(spot.n > 8 ? 16 : spot.n); e.m[0] = part[0], e.m[1] = part[1], e.m[2] = part[0] * c.w, e.m[3] = part[1] * c.h, e.j[3] = zone_map && z->of_chunk == c.before; stats.with_spots += pattern;
    if (cfg.diary) note_bridge(c.n, e.pu, sizeof e / 4, found, still, stretch);
    if (prepass) paint(o, pp, desk.s[TURNS + k], e, &z->sees, 1, std::min(gw + 1, z->w), std::min(gh + 1, z->h));
    wall_time();
    if (zone_map) { const VkImageView two[2] = {z->vm[z->map_set], z->vl}; paint(o, pz, desk.s[TURNS + k], e, two, light ? 2 : 1, (z->W + 23) / 24, (z->H + 23) / 24); wall_time(); if (light) paint(o, pl, desk.s[TURNS + k], e, &z->sees, 1, std::min(gw + 1, z->w), std::min(gh + 1, z->h), (VkDeviceSize)k * STEP + 20); z->map_set = 1 - z->map_set; z->of_chunk = c.n; } else wall_time();
    wall_time();
    VkRect2D den{}; VkPipeline bar = VK_NULL_HANDLE; if (found && fr.found) { auto t = [](double q, uint32_t n) { return (int32_t)std::min<double>(n, std::max(0., q * n)); }; const int32_t a = t(fr.o[0] + 1e-6, W), b = t(fr.o[1] + 1e-6, H), x = (int32_t)std::ceil(std::min(1., fr.o[0] + fr.s[0] - 1e-6) * W), y = (int32_t)std::ceil(std::min(1., fr.o[1] + fr.s[1] - 1e-6) * H);
        if ((a > 0 || b > 0 || x < (int32_t)W || y < (int32_t)H) && x > a && y > b) den = {{a, b}, {(uint32_t)(x - a), (uint32_t)(y - b)}}, bar = history_pipe(f, z->fg, false, false, single, due, 0, false, false, false, false, false), stats.with_bars++; }
    paint(o, p, desk.s[k], e, goes_, single ? 1 : 2, W, H, 0, bar, den, desk.s[prepass ? TURNS + k : k]); wall_time();
    if (real.EndCommandBuffer(o)) return false;
    if (l.conditional.active) real.CmdEndConditionalRenderingEXT(l.c);
    real.CmdExecuteCommands(l.c, 1, &o);
    if (l.conditional.active) real.CmdBeginConditionalRenderingEXT(l.c, &l.conditional.info);
    TRACE("scene %d: chunk %ld, %s, %s", cfg.scene, c.n, found ? "with previous" : "no previous", dest ? "path 2" : single ? "path 1, single image" : "path 1");
    z->which = does; z->n = c.n; z->photo = frame; last_ = z; made = c.n;
    ++(found ? stats.scenes : stats.scenes_without);
    reads = single ? &z->pair[does] : nullptr; stats.single_image += single;
    return true;
}
void scene_not_entering(List &l, const Twin &g) {
    const Path &c = camera_path();
    if (c.final != g.image || c.n == made || c.n < 0) return;
    if (cfg.journal) { long w = 0; for (int i = 0; i < l.n_reads; i++) if (Image *m = lookup(images, l.read_image[i]); m && m->drawn) w = std::max<long>(w, m->ci.extent.width); if (w && w * 2 <= c.w) stats.from_far++; }
    if (not_entering_times >= 6) return;
    not_entering_times++; char t[400]; int k = 0; t[0] = 0;
    for (int i = 0; i < l.n_reads && k < 330; i++) if (Image *m = lookup(images, l.read_image[i])) k += snprintf(t + k, sizeof t - k, " %ux%u.f%d%s%s", m->ci.extent.width, m->ci.extent.height, m->ci.format, m->drawn ? "" : " not drawn", m->ci.usage & VK_IMAGE_USAGE_SAMPLED_BIT ? "" : " not read");
    LOG("scene: does not enter (%s): the scene is %ux%u, viewport %.0f,%.0f %.0fx%.0f, z %d, and the draw reads%s; final %ux%u, viewport %.0f,%.0f %.0fx%.0f, leads %d", l.whole || l.corner ? "some data is missing or none is the scene" : "the draw does not reach the whole image", c.w, c.h, c.v.x, c.v.y, c.v.width, c.v.height, c.z != VK_NULL_HANDLE, t, l.w, l.h, l.viewport[0].x, l.viewport[0].y, l.viewport[0].width, l.viewport[0].height, g.leads);
}
void scene_enter(List &l, Twin &g) {
    const Path &c = camera_path(); if (c.final != g.image || c.n == made) return;
    uint32_t W = g.big.w, H = g.big.h; if (!l.whole) {
        const float w = l.viewport[0].width, h = std::fabs(l.viewport[0].height); if (w + 1 < std::fabs(c.v.width) || h + 1 < std::fabs(c.v.height)) return;
        W = (uint32_t)lround((double)w * W / l.w); H = (uint32_t)lround((double)h * H / l.h); }
    for (int k = 0; k < l.n_reads; k++) {
        Image *m = lookup(images, l.read_image[k]); if (!m || !m->drawn || m->ci.extent.width != c.w || m->ci.extent.height != c.h) continue;
        if (Twin *q = twin(l.read_image[k]); q && q->leads) continue;
        if (!l.whole && unstretched(*m, c)) W = (uint32_t)lround((double)W * c.w / std::fabs(c.v.width)), H = (uint32_t)lround((double)H * c.h / std::fabs(c.v.height));
        if (Pipe *t = lookup(pipes, l.pipe); !t || t->reads_pixel) { stats.per_pixel++; return; }
        Canvas *z = nullptr; Big *reads = nullptr; const long before = made; const bool leaves = draw_pass(l, g, l.read_image[k], m->ci.format, VK_NULL_HANDLE, W, H, z, reads, cfg.before ? copy_measured(l.read_image[k]) : Stretch());
        if (before != made) camera_source(l.read_image[k]), restore_game(l, leaves ? l.read_image[k] : VK_NULL_HANDLE, leaves ? reads : nullptr);
        return;
    }
}
bool scene_seeding(List &l, Twin &g) {
    if (cfg.corner && g.corner + 30 > frame) return false;
    Image *m = lookup(images, g.image); Canvas *z = nullptr; Big *reads = nullptr; const long before = made;
    const bool leaves = m && draw_pass(l, g, g.image, m->ci.format, g.big.image, g.big.w, g.big.h, z, reads, cfg.before ? copy_measured(g.image) : Stretch());
    if (before != made) restore_game(l, VK_NULL_HANDLE, nullptr);
    return leaves;
}
