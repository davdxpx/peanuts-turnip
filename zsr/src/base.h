// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// ZSR, TurnipZ Super Resolution. In the code it is called "the scaler". Types shared by every piece.
//
// Vocabulary:
//   small     the game's image as Eden creates it, already reduced
//   twin      the same image at the game's native size
//   leads     the twin holds the good content and the small one is behind
//   Screen    role of the image Eden reads to present
//   Final     role of the image the game blits into the Screen one, if there is a blit
#pragma once
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>
#ifdef __ANDROID__
#include <android/log.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "scaler", __VA_ARGS__)
#define LOG_LONG(t) __android_log_write(ANDROID_LOG_INFO, "scaler", t) // without LOG's limit of 1,023 characters: the report no longer fitted and lost its last counters
#else
#define LOG_LONG(t) LOG("%s", t)
#define LOG(...) (getenv("SCALER_LOG") ? (void)(fprintf(stderr, "scaler: " __VA_ARGS__), fputc('\n', stderr)) : (void)0)
#endif
// The clean build keeps neither the camera's running commentary nor the debug probes.
#ifdef CLEAN
#define LOG_VERBOSE(...) (false ? (void)LOG(__VA_ARGS__) : (void)0)
#else
#define LOG_VERBOSE(...) LOG(__VA_ARGS__)
#endif
inline const char *from_env(const char *n) { return getenv(n); }

// Commands that are intercepted. Each one has a function with the same name, without "vk".
#define INTERCEPTED(X) \
    X(DestroyDevice) X(CreateImage) X(DestroyImage) X(CreateImageView) X(DestroyImageView) X(CreateFramebuffer) X(DestroyFramebuffer) X(CreateSampler) X(DestroySampler) \
    X(CreateRenderPass) X(CreateRenderPass2) X(CreateShaderModule) X(CreateGraphicsPipelines) X(CreateComputePipelines) X(DestroyPipeline) X(DestroyRenderPass) \
    X(CreateDescriptorSetLayout) X(CreateDescriptorUpdateTemplate) X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(UpdateDescriptorSetWithTemplate) \
    X(BeginCommandBuffer) X(CmdBeginRenderPass) X(CmdBeginRenderPass2) X(CmdBeginRendering) X(CmdEndRenderPass) X(CmdEndRenderPass2) X(CmdEndRendering) \
    X(CmdBindPipeline) X(CmdSetViewport) X(CmdSetScissor) X(CmdSetViewportWithCount) X(CmdSetScissorWithCount) X(CmdPushConstants) X(CmdBindIndexBuffer) \
    X(CmdPushDescriptorSetWithTemplateKHR) X(CmdPushDescriptorSetKHR) X(CmdBindDescriptorSets) \
    X(CmdDraw) X(CmdDrawIndexed) X(CmdDrawIndirect) X(CmdDrawIndexedIndirect) X(CmdDrawIndirectCount) X(CmdDrawIndexedIndirectCount) \
    X(CmdDrawIndirectByteCountEXT) X(CmdDrawMultiEXT) X(CmdDrawMultiIndexedEXT) X(CmdClearAttachments) \
    X(CmdCopyImage) X(CmdBlitImage) X(CmdResolveImage) X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdClearColorImage) X(CmdClearDepthStencilImage) \
    X(CmdCopyImage2) X(CmdBlitImage2) X(CmdResolveImage2) X(CmdCopyBufferToImage2) X(CmdCopyImageToBuffer2) \
    X(CmdBeginQuery) X(CmdEndQuery) X(CmdBeginConditionalRenderingEXT) X(CmdEndConditionalRenderingEXT) \
    X(CmdBeginTransformFeedbackEXT) X(CmdEndTransformFeedbackEXT) \
    X(CreateBuffer) X(DestroyBuffer) X(AllocateMemory) X(FreeMemory) X(BindBufferMemory) X(BindBufferMemory2) X(MapMemory) X(UnmapMemory) X(CmdCopyBuffer)
// Commands that only we use.
#define OURS(X) \
    X(DeviceWaitIdle) X(CreateQueryPool) X(DestroyQueryPool) X(CmdResetQueryPool) X(CmdWriteTimestamp) X(GetQueryPoolResults) X(CmdPipelineBarrier) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateDescriptorPool) \
    X(DestroyDescriptorSetLayout) X(CreatePipelineLayout) X(DestroyPipelineLayout) X(DestroyDescriptorPool) X(DestroyShaderModule) X(CmdDispatch) \
    X(GetBufferMemoryRequirements) X(CreateCommandPool) X(DestroyCommandPool) X(AllocateCommandBuffers) X(EndCommandBuffer) X(CmdExecuteCommands)

struct Real {
#define X(n) PFN_vk##n n;
    INTERCEPTED(X) OURS(X)
#undef X
};
extern Real real;
VkResult need(const VkMemoryAllocateInfo *a, VkDeviceMemory *o); void release_memory(VkDeviceMemory m); // our own memory: whatever is still allocated when the game closes is given back (DestroyDevice)
extern VkDevice device;

// --- switches: one line per piece in settings.txt or TU_ZSR, 0 = off ---
// In the clean build, everything except the level is fixed at compile time: the compiler removes whatever that value leaves unused (probes, traces, old paths and the journal). The release build has no code that writes files
#ifdef CLEAN
#define FIXED static constexpr int
#else
#define FIXED int
#endif
struct Settings {
    int scaler = 0; // the level. 0 = off / passthrough (default); 1 = menus only; 2 = menus + temporal scene reconstruction
    FIXED pixel = 1;     // piece 6, pixel coordinates: in the twin, the shader is told the size of the twin
    FIXED mask = 1;   // piece 5, crisp masks: menus clipped with their own depth or stencil also go at full size
    FIXED borrowed = 1;  // piece 2, borrowed twin: if Eden already has the image at the game's size, that one is used instead of creating another
    FIXED output = 1;    // piece 3, deferred output: what Eden paints every frame and nobody reads is left until somebody asks for it. More than 1: frames it waits before trusting it (tests)
    FIXED reseed = 1; // piece 7, reseed: when an image is upscaled again, whatever was already crisp is kept
    FIXED stencil = 7; // piece 8, known stencil: 1 = what does not look at the game's depth goes at full size, 2 = if the scene cleared it whole and nobody has written, its content is known, 4 = and also if a menu cleared it and it had to be given back
    FIXED picture = 1;    // piece 9: a full-screen video, illustration or caption is not the scene: it goes at full size. 0 = it is treated as an effect
    FIXED neutral = 0;    // piece 4, neutral test: twins of the same size. 1 = just that, to compare with the driver without the scaler; more than 1 = everything is also drawn in both and they are compared every so many frames
    int camera = 1;    // day 2, piece 1, finder: where the game keeps the matrices of the scene
    FIXED sieve = 800;   // day 2, pieces 1 and 2: with more draws than this per frame, only those of half the shaders are looked at; with twice as many, those of a quarter. 0 = all of them
    int bridge = 1;    // day 2, piece 2, bridge: how much the camera has moved, by vote
    int scene = 2;    // default: the history, since 27 December. Day 2, piece 4, split view: 1 = shows the previous frame, already moved, next to the current one (test). Day 3, piece 1, history: 2 = adds up the samples of several frames; it needs scaler_jitter=1
    FIXED trace = 0;     // probe: writes the next so many frames to the log, event by event
    FIXED zones = 1;     // day 4, piece 1: the judgment also looks at how much the surrounding zone fails. Where it hardly fails, more detail is forgiven; where it fails a lot, less
    FIXED light = 1;       // day 4, piece 2: if the light changes in a zone (a flash, a street lamp), what was stored is brought to the current light instead of being thrown away
    FIXED fine = 1;      // day 4, piece 3: sharper while moving, with no extra reads
    FIXED hits = 1;   // day 5, piece 1: where the new samples are more accurate than what was stored, less is forgiven
    FIXED brief = 1;     // day 4, piece 4: if textures are not sharpened in this pass, the draw's data is not looked at
    FIXED counts = 8;   // improvement of piece 4: every how many frames the matches are counted. Counting makes the pass a third more expensive, and it is only a measurement: without the report it is never counted. 1 = every frame, as in the second round
    FIXED timer = 0;     // probe of piece 4: how long the pass takes on the GPU, inside the game
    FIXED stretch = 1;    // day 3, piece 1, round 2: if the game draws the scene in part of its image and then stretches it (L.A. Noire, 720 of 960), the judgment and the history work on the grid it was drawn on, and when shown it is softened a little along that axis, as the game does. 0 = nothing
    int textures = 1;  // day 3, piece 4: the game's textures are read with the detail of 1x. To turn it on with the game open, "live" is needed from the start
    FIXED lod = 100;     // how much of the level the texture loses is given back: 100 = all of it, whatever Eden has reduced
    FIXED vetoes = 1;     // a camera spot is only dropped if it is really late: one that sometimes says something new is not. 0 = as it was until build 6af
    FIXED corner = 1;   // day 8, piece 3: in handheld mode the game draws in a corner of the final image: the scene is reconstructed at that size
    FIXED hud = 1;  // day 8, piece 3: what the game paints with its own textures on top of the scene, in the same image (the crosshair of Splatoon 2 in handheld), jitters with it: otherwise it came out jagged when the frames were joined
    FIXED title = 3;    // day 6, piece 1. +1: a scene of three to seven draws is also valid, if nothing moves; +2: the stencil or depth test of a pass without that image does not count
    FIXED before = 1;     // day 6, piece 2: if the game stretches its scene with a clean copy, how much it really stretches is read from its constant. L.A. Noire draws 720 columns and stretches 719
    FIXED copy = 1;     // day 6, piece 3: if the game copies the screen to another identical image and paints it back, that copy also goes at full size
    FIXED alpha = 1;      // day 6, piece 4: the scene's fourth channel also keeps history. Skyrim leaves the brightness there and uses it to find the edges it smooths
    int noblend = 4; // day 5, piece 4: if the game joins its frames on its own (Xenoblade 2), that blend is removed and we join them, with its jitter. 0 = it is left alone; 1 = with its jitter as is; 2 = plus ours on top; 3 = plus what it lacks to land on the center of every pixel; 4 = plus its own blend stays where something moves by itself or fades out in dots (own.frag)
    FIXED own = 0;      // day 3, piece 3, round 2: if the game already moves its lens (Xenoblade 2), the amount is read and the history uses that jitter instead of ours
    int jitter = 1;   // day 2, piece 3: moves the scene a quarter of a pixel, in four positions
    FIXED diary = 0;    // day 2: records every chunk of the scene in files/scaler (probe)
    FIXED dump = 0;    // day 2: saves that many consecutive frames of the scene, with their depth and their camera (probe)
    FIXED forget = 0;    // day 2: when it changes, the location of the camera is forgotten, to measure how long it takes to come back (probe)
    FIXED bars = 1;   // day 7, piece 4: recognizes the camera of a scene painted between black bars that the game later widens (the captions of L.A. Noire). 0 = as it was until day 6
    FIXED nulls = 1;     // day 7, piece 4: a pass with a null framebuffer is skipped instead of crashing the driver. 0 = as it was until day 6
    FIXED spots = 1;    // day 7, piece 3: at 0.75x the jitter goes through 16 spots, and with the camera still each pixel is renewed when the best sample of the last 16 frames falls on it. At other scales nothing changes
    FIXED remember = 1;  // day 7, piece 2: while a menu holds a full-size depth mask that the small image lacks, only the textures that are a depth are looked at. 0 = all of them are, with the lock, in every draw; +16 = checks that none of the others was needed
    FIXED journal = 0;  // day 7, piece 1: records in files/scaler/journal, second by second, whether the scene comes out reconstructed, and warns when it does not
    FIXED live = 0;      // reads the file again with the game open (tests)
    FIXED report = 0;   // every how many frames the counters are written (tests)
};
extern Settings cfg;
bool read_settings(); // true if the file has changed

// --- counters for the report ---
#define COUNTERS(X) \
    X(presented) X(crisp) X(seedings) X(reseeds) X(not_compared) X(masks_pardoned) X(zbufs_seeded) X(zbufs_known) X(zbufs_remembered) X(returned) X(big_passes) X(small_passes) X(empty_passes) X(raised_midway) X(lowered) \
    X(deferred) X(effects) X(pictures) X(without_blit) X(softened) X(clears_aside) X(copies) X(without_factor) X(read_per_pixel) X(masks) X(masks_returned) X(coords) X(storage) X(doubts) X(in_time) X(freed) X(borrows) X(owned) X(sentinels) X(vetoed_n) X(MB_own) X(outputs_recorded) X(paints) X(outputs_dropped) X(outputs_lost) X(neutrals) X(neutrals_different) X(neutrals_pixels) X(neutrals_levels) \
    X(journal_ns) X(null_framebuffers) X(huds) X(with_spots) X(with_bars) X(tex_slow) X(tex_changing) X(tex_tried) X(draws_3d) X(sparse_n) X(from_far) X(chunks) X(with_bridge) X(no_bridge) X(inherited) X(late_batches) X(own_batches) X(blends_seen) X(blends_removed) X(blends_left) X(own_read) X(own_still) X(shot_cuts) X(still_n) X(only_rotate) X(pass_prepass_us) X(pass_zones_us) X(pass_light_us) X(pass_blend_us) X(camera_us) X(camera_stopped_us) X(cam_copy_us) X(cam_name_us) X(cam_look_us) X(cam_cut_us) X(cam_clock_us) X(cam_copies) X(cam_names) X(cam_rests) X(scenes) X(scenes_without) X(per_pixel) X(looked) X(mismatch) X(mismatch_still) X(leaves_screen) X(lens_reviews) X(lens_blocks) X(lens_blind) X(lens_cameras) X(lens_moved) X(jittered) X(second_spot) X(single_image) X(timer_one_us) X(timer_one) X(timer_turning_us) X(timer_turning) X(timer_still_us) X(timer_still) X(timer_other_us) X(timer_other) X(jitter_us) X(jitter_looks) X(jitter_draws) X(jitter_pipes) X(tex_data) X(tex_sharpened) X(tex_views) X(tex_by_hand) X(tex_samplers) X(tex_us) X(tex_wait_us) X(tex_excess) X(tex_excess_us) X(light_photos) X(light_zones) X(light_1) X(light_4) X(light_21) X(light_201) X(zones_looked) X(zones_failure) X(few_enter) X(pardoned) X(few_leave) X(measures) X(before_nonzero) X(copies_out) X(copies_back)
struct Counters {
#define X(n) std::atomic<long> n{0};
    COUNTERS(X)
#undef X
};
extern Counters stats;
