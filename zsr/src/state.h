// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// What the scaler knows about the game's Vulkan objects, about the twins and about each command list.
#pragma once
#include "base.h"
#include <climits>

constexpr int MAX_ATTACHMENTS = 9, MAX_VIEWPORTS = 16;

// --- the game's objects, recorded when created ---
struct Image { VkImageCreateInfo ci; std::vector<VkFormat> formats; long painted = -9; /* in which frame it was last opened to be painted on (day 5, piece 4) */ float part_w = 0, part_h = 0; /* the viewport of the last thing painted on it, if it did not fill it (day 8, piece 3) */ bool drawn = false; /* the GPU has drawn on it, or it is a copy of a drawn one: it may be the scene */ bool other = false; /* some view with another format can read it: the history cannot be stored with a curve */ }; // only the ones that can have a twin
struct View { VkImage image; bool candidate; VkImageViewType type; VkFormat format; VkComponentMapping channels; VkImageSubresourceRange zone; VkImageUsageFlags usage; uint32_t w = 0, h = 0; };
struct Pass {
    uint32_t n = 0;                              // attachments
    int z = -1;                                  // which one is the depth
    bool simple = false;                         // one color and, at most, its depth, all in GENERAL: it can be moved to the twin
    bool reloads = true;                           // everything is loaded and stored: it can be split in two without losing anything
    bool deferrable = false;                      // a single color, stored whole and ending in GENERAL: it can be done later
    VkAttachmentDescription attachment[2]{};
    VkAttachmentReference color{}, depth{};
    std::vector<VkSubpassDependency> dependencies;
};
struct SamplerInfo { VkSampler soft; }; // a nearest-neighbor sampler, and the same one but bilinear
struct Framebuffer { VkRenderPass pass; uint32_t w, h, layers, n; VkImageView view[MAX_ATTACHMENTS]; VkImage image[MAX_ATTACHMENTS]; };
struct Pipe {
    int uses = 3;           // 1 = depth, 2 = stencil
    int writes = 3;       // which of the two it can change
    int looks = 3;          // which ones what is seen or written depends on
    bool covers = false;     // opaque: it neither blends, nor discards, nor leaves channels unwritten
    bool coords = true; // the shader works with the position of the pixel in the image
    bool textures = true;  // some shader reads images
    int convention = 3;      // the depth, according to Eden: 1 = from -1 to 1; 2 = from 0 to 1; 3 = it does not say, which in Vulkan is from 0 to 1
    uint64_t by_hand = ~0ull; // which bindings its shaders read with a level chosen by hand: nothing can be subtracted from those. The last bit stands for all of them from 63 on
    bool repeats = true;    // some shader reads the same texture more than once, or with an offset: if the image grew, its effect would shrink (day 6)
    bool reads_pixel = true; // some shader reads textures per pixel: only the size it expects will do
};
struct Template {
    struct Entry { uint32_t slot, element, n; VkDescriptorType type; size_t start, step; VkShaderStageFlags stages = 0; };
    std::vector<Entry> images, blocks; // the constant blocks, only for the camera
    size_t bytes = 0;                       // what the data takes
    struct Vertex { uint32_t start, slot; } vertex[24]; int vertices = 0; // where in that data each block read by the vertices is: the only thing the camera looks at in every draw
    VkPipelineBindPoint point{};
};
struct Descriptor { uint32_t slot, element; VkDescriptorType type; VkDescriptorImageInfo info; };
struct Block { VkBuffer b; VkDeviceSize o, t; uint32_t slot; };
struct RawBlocks { VkDescriptorSet s{}; int n = 0; Block b[24]; }; // the constant blocks the vertices of the next draw are going to read
struct SetLayout { struct Slot { uint32_t slot; VkDescriptorType type; uint32_t n; VkShaderStageFlags stages; }; std::vector<Slot> slots; bool copyable = true; };
struct DescSet { VkDescriptorSetLayout layout{}; std::vector<Descriptor> images; };

// --- twins ---
enum class Role { Final, Screen, Copy }; // Copy: the game leaves the screen there to paint it back (day 6, piece 3)
struct Receipt { // how the small one was left when the twin was given back to it (piece 7)
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView small{}, copy{}, big{};
    VkDescriptorPool pool{};
    VkDescriptorSet dset{};
    long MB = 0;
    bool list = false, valid = false, impossible = false, with_scratch = false;
};
struct Big {
    Receipt receipt;
    VkImage image{};
    VkDeviceMemory memory{};
    uint32_t w = 0, h = 0;
    bool ready = false, impossible = false;
    bool borrowed = false; // it belongs to Eden: neither created nor destroyed
    long MB = 0;
    VkFormat srgb{};      // day 5: stored in sRGB. The game reads it with this format, and gets the same values as in its own
    std::unordered_map<VkImageView, VkImageView> views;
    std::unordered_map<VkFramebuffer, VkFramebuffer> framebuffers;
};
struct Twin {
    VkImage image{}; // the small one
    uint32_t w = 0, h = 0;
    Role role{};
    Big big;
    float factor = 0;     // how much Eden has reduced it; 0 = not known yet
    bool leads = false;   // the good content is in the big one
    long read_inside = LONG_MIN / 2; // last frame in which somebody read it per pixel where it could not be copied
    bool mirrored = false; // and the small one is already its reduced copy
    bool came_back = false;  // the small one holds something that came from the twin and the game has not covered again
    int times = 0;         // seedings since the game covered the whole image
    bool to_cover = false; // it has been upscaled again and the game has not covered the whole image yet
    long upscaled = -1;    // in which frame it was last upscaled again
    int wasted = 0;      // times in a row that, after upscaling again, the game has covered it whole: comparing would have saved nothing
    bool dirty = false;   // the borrowed one holds something of ours that Eden has not written over
    long corner = LONG_MIN / 2; // last frame in which the game presented its scene in a corner of this image: that is handheld mode
    bool twice = false;   // neutral test: everything drawn in the twin has also been drawn in the small one
    long usage = 0;         // last frame in which it was drawn at full size
    // to know whether the Screen one only gets another one blitted into it
    int draws = 0, draws_before = 0, n_reads = 0;
    VkImage read_image{};
    // to know when to go up: streaks of draws that need the small one
    long frame = -1, no_raise_until = 0;
    long vetoed = 0;      // until which frame the copy of the screen cannot go at full size
    bool finished = false; // the game has already blitted it: whatever it draws next on it belongs to another frame
    bool gets_blitted = false; // that blit has been seen and has not been missing in three presents: it can be waited for
    int unblitted = 0; // frames in a row that the game has drawn on it and not blitted it
    int streaks = 0, frame_draws = 0, step_downs = 0, history[8]{}, n_history = 0;
    bool in_streak = false;
};

// --- command list being recorded ---
enum class PassState { None, Foreign, Present, Held, Small, Big };
struct alignas(64) List {
    // What is looked at in every draw goes here together, in two cache lines: Eden empties the core's cache between one draw and the next, and every line that has to be brought in has a cost (day 3, piece 3)
    VkCommandBuffer c{};
    VkPipeline pipe{};
    VkPipeline asked{};              // the jitter: the last pipeline asked about, and
    bool asked_looks = false;         // whether it uses the depth
    bool jitter_set = false;                // the viewport that is set is ours
    bool clipped = false;               // and the scissor that is set keeps the jittering scene inside its viewport
    bool outside = false, sieved = false;  // the next draw is not of the scene, or its block is not a camera
    bool follows = false;                   // the scene draws with a depth something is known about: check whether it writes
    bool first = false;                 // the next draw is the first of a pass that may be the game's blend (day 5, piece 4)
    bool query_waits = false;         // in a foreign pass: the query is not opened until there is something to count, and meanwhile the pass can be split
    PassState pstate = PassState::None;
    uint32_t mark = 0;
    float factor = 0;                     // Eden's constant at byte 24, and
    float placed = 0;                     // the one that is set now: its own, or 1 while drawing in the twin (piece 6)
    uint64_t start = 0;                   // the draw in progress, if it uses indices: which one it starts at and which vertex it adds. 0 = no indices
    const struct RawBlocks *raw = nullptr;
    Twin *g = nullptr;
    struct Output *output = nullptr;      // the open pass has not been emitted: it is being recorded
    uint32_t n = 0, w = 0, h = 0;
    int z = -1;
    uint32_t viewports = 0;
    int n_reads = 0;                       // how many candidate images the next draw reads
    // open pass (classic render pass or Vulkan 1.3 dynamic rendering)
    bool is_dynamic = false;
    VkRenderPassBeginInfo begin_info{};
    VkRenderingInfo dyn_info{};
    VkRenderingAttachmentInfo dyn_colors[MAX_ATTACHMENTS]{};
    VkRenderingAttachmentInfo dyn_color{};
    VkRenderingAttachmentInfo dyn_depth{};
    VkRenderingAttachmentInfo dyn_stencil{};
    bool has_dyn_depth = false, has_dyn_stencil = false;
    VkImageView small_color_view = VK_NULL_HANDLE;
    VkImageView small_depth_view = VK_NULL_HANDLE;
    VkClearValue clears[MAX_ATTACHMENTS]{};
    VkImage image[MAX_ATTACHMENTS]{};
    bool reloads = false;                   // it can be split
    bool simple = false;                  // it can be reopened with other loads
    bool storez = false; // the depth opens and closes as is: neither cleared nor thrown away
    bool clean = false, clearz = false; // the game asks to clear when opening
    bool done = false, donez = false;   // what the pass asks for when opening is already done, in color and in depth
    bool done_twice = false;             // neutral test: the same, in the small one
    bool wants_zbuf = false;            // the mask is going to be cleared in the pass about to open
    int seed_kind = 0;                      // what the draw writes without looking: first, what the small one has must be taken to the big mask (piece 8)
    VkPipeline seen{};                   // the last pipeline checked for that, and
    int seen_writes = 0;                // what it writes
    bool zbuf_live = false;              // the full-size pass carries the menu's mask: it is loaded and stored
    VkImage read_image[8]{};                   // candidate images read by the next draw
    // state set by the game that survives the passes
    VkPipeline compute_pipe{};
    struct { VkBuffer b{}; VkDeviceSize o{}; VkIndexType t{}; } indices; // when one of our lists runs inside the game's, the indices are lost
    VkViewport viewport[MAX_VIEWPORTS]{};
    VkRect2D scissor[MAX_VIEWPORTS]{};
    uint32_t scissors = 0;
    bool viewports_dynamic = false; // set with dynamic count > MAX_VIEWPORTS: we do not know how to restore them
    bool used_viewport_count = false;
    bool used_scissor_count = false;
    VkPipelineLayout playout{};      // what Eden set it with
    VkShaderStageFlags stages = 0;
    // the last thing the game has set, for the deferred output
    struct PushConst { // constants: by chunks, with the turn they were set in
        struct Chunk { VkPipelineLayout playout; VkShaderStageFlags stages; uint32_t start, bytes, turn; uint8_t data[128]; } chunk[16];
        int n; uint32_t turn; bool doubtful;
    } pushc{};
    struct { VkPipelineLayout playout; uint32_t first; VkDescriptorSet game, placed; } bound{}; // if there is a single set
    // query, conditional draw and vertex capture
    struct Query { enum { Open, Pending, Cut } how; VkQueryPool pool; uint32_t i; VkQueryControlFlags f; };
    std::vector<Query> queries;
    struct { bool active, inside, pending; VkConditionalRenderingBeginInfoEXT info; } conditional{};
    int vertex_capture = 0;
    struct { int reads = 0, n = 0; uint32_t returns = 0; VkImage read_image[16]{}, new_one[4]{}; int nb = 0; Block block[6]{}; bool from_final = false; } blend; // what that draw reads; and, if it is the blend, what has to be copied on top when closing
    RawBlocks blocks; // the descriptors of the next draw (camera)
    bool null_ = false;     // the open pass has a null framebuffer: nothing is passed to the driver
    bool source = false;   // the open pass draws on an image the scene came from recently
    int reading_n = -1; VkImageView reading[8]; // in it: of the last things given to it to read, those the game could have drawn. -1 = not known
    bool corner = false;  // day 8, piece 3: it does not reach all of it, but it does reach a part with the same shape, from the corner. In handheld mode the game draws 1280 x 720 in a corner of an image of 1920 x 1080, and Eden shows only that
    bool whole = false;   // what is about to be drawn reaches the whole image. It does not need to be opaque: Zelda paints its scene with blending
    struct { VkImage image{}; Big *per = nullptr; } change; // this one is read from ours (day 2, piece 4)
    struct { VkDescriptorUpdateTemplate t{}; VkPipelineLayout y{}; uint32_t s = 0; std::vector<uint8_t> d; } pushed; // the last descriptors, to be able to set them again
};

extern std::mutex mtx; // protects everything that follows
extern std::unordered_map<VkImage, Image> images;
struct ZBuffer { // the game's depth
    uint32_t w, h;
    bool copyable;
    int knows = 0;                      // 1 = depth, 2 = stencil: it was cleared whole and nobody has written since (piece 8)
    VkClearDepthStencilValue value{};  // with what
    VkFormat format = VK_FORMAT_UNDEFINED;
};
extern std::unordered_map<VkImage, ZBuffer> zbufs;
extern std::unordered_map<VkImageView, View> views;
extern std::unordered_map<VkRenderPass, Pass> passes;
extern std::unordered_map<VkFramebuffer, Framebuffer> framebuffers;
extern std::unordered_map<VkSampler, SamplerInfo> samplers;
extern std::unordered_map<VkPipeline, Pipe> pipes; extern std::atomic<uint32_t> dead_pipes; // how many have been destroyed: the driver repeats numbers
extern std::unordered_map<VkDescriptorUpdateTemplate, Template> templates;
extern std::unordered_map<VkDescriptorSetLayout, SetLayout> layouts;
extern std::unordered_map<VkDescriptorSet, DescSet> dsets;
extern std::unordered_map<VkImage, Twin *> twins;
extern std::unordered_map<VkImage, bool> screens; // true = of the screen; false = the one copied into it
extern std::atomic<int> leading;                     // how many twins are leading
#ifdef CLEAN
constexpr int trace_left = 0;
#else
extern int trace_left; // probe: how many frames are left to log, event by event (scaler_trace)
#endif
#define TRACE(...) (trace_left > 0 ? (void)LOG("trace " __VA_ARGS__) : (void)0)
extern long frame;
// Day 4, piece 4: Eden says in each pass how much it has reduced it. If it has been saying "nothing" for a while, there is nothing to reconstruct and the camera rests; as soon as a reduced pass arrives, it comes back
extern std::atomic<long> reduced, whole; // the last frame in which it said one thing and the other
extern std::atomic<bool> awake, aside; // aside: it rests because the game already joins the frames by itself. The passes are reduced there, and that is no reason to wake it up
inline bool camera_running() { return cfg.camera && awake.load(std::memory_order_relaxed); }
inline void note_factor(float f) {
    std::atomic<long> &q = f > 1.01f ? reduced : whole; if (q.load(std::memory_order_relaxed) == frame) return;
    q.store(frame, std::memory_order_relaxed); if (f > 1.01f && !awake.load(std::memory_order_relaxed) && !aside.load(std::memory_order_relaxed)) awake.store(true, std::memory_order_relaxed);
}

template <class M, class K> auto *lookup(M &m, K k) {
    auto i = m.find(k);
    return i == m.end() ? nullptr : &i->second;
}
inline Twin *twin(VkImage i) {
    auto g = lookup(twins, i);
    return g ? *g : nullptr;
}
List &list(VkCommandBuffer c);
// Is there anything to look at? With the scaler turned off on the fly, only while some twin is still leading.
inline bool watching() { return cfg.scaler || cfg.output || cfg.live || leading.load(std::memory_order_relaxed) > 0; }

// --- twin.cpp. All with the lock held ---
void barrier(VkCommandBuffer c);
void note_bridge(long n, const float *e, int how_many, bool found, bool still, int stretch); // only with the diary: the numbers the frame was made with, to redo it on the PC
VkDescriptorSet bind_set(List &l, VkPipelineBindPoint b, VkDescriptorSet s); // the game's, or a copy of ours with the twins that are leading
VkDescriptorSet dset_with(List &l, VkDescriptorSetLayout layout, const std::vector<Descriptor> &d); // a set of ours with those images, or with their twins if they are leading
void release(Big &g);
void restore_game(List &l, VkImage reads, Big *this_one); // after a pass of ours: what the game had set and, if needed, make it read another image instead of its own
void forget_image(VkImage i);
void forget_view(VkImageView v);
void forget_framebuffer(VkFramebuffer f);
void forget_pass(VkRenderPass r);

// --- mask.cpp ---
// Depth and stencil of the size of the twin. Piece 1 only attaches it to the pass, without reading or storing it: without it the game's pipelines are not valid.
// Piece 5 really uses it: it is valid in the area the menu has cleared, the only one that surely does not belong to the scene.
struct Mask {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    VkImageAspectFlags aspects = 0;
    uint32_t w = 0, h = 0, pw = 0, ph = 0; // its size and that of the small one it matches
    long MB = 0;
    bool ready = false; long wait = 0; // there was no memory: it is not requested again until that frame
    struct { VkRect2D zone{}; bool flat = false; } valid[2]; // by aspect: where it is valid, in pixels of the small one, and whether it has only been cleared
    VkClearDepthStencilValue value{};
    bool owes = false; // it holds something the small one does not
};
Mask *mask_of(VkImage z, VkFormat f, uint32_t w, uint32_t h, uint32_t pw, uint32_t ph);
void forget_masks(VkImage z);
extern std::atomic<int> owing, menus; // big masks with something the small one lacks; depths with an area of the menu
bool empty_zone(const VkRect2D &a);
bool zone_inside(const VkRect2D &a, const VkRect2D &b);
bool any_valid(const Mask &m);
bool valid_at(const Mask &m, int uses, const VkRect2D &zone);
void prepare_mask(VkCommandBuffer c, Mask &m);
void clear_mask(Mask &m, int aspects, const VkRect2D &zone, const VkClearDepthStencilValue &v);
void write_mask(Mask &m, int aspects);
void flush_masks(VkCommandBuffer c, VkImage z); // the small one is going to be used: it is given whatever it lacks and the big ones stop being valid
bool owes_mask(VkImage z);
bool overwrites_mask(VkImage z, int aspects, const VkRect2D &zone); // clearing that area would make it forget another one the small one does not have yet
// area the menu has cleared in the game's depth since the last time the scene used it
void record_clear(VkImage z, int aspects, const VkRect2D &zone);
bool is_menus(VkImage z, int uses, const VkRect2D &zone);
void is_scenes(VkImage z);
void pardon_masks(VkImage z, int aspects);
void seed_mask(VkCommandBuffer c, Mask &m, VkImage z, int need);
void record_known(VkImage z, int aspects, const VkRect2D &zone, const VkClearDepthStencilValue &v, bool sure);
void forget_known(VkImage z, int aspects = 3);
bool create_image(const VkImageCreateInfo &ci, VkImage &i, VkDeviceMemory &m, VkDeviceSize *bytes = nullptr);

// --- output.cpp ---
void restore_state(List &l); // pipeline, viewports, constants and set

// --- reseed.cpp ---
void store_receipt(List &l, Twin &g);
bool reseed(List &l, Twin &g, bool soft);
void forget_receipt(Receipt &r);

// --- camera.cpp ---
struct Path { // how much the camera has moved since another chunk of the scene
    long n = -1, before = -1;      // which chunk this is about and which one it is compared with
    long photo = LONG_MIN / 2;     // when it finished being drawn
    VkImage final{};              // which final image it enters
    bool valid = false;            // there is a bridge, and the two share at least half a screen
    bool rotates = false, still = false; // near and far things move alike; nothing moves
    double p[3][4]{}, a = 0, b = 0; // from (x*w, y*w, w) now to the same thing before; and the depth: z = a*w + b
    int convention = 2;             // 1 = the depth goes from -1 to 1
    VkImage z{}; uint32_t w = 0, h = 0; VkViewport v{}; // where it was drawn
    float tx = 0, ty = 0;         // the jitter it had, in pixels of the viewport
    bool foreign = false;           // and it includes the game's: it may be zero on one axis, and it is still jitter
};
const Path &camera_path();
// textures.cpp
extern thread_local List *open_list; // the list in which this thread opened the last pass
void texturas_sampler(VkSampler s, const VkSamplerCreateInfo &c, const VkAllocationCallbacks *a);
void texturas_forget(VkSampler s, const VkAllocationCallbacks *a);
void texturas_forget(VkImageView v);
void texturas_template(VkDescriptorUpdateTemplate t, const Template &p);
struct Review { const void *data; uint32_t owns = 0, zbufs = 0; bool all = false; const uint16_t *at = nullptr; uint32_t bytes = 0; }; // the data of a draw with its samplers already changed; own: in which of the places in at[] there is an image the game can draw on; all: the template has no more images than those
void texturas_pipe(VkPipeline p);
Review texturas_review(const List &l, VkDescriptorUpdateTemplate t, const void *data, bool looks);
void camera_notify(List &l, VkDescriptorUpdateTemplate t);
void camera_push(List &l, VkDescriptorUpdateTemplate t, const void *data);
void camera_template(VkDescriptorUpdateTemplate t, const Template &p);
void camera_fill(VkDescriptorSet s, VkDescriptorUpdateTemplate t, const void *data);
void camera_bind(List &l, VkDescriptorSet s);
void camera_draw(List &l, uint32_t vertices);
void camera_shake(List &l, uint32_t vertices); void camera_source(VkImage i); bool camera_is_source(VkImage i); bool only_textures(const List &l); bool camera_with_part(const List &l);
void camera_clip(List &l);
void pipe_born(VkPipeline p, bool born); // or dies; with the lock held
void camera_in_final(List &l);
void camera_present();
void camera_cut(const char *per);

// --- scene.cpp ---
long scene_stored(); // which chunk the stored image belongs to, or -1
int scene_mode();
bool scene_quarters(); /* the output is exactly 4/3 of the scene: at 0.75x */ void journal_frame(const List &l); void journal_close(); bool camera_aside(); // day 7: the journal, and whether the scaler is stepping aside because the game joins its frames
bool camera_foreign();     // the game already moves the lens on its own
long camera_with_own();  // the last frame in which the camera was followed and the game's jitter was read
inline bool reads_own();
bool scene_alive();     // somebody is going to join the frames
int scene_side();      // how many output pixels there are in each scene sample, across: 2 or 3
void scene_not_entering(List &l, const Twin &g);
void scene_enter(List &l, Twin &g);
bool scene_seeding(List &l, Twin &g);
void scene_forget(VkImage i); void scene_release_old();
void scene_forget_view(VkImageView v);

// --- copy.cpp --- (day 6)
struct Copier { uint32_t slot = 0; int n = 0; struct Term { uint32_t slot, start; bool product; } stats[8]; Term scale[2]; }; // a program that only copies; and the constants it adds or multiplies, which have to be 0 or 1
bool copy_examine(const uint32_t *p, size_t n, Copier &o);
void copy_module(VkShaderModule m, const Copier *o);
void copy_pipe(VkPipeline p, const VkGraphicsPipelineCreateInfo &c); void copy_forget_pipe(VkPipeline p);
void copy_paint(VkImage i);                         // somebody is going to write to that image
void copy_stretch(List &l);                         // first draw of a foreign pass the size of the scene
void copy_final(List &l, bool alone);               // each draw in the final image: if it is the game's edge smoothing, where it reads from is recorded
struct Stretch { float width = 0, height = 0; };         // what part of an image has been stretched
Stretch copy_measured(VkImage i);                      // the one that was stretched to get to this one
bool covers_all(const List &l); bool covers_corner(const List &l); void copy_out(List &l, VkImage from, VkImage a); // twin.cpp
bool camera_reads(const Block &b, uint32_t start, float &o);
// --- noblend.cpp ---
void blend_begin(List &l);
void blend_on_read(List &l, VkDescriptorUpdateTemplate t, const void *data);
void blend_on_draw(List &l, uint32_t vertices);
void blend_finish(List &l);
bool camera_jitter(float &x, float &y);
bool scene_merge(List &l, const Image &m); // the game's blend where something moves by itself, and what was just drawn everywhere else (scene.cpp)
bool blend_seen();
bool blend_removed();
inline bool reads_own() { return cfg.own || blend_seen(); }

// --- neutral.cpp ---
void neutral_check(List &l);
void neutral_poison(List &l, VkImage i);

// --- output.cpp ---
extern std::atomic<int> pending_n, on_trial, on_trial_readable; // outputs recorded and not painted; images being watched to see whether somebody reads them
extern std::atomic<bool> urgent;
bool begin_output(List &l, const Framebuffer &m, const Pass &p, const VkRenderPassBeginInfo *b, VkSubpassContents c); // true if the pass is recorded
bool begin_output_dyn(List &l, const VkRenderingInfo *b, VkImage img, uint32_t w, uint32_t h);
bool record_clear(List &l, uint32_t n, const VkClearAttachment *a, uint32_t m, const VkClearRect *r);
bool record_draw(List &l, uint32_t n, uint32_t i, uint32_t v, uint32_t f);
void release_output(List &l);
void finish_output(List &l);
void look_at_outputs(List &l, uint32_t n, const VkImage *im, bool writes);
void veto_output(VkImage i);
void late_outputs(List &l);
void forget_outputs(uint64_t what);
void recount();

// --- clean state reset on DestroyDevice / CreateInstance ---
void reset_resources();
void reset_twin();
void reset_masks();
void reset_reseed();
void reset_scene();
void reset_output();
void reset_camera();
void reset_textures();
void reset_copy();
void reset_noblend();
void reset_neutral();
