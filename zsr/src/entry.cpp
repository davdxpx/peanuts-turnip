// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Companion entry point: Turnip lazy-loads libturnip_zsr.so via zsr_wrap_gipa when TU_ZSR or settings enable it.
// Also exports HMI as an optional standalone HAL fallback wrapping vulkan.ad0xxx.so.
#include "state.h"
#include <algorithm>
#include <ctime>
#include <dlfcn.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>

Real real;
VkDevice device = VK_NULL_HANDLE;
Settings cfg;

#define DRIVER "vulkan.ad0xxx.so"

static void set_level(Settings &n, int v) {
    n = Settings{};
    n.scaler = v;
    if (v == 1) n.camera = n.bridge = n.jitter = n.scene = n.textures = n.noblend = 0;
}

#ifdef CLEAN
#define TEST_KEYS(X)
#else
#define TEST_KEYS(X) \
    X("mask", mask) X("pixel", pixel) X("borrowed", borrowed) X("720", output) X("neutral", neutral) X("reseed", reseed) X("stencil", stencil) X("picture", picture) \
    X("camera", camera) X("bridge", bridge) X("jitter", jitter) X("own", own) X("noblend", noblend) X("title", title) X("corner", corner) X("hud", hud) X("vetoes", vetoes) X("before", before) X("copy", copy) \
    X("alpha", alpha) X("scene", scene) X("stretch", stretch) X("counts", counts) X("zones", zones) X("light", light) X("fine", fine) X("brief", brief) X("hits", hits) X("timer", timer) \
    X("diary", diary) X("sieve", sieve) X("lod", lod) X("textures", textures) X("dump", dump) X("trace", trace) X("forget", forget) X("live", live) X("remember", remember) \
    X("spots", spots) X("nulls", nulls) X("bars", bars) X("report", report) X("log", journal)
#endif

static int parse_tu_zsr(const char *val) {
    if (!val || !*val) return -1;
    if (!strcmp(val, "true") || !strcmp(val, "on") || !strcmp(val, "TRUE") || !strcmp(val, "ON")) return 1;
    if (!strcmp(val, "false") || !strcmp(val, "off") || !strcmp(val, "FALSE") || !strcmp(val, "OFF")) return 0;
    char *end = nullptr;
    long v = strtol(val, &end, 10);
    if (end == val) return -1;
    return std::clamp((int)v, 0, 2);
}

static std::string my_folder() {
    Dl_info i;
    if (!dladdr((void *)my_folder, &i) || !i.dli_fname) return "";
    const std::string s = i.dli_fname;
    auto pos = s.rfind('/');
    return pos == std::string::npos ? "" : s.substr(0, pos + 1);
}

static long long has_read = -1;
static std::string last_tu_zsr;

bool read_settings() {
    const std::string of_zip = my_folder() + "scaler.txt";
    const char *file_path = nullptr;
    struct stat s{};
#ifndef CLEAN
    const char *own_one = getenv("SCALER_SETTINGS");
    const char *tests = "/data/local/tmp/scaler/settings.txt";
    const char *own_ = "/storage/emulated/0/Download/TurnipZ/settings.txt";
    if (own_one && !stat(own_one, &s)) file_path = own_one;
    else if (!stat(tests, &s) && !access(tests, R_OK)) file_path = tests;
    else if (!stat(own_, &s) && !access(own_, R_OK)) file_path = own_;
#endif

    struct stat sz{};
    const long long zip_time = !stat(of_zip.c_str(), &sz) ? (long long)sz.st_mtim.tv_sec * 1000000000LL + sz.st_mtim.tv_nsec : 0;
    const long long user_time = file_path ? (long long)s.st_mtim.tv_sec * 1000000000LL + s.st_mtim.tv_nsec : 0;
    const long long wall_time = zip_time ^ (user_time * 0x9e3779b9LL);

    const char *tu_zsr_raw = getenv("TU_ZSR");
    const std::string tu_zsr_str = tu_zsr_raw ? tu_zsr_raw : "";
    if (wall_time == has_read && tu_zsr_str == last_tu_zsr) return false;
    has_read = wall_time;
    last_tu_zsr = tu_zsr_str;

    Settings n;
    n.scaler = 0; // default OFF unless explicitly enabled
    std::string said_by;
    const int tu_zsr = parse_tu_zsr(tu_zsr_raw);

    // Two rounds: first the level, then per-piece overrides in non-CLEAN builds.
    for (int lap = 0; lap < 2; lap++) {
        for (const char *r : {of_zip.c_str(), file_path}) {
            FILE *f = r ? fopen(r, "r") : nullptr;
            if (!f) continue;
            char line[600], k[64];
            int v;
            while (fgets(line, sizeof line, f)) {
                if (sscanf(line, "%63[a-z0-9_]=%d", k, &v) != 2) continue;
                const char *c = !strncmp(k, "scaler", 6) ? k + 6 : nullptr;
                if (!c) continue;
                if (!*c) {
                    if (!lap) set_level(n, std::clamp(v, 0, 2));
                    continue;
                }
                if (!lap || *c++ != '_') continue;
                if (false) {}
#define X(key, field) else if (!strcmp(c, key)) n.field = v;
                TEST_KEYS(X)
#undef X
                else continue;
                said_by += std::string(" ") + c + "=" + std::to_string(v);
            }
            fclose(f);
        }
        if (lap == 0 && tu_zsr >= 0) {
            set_level(n, tu_zsr);
        }
    }
    cfg = n;
    LOG("settings from %s (TU_ZSR=%s): scaler=%d%s",
        file_path ? file_path : "defaults",
        tu_zsr_raw ? tu_zsr_raw : "<unset>",
        cfg.scaler,
        said_by.c_str());
    return true;
}

void end_of_frame() {
    if (cfg.report > 0 && frame % cfg.report == 0) {
        static timespec before;
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        double s = t.tv_sec - before.tv_sec + (t.tv_nsec - before.tv_nsec) * 1e-9;
        before = t;
        std::string x;
#define X(n) if (long v = stats.n) x += std::string(" " #n "=") + std::to_string(v);
        COUNTERS(X)
#undef X
        char k[80];
        snprintf(k, sizeof k, "report %ld, scaler=%d, %.1f FPS:", frame, cfg.scaler, s > 0 ? cfg.report / s : 0.0);
        x = k + x;
        LOG_LONG(x.c_str());
    }
    if (cfg.live && frame % 15 == 0) read_settings();
}

// ---------------------------------------------------------------- function tables

#define X(n) std::remove_pointer_t<PFN_vk##n> n;
INTERCEPTED(X)
#undef X
struct Function { const char *name; PFN_vkVoidFunction ours; PFN_vkVoidFunction *own; };
static const Function TABLE[] = {
#define X(n) {"vk" #n, (PFN_vkVoidFunction)n, (PFN_vkVoidFunction *)&real.n},
    INTERCEPTED(X)
#undef X
#define OTHER(name, n) {"vk" name, (PFN_vkVoidFunction)n, (PFN_vkVoidFunction *)&real.n},
    OTHER("CreateRenderPass2KHR", CreateRenderPass2) OTHER("CmdBeginRenderPass2KHR", CmdBeginRenderPass2) OTHER("CmdEndRenderPass2KHR", CmdEndRenderPass2)
    OTHER("CmdBeginRenderingKHR", CmdBeginRendering) OTHER("CmdEndRenderingKHR", CmdEndRendering)
    OTHER("CmdSetViewportWithCountEXT", CmdSetViewportWithCount) OTHER("CmdSetScissorWithCountEXT", CmdSetScissorWithCount)
    OTHER("CmdDrawIndirectCountKHR", CmdDrawIndirectCount) OTHER("CmdDrawIndexedIndirectCountKHR", CmdDrawIndexedIndirectCount)
    OTHER("CreateDescriptorUpdateTemplateKHR", CreateDescriptorUpdateTemplate) OTHER("UpdateDescriptorSetWithTemplateKHR", UpdateDescriptorSetWithTemplate)
    OTHER("CmdPushDescriptorSetWithTemplate", CmdPushDescriptorSetWithTemplateKHR) OTHER("CmdPushDescriptorSet", CmdPushDescriptorSetKHR)
    OTHER("BindBufferMemory2KHR", BindBufferMemory2) OTHER("CmdCopyImage2KHR", CmdCopyImage2) OTHER("CmdBlitImage2KHR", CmdBlitImage2) OTHER("CmdResolveImage2KHR", CmdResolveImage2)
    OTHER("CmdCopyBufferToImage2KHR", CmdCopyBufferToImage2) OTHER("CmdCopyImageToBuffer2KHR", CmdCopyImageToBuffer2)
#undef OTHER
};

static PFN_vkGetInstanceProcAddr su_gipa = nullptr;
static PFN_vkGetDeviceProcAddr su_gdpa = nullptr;
static PFN_vkCreateDevice real_CreateDevice = nullptr;
static PFN_vkDestroyInstance real_DestroyInstance = nullptr;
static VkInstance current_instance = VK_NULL_HANDLE;
static std::mutex gate;

static const Function *in_table(const char *n) {
    for (auto &f : TABLE) if (!strcmp(f.name, n)) return &f;
    return nullptr;
}

static void loads_all(VkDevice d) {
    if (!su_gdpa || !d) return;
#define X(n) if (auto *p = su_gdpa(d, "vk" #n)) real.n = (PFN_vk##n)p;
    INTERCEPTED(X) OURS(X)
#undef X
    if (!real.CmdBeginRendering) real.CmdBeginRendering = (PFN_vkCmdBeginRendering)su_gdpa(d, "vkCmdBeginRenderingKHR");
    if (!real.CmdEndRendering) real.CmdEndRendering = (PFN_vkCmdEndRendering)su_gdpa(d, "vkCmdEndRenderingKHR");
    if (!real.CreateRenderPass2) real.CreateRenderPass2 = (PFN_vkCreateRenderPass2)su_gdpa(d, "vkCreateRenderPass2KHR");
    if (!real.CmdBeginRenderPass2) real.CmdBeginRenderPass2 = (PFN_vkCmdBeginRenderPass2)su_gdpa(d, "vkCmdBeginRenderPass2KHR");
    if (!real.CmdEndRenderPass2) real.CmdEndRenderPass2 = (PFN_vkCmdEndRenderPass2)su_gdpa(d, "vkCmdEndRenderPass2KHR");
    if (!real.CmdPushDescriptorSetKHR) real.CmdPushDescriptorSetKHR = (PFN_vkCmdPushDescriptorSetKHR)su_gdpa(d, "vkCmdPushDescriptorSet");
    if (!real.CmdPushDescriptorSetWithTemplateKHR) real.CmdPushDescriptorSetWithTemplateKHR = (PFN_vkCmdPushDescriptorSetWithTemplateKHR)su_gdpa(d, "vkCmdPushDescriptorSetWithTemplate");
    if (!real.CmdSetViewportWithCount) real.CmdSetViewportWithCount = (PFN_vkCmdSetViewportWithCount)su_gdpa(d, "vkCmdSetViewportWithCountEXT");
    if (!real.CmdSetScissorWithCount) real.CmdSetScissorWithCount = (PFN_vkCmdSetScissorWithCount)su_gdpa(d, "vkCmdSetScissorWithCountEXT");
    if (!real.BindBufferMemory2) real.BindBufferMemory2 = (PFN_vkBindBufferMemory2)su_gdpa(d, "vkBindBufferMemory2KHR");
    if (!real.CmdCopyImage2) real.CmdCopyImage2 = (PFN_vkCmdCopyImage2)su_gdpa(d, "vkCmdCopyImage2KHR");
    if (!real.CmdBlitImage2) real.CmdBlitImage2 = (PFN_vkCmdBlitImage2)su_gdpa(d, "vkCmdBlitImage2KHR");
    if (!real.CmdResolveImage2) real.CmdResolveImage2 = (PFN_vkCmdResolveImage2)su_gdpa(d, "vkCmdResolveImage2KHR");
    if (!real.CmdCopyBufferToImage2) real.CmdCopyBufferToImage2 = (PFN_vkCmdCopyBufferToImage2)su_gdpa(d, "vkCmdCopyBufferToImage2KHR");
    if (!real.CmdCopyImageToBuffer2) real.CmdCopyImageToBuffer2 = (PFN_vkCmdCopyImageToBuffer2)su_gdpa(d, "vkCmdCopyImageToBuffer2KHR");
}

static std::mutex my_mutex;
static std::unordered_set<VkDeviceMemory> requests;

VkResult need(const VkMemoryAllocateInfo *a, VkDeviceMemory *o) {
    const VkResult r = real.AllocateMemory(device, a, nullptr, o);
    if (!r) {
        std::lock_guard<std::mutex> l(my_mutex);
        requests.insert(*o);
    }
    return r;
}

void release_memory(VkDeviceMemory m) {
    {
        std::lock_guard<std::mutex> l(my_mutex);
        requests.erase(m);
    }
    real.FreeMemory(device, m, nullptr);
}

static void zsr_reset_device_objects() {
    reset_output();
    reset_scene();
    reset_reseed();
    reset_twin();
    reset_masks();
    reset_neutral();
    reset_textures();
    reset_camera();
    reset_copy();
    reset_noblend();
    reset_resources();
#define X(n) stats.n.store(0, std::memory_order_relaxed);
    COUNTERS(X)
#undef X
}

static PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr(VkDevice d, const char *n) {
    if (!su_gdpa) return nullptr;
    PFN_vkVoidFunction r = su_gdpa(d, n);
    if (!r) return r;
    if (device != d) {
        std::lock_guard<std::mutex> k(gate);
        if (device != d) {
            device = d;
            loads_all(d);
        }
    }
    if (!strcmp(n, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)GetDeviceProcAddr;
    const Function *f = in_table(n);
    if (!f) return r;
    *f->own = r;
    return f->ours;
}

static VkResult VKAPI_CALL CreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *a, VkDevice *out) {
    PFN_vkCreateDevice fn = nullptr;
    {
        std::lock_guard<std::mutex> k(gate);
        if (!real_CreateDevice && su_gipa && current_instance) {
            real_CreateDevice = (PFN_vkCreateDevice)su_gipa(current_instance, "vkCreateDevice");
        }
        fn = real_CreateDevice;
    }
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = fn(phys, ci, a, out);
    if (r == VK_SUCCESS && out && *out) {
        std::lock_guard<std::mutex> k(gate);
        if (!su_gdpa && su_gipa && current_instance) {
            su_gdpa = (PFN_vkGetDeviceProcAddr)su_gipa(current_instance, "vkGetDeviceProcAddr");
        }
        if (device != *out) {
            device = *out;
            loads_all(*out);
        }
    }
    return r;
}

void VKAPI_CALL DestroyDevice(VkDevice d, const VkAllocationCallbacks *a) {
    PFN_vkDestroyDevice fn = real.DestroyDevice;
    if (d && d == device) {
        if (real.DeviceWaitIdle) real.DeviceWaitIdle(d);
        journal_close();
        zsr_reset_device_objects();
        {
            std::lock_guard<std::mutex> l(my_mutex);
            for (auto m : requests) {
                if (real.FreeMemory) real.FreeMemory(d, m, nullptr);
            }
            requests.clear();
        }
        device = VK_NULL_HANDLE;
        real = Real{};
        su_gdpa = nullptr;
    }
    if (fn) fn(d, a);
}

static PFN_vkVoidFunction VKAPI_CALL FromGate(VkInstance i, const char *n);
static VkResult VKAPI_CALL GateCreateInstance(const VkInstanceCreateInfo *c, const VkAllocationCallbacks *a, VkInstance *i);
static void VKAPI_CALL DestroyInstance(VkInstance i, const VkAllocationCallbacks *a);

static PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr(VkInstance i, const char *n) {
    if (!su_gipa) return nullptr;
    if (!strcmp(n, "vkCreateInstance")) return (PFN_vkVoidFunction)GateCreateInstance;
    if (!strcmp(n, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)FromGate;
    if (!strcmp(n, "vkDestroyInstance")) return (PFN_vkVoidFunction)DestroyInstance;
    PFN_vkVoidFunction r = su_gipa(i, n);
    if (!r) return r;
    if (!strcmp(n, "vkGetDeviceProcAddr")) {
        su_gdpa = (PFN_vkGetDeviceProcAddr)r;
        return (PFN_vkVoidFunction)GetDeviceProcAddr;
    }
    if (!strcmp(n, "vkCreateDevice")) {
        real_CreateDevice = (PFN_vkCreateDevice)r;
        return (PFN_vkVoidFunction)CreateDevice;
    }
    const Function *f = in_table(n);
    if (!f) return r;
    if (!*f->own) *f->own = r;
    return f->ours;
}

// ---------------------------------------------------------------- Companion ABI + HAL fallback

struct Module;
struct DeviceFns { uint32_t mark, version; Module *module; uint64_t reserved[12]; int (*close)(DeviceFns *); };
struct Vulkan { DeviceFns mutual; PFN_vkEnumerateInstanceExtensionProperties eie; PFN_vkCreateInstance ci; PFN_vkGetInstanceProcAddr gipa; };
struct Methods { int (*open_pass)(const Module *, const char *, DeviceFns **); };
struct Module { uint32_t mark; uint16_t version, hal; const char *id, *name, *author; Methods *methods; void *dso; uint64_t reserved[25]; };

static Vulkan base{};
static struct { VkInstance i; PFN_vkGetInstanceProcAddr gipa; } from[8]{};
static int count_of = 0;

static VkResult VKAPI_CALL GateCreateInstance(const VkInstanceCreateInfo *c, const VkAllocationCallbacks *a, VkInstance *i) {
    std::lock_guard<std::mutex> k(gate);
    has_read = -1;
    read_settings();
    if (device == VK_NULL_HANDLE) {
        // Ensure clean module state when starting a new session without an active device.
        zsr_reset_device_objects();
        real = Real{};
        su_gdpa = nullptr;
    }
    PFN_vkCreateInstance ci = base.ci;
    if (!ci && base.gipa) ci = (PFN_vkCreateInstance)base.gipa(VK_NULL_HANDLE, "vkCreateInstance");
    if (!ci) return VK_ERROR_INITIALIZATION_FAILED;
    const VkResult r = ci(c, a, i);
    if (r != VK_SUCCESS) return r;
    current_instance = *i;
    su_gipa = base.gipa;
    su_gdpa = nullptr;
    real_CreateDevice = (PFN_vkCreateDevice)base.gipa(*i, "vkCreateDevice");
    real_DestroyInstance = (PFN_vkDestroyInstance)base.gipa(*i, "vkDestroyInstance");
    const bool yes = cfg.scaler || cfg.live;
    PFN_vkGetInstanceProcAddr inst_gipa = yes ? GetInstanceProcAddr : base.gipa;
    LOG("%s (scaler=%d)", yes ? "running" : "off: passthrough", cfg.scaler);
    for (auto &q : from) if (q.i == *i) q = {};
    from[count_of++ % 8] = {*i, inst_gipa};
    return r;
}

static void VKAPI_CALL DestroyInstance(VkInstance i, const VkAllocationCallbacks *a) {
    PFN_vkDestroyInstance fn = nullptr;
    {
        std::lock_guard<std::mutex> k(gate);
        for (auto &q : from) if (q.i == i) q = {};
        if (current_instance == i) current_instance = VK_NULL_HANDLE;
        fn = real_DestroyInstance ? real_DestroyInstance : (base.gipa ? (PFN_vkDestroyInstance)base.gipa(i, "vkDestroyInstance") : nullptr);
        if (current_instance == VK_NULL_HANDLE) {
            real_DestroyInstance = nullptr;
            real_CreateDevice = nullptr;
        }
    }
    if (fn) fn(i, a);
}

static PFN_vkVoidFunction VKAPI_CALL FromGate(VkInstance i, const char *n) {
    if (!strcmp(n, "vkCreateInstance")) return (PFN_vkVoidFunction)GateCreateInstance;
    if (!strcmp(n, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)FromGate;
    if (!strcmp(n, "vkDestroyInstance")) return (PFN_vkVoidFunction)DestroyInstance;
    PFN_vkGetInstanceProcAddr g = nullptr;
    {
        std::lock_guard<std::mutex> k(gate);
        g = (cfg.scaler || cfg.live) ? GetInstanceProcAddr : base.gipa;
        for (auto &q : from) if (i && q.i == i && q.gipa) { g = q.gipa; break; }
    }
    return g ? g(i, n) : nullptr;
}

extern "C" __attribute__((visibility("default"))) int zsr_wrap_gipa(
    PFN_vkGetInstanceProcAddr base_gipa,
    PFN_vkCreateInstance base_ci,
    PFN_vkGetInstanceProcAddr *out_gipa,
    PFN_vkCreateInstance *out_ci) {
    if (!base_gipa || !out_gipa || !out_ci) return -1;
    std::lock_guard<std::mutex> k(gate);
    has_read = -1;
    read_settings();
    base.gipa = base_gipa;
    base.ci = base_ci ? base_ci : (PFN_vkCreateInstance)base_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    su_gipa = base_gipa;
    const bool yes = cfg.scaler || cfg.live;
    if (yes) {
        *out_gipa = FromGate;
        *out_ci = GateCreateInstance;
    } else {
        *out_gipa = base_gipa;
        *out_ci = base.ci;
    }
    return 0;
}

static void *open_driver() {
    Dl_info i;
    if (dladdr((void *)open_driver, &i) && i.dli_fname) {
        std::string s = i.dli_fname;
        auto pos = s.rfind('/');
        if (pos != std::string::npos) {
            if (void *h = dlopen((s.substr(0, pos + 1) + DRIVER).c_str(), RTLD_NOW | RTLD_LOCAL)) return h;
        }
    }
    return dlopen(DRIVER, RTLD_NOW | RTLD_LOCAL);
}

static int open_pass(const Module *m, const char *id, DeviceFns **o) {
    void *h = open_driver();
    auto *own_ = h ? (Module *)dlsym(h, "HMI") : nullptr;
    DeviceFns *a = nullptr;
    if (!own_ || own_->methods->open_pass(own_, id, &a) || !a) {
        LOG("cannot open " DRIVER ": %s", h ? "no HAL module" : dlerror());
        return -2;
    }
    std::lock_guard<std::mutex> k(gate);
    static Vulkan wrapped;
    wrapped = base = *(Vulkan *)a;
    if (base.gipa == FromGate || base.ci == GateCreateInstance) {
        /* Driver already wrapped us via TU_ZSR; resolve raw entrypoints to avoid self-recursion. */
        auto raw_gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "tu_GetInstanceProcAddr");
        if (raw_gipa) {
            base.gipa = raw_gipa;
            base.ci = (PFN_vkCreateInstance)raw_gipa(VK_NULL_HANDLE, "vkCreateInstance");
        } else {
            LOG("cannot unwrap recursive HAL entrypoint in " DRIVER);
            return -3;
        }
    }
    has_read = -1;
    read_settings();
    su_gipa = base.gipa;
    wrapped.gipa = FromGate;
    wrapped.ci = GateCreateInstance;
    wrapped.mutual.module = (Module *)m;
    *o = &wrapped.mutual;
    return 0;
}

static Methods methods{open_pass};
extern "C" {
__attribute__((visibility("default"))) Module HMI = {0x48574D54, 1, 0, "vulkan", "ZSR", "AlexSanz0902", &methods, nullptr, {}};
}
