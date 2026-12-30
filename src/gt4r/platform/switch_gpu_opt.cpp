#include "gt4r/platform/switch_gpu_opt.h"

#include "base/flight_recorder.h"
#include "base/log.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef __SWITCH__
#include <nouveau.h>
#include <switch.h>
#endif

namespace gt4r::switch_gpu {

namespace {

bool env_flag_default_on(const char* name) {
    const char* v = std::getenv(name);
    if (!v || !*v) return true;
    return std::strcmp(v, "0") != 0 && std::strcmp(v, "off") != 0 && std::strcmp(v, "false") != 0;
}

std::atomic<uint32_t> g_narrow_patched{0};
std::atomic<uint32_t> g_gpfifo_req{0};
std::atomic<uint32_t> g_gpfifo_got{0};
std::atomic<uint32_t> g_kickoff_retries{0};
std::atomic<uint32_t> g_faults_detected{0};

#ifdef __SWITCH__
constexpr size_t kMaxTrackedChannels = 16;
Mutex g_chan_mutex;
NvGpuChannel* g_channels[kMaxTrackedChannels]{};
std::atomic<uint32_t> g_active_channels{0};

const char* notification_type_name(u32 info32) {
    switch (info32) {
    case NvNotificationType_FifoErrorIdleTimeout: return "FifoErrorIdleTimeout(8)";
    case NvNotificationType_GrErrorSwNotify: return "GrErrorSwNotify(13)";
    case NvNotificationType_GrSemaphoreTimeout: return "GrSemaphoreTimeout(24)";
    case NvNotificationType_GrIllegalNotify: return "GrIllegalNotify(25)";
    case NvNotificationType_FifoErrorMmuErrFlt: return "FifoErrorMmuErrFlt(31)";
    case NvNotificationType_PbdmaError: return "PbdmaError(32)";
    case NvNotificationType_ResetChannelVerifError: return "ResetChannelVerifError(43)";
    case NvNotificationType_PbdmaPushbufferCrcMismatch: return "PbdmaPushbufferCrcMismatch(80)";
    default: return "Unknown";
    }
}

void write_gpu_stop_file(const char* where, const NvNotification& notif, bool have_err, const NvError& err) {
    FILE* f = std::fopen("sdmc:/switch/gt4r/gpu-stop.txt", "a");
    if (!f) return;
    std::fprintf(f, "[GPU FAULT] where=%s ts=%llu info32=%u (%s) info16=0x%04x status=0x%04x\n",
                 where ? where : "?", (unsigned long long)notif.timestamp, (unsigned)notif.info32,
                 notification_type_name(notif.info32), (unsigned)notif.info16, (unsigned)notif.status);
    if (have_err) {
        std::fprintf(f, "  NvError type=%u", (unsigned)err.type);
        for (int i = 0; i < 31; ++i) {
            if (err.info[i] != 0) std::fprintf(f, " info[%d]=0x%08x", i, (unsigned)err.info[i]);
        }
        std::fprintf(f, "\n");
    } else {
        std::fprintf(f, "  NvError: timed out after 20x5ms poll\n");
    }
    std::fflush(f);
    std::fclose(f);
}

void register_channel(NvGpuChannel* c) {
    if (!c) return;
    mutexLock(&g_chan_mutex);
    bool exists = false;
    for (size_t i = 0; i < kMaxTrackedChannels; ++i) {
        if (g_channels[i] == c) {
            exists = true;
            break;
        }
    }
    if (!exists) {
        for (size_t i = 0; i < kMaxTrackedChannels; ++i) {
            if (!g_channels[i]) {
                g_channels[i] = c;
                g_active_channels.fetch_add(1, std::memory_order_relaxed);
                break;
            }
        }
    }
    mutexUnlock(&g_chan_mutex);
}

void unregister_channel(NvGpuChannel* c) {
    if (!c) return;
    mutexLock(&g_chan_mutex);
    for (size_t i = 0; i < kMaxTrackedChannels; ++i) {
        if (g_channels[i] == c) {
            g_channels[i] = nullptr;
            g_active_channels.fetch_sub(1, std::memory_order_relaxed);
            break;
        }
    }
    mutexUnlock(&g_chan_mutex);
}
#endif

} // namespace

bool narrow_waits_enabled() {
    static const bool enabled = env_flag_default_on("GT4R_SWITCH_NARROW_WAITS");
    return enabled;
}

bool light_cache_enabled() {
    static const bool enabled = env_flag_default_on("GT4R_SWITCH_LIGHT_CACHE");
    return enabled;
}

void light_cache_clean(const void* addr, size_t size) {
#ifdef __SWITCH__
    if (!addr || size == 0) return;
    if (light_cache_enabled()) {
        // Volume 30 light_cache: clean (DC CVAC) without evicting CPU L1/L2 cache lines.
        armDCacheClean(const_cast<void*>(addr), size);
    } else {
        armDCacheFlush(const_cast<void*>(addr), size);
    }
    __asm__ volatile("dsb st" ::: "memory");
#else
    (void)addr;
    (void)size;
#endif
}

int poll_gpu_faults(const char* where) {
#ifdef __SWITCH__
    NvGpuChannel* snapshot[kMaxTrackedChannels]{};
    size_t count = 0;
    mutexLock(&g_chan_mutex);
    for (size_t i = 0; i < kMaxTrackedChannels; ++i) {
        if (g_channels[i]) snapshot[count++] = g_channels[i];
    }
    mutexUnlock(&g_chan_mutex);

    int faults = 0;
    for (size_t i = 0; i < count; ++i) {
        NvNotification notif{};
        // nvGpuChannelGetErrorNotification does eventWait(&c->error_event, 0) first:
        // returns non-zero immediately with zero ioctl traffic when no fault has fired.
        if (R_FAILED(nvGpuChannelGetErrorNotification(snapshot[i], &notif))) continue;

        ++faults;
        g_faults_detected.fetch_add(1, std::memory_order_relaxed);
        NvError err{};
        bool have_err = false;
        // Volume 30 Pillar 8.3 protocol: poll nvGpuChannelGetErrorInfo up to 20 x 5 ms.
        for (int attempt = 0; attempt < 20; ++attempt) {
            if (R_SUCCEEDED(nvGpuChannelGetErrorInfo(snapshot[i], &err)) && err.type != 0) {
                have_err = true;
                break;
            }
            svcSleepThread(5'000'000ULL);
        }

        char detail[384];
        int pos = std::snprintf(detail, sizeof(detail),
                                "GPU fault [%s] ch=%u ts=%llu info32=%u (%s) info16=0x%04x err_type=%u",
                                where ? where : "poll", (unsigned)snapshot[i]->base.fd,
                                (unsigned long long)notif.timestamp, (unsigned)notif.info32,
                                notification_type_name(notif.info32), (unsigned)notif.info16,
                                have_err ? (unsigned)err.type : 0u);
        if (have_err && pos > 0) {
            for (int w = 0; w < 31 && pos < int(sizeof(detail)) - 24; ++w) {
                if (err.info[w] != 0) {
                    pos += std::snprintf(detail + pos, sizeof(detail) - size_t(pos), " [%d]=0x%08x", w,
                                         (unsigned)err.info[w]);
                }
            }
        }
        LOG_ERROR("%s", detail);
        gt3r::flight_recorder::record("gpu_fault", detail);
        write_gpu_stop_file(where, notif, have_err, err);
    }
    return faults;
#else
    (void)where;
    return 0;
#endif
}

RuntimeStats stats() {
    RuntimeStats s;
    s.narrow_waits_enabled = narrow_waits_enabled();
    s.light_cache_enabled = light_cache_enabled();
    s.narrow_waits_patched_pushbufs = g_narrow_patched.load(std::memory_order_relaxed);
    s.gpfifo_requested = g_gpfifo_req.load(std::memory_order_relaxed);
    s.gpfifo_granted = g_gpfifo_got.load(std::memory_order_relaxed);
    s.kickoff_retries = g_kickoff_retries.load(std::memory_order_relaxed);
#ifdef __SWITCH__
    s.active_channels = g_active_channels.load(std::memory_order_relaxed);
#endif
    s.faults_detected = g_faults_detected.load(std::memory_order_relaxed);
    return s;
}

void log_startup_summary() {
#ifdef __SWITCH__
    const RuntimeStats s = stats();
    LOG_INFO("SwitchGPU(Vol30): narrow_waits=%s (0x369 ICACHE-preserve patched=%u), light_cache=%s (armDCacheClean), "
             "gpfifo=%u->%u, channels=%u (nvGpuChannelGetErrorInfo armed), kickoff_retries=%u",
             s.narrow_waits_enabled ? "2" : "off", s.narrow_waits_patched_pushbufs,
             s.light_cache_enabled ? "on" : "off", s.gpfifo_requested, s.gpfifo_granted, s.active_channels,
             s.kickoff_retries);
#endif
}

} // namespace gt4r::switch_gpu

#ifdef __SWITCH__
extern "C" {

// ---------------------------------------------------------------------------
// 1. narrow_waits=2: Direct write Maxwell 0x369 preserving Shader ICache
// ---------------------------------------------------------------------------
// Verified against switch-mesa 20.1.0-rc3 / libdrm_nouveau.a pushbuf.o:
//   nouveau_pushbuf_new allocates a 0x1000-byte static BO at offset +0x70 inside
//   struct nouveau_pushbuf_krec and populates words 7..10 of the per-kickoff barrier
//   prologue with:
//     [7]  0x800004a2  INVALIDATE_SAMPLER_CACHE_NO_WFI
//     [8]  0x90110369  INVALIDATE_SHADER_CACHES (ICACHE | DATA | CONSTANTS)
//     [9]  0x8000050a  INVALIDATE_TEXTURE_DATA_CACHE_NO_WFI
//     [10] 0x80000509  INVALIDATE_TEXTURE_HEADER_CACHE_NO_WFI
//   Meanwhile, Mesa's nvc0_program_upload explicitly emits 0x20010087 / 0x1011
//   (ICACHE | DATA | CONSTANTS) whenever a new shader program is uploaded.
//   Clearing ICACHE (bit 16) in word [8] -> 0x90100369 (DATA | CONSTANTS) preserves
//   Maxwell's Shader ICache across every kickoff without risking stale shader code.
int __real_nouveau_pushbuf_new(struct nouveau_client* client, struct nouveau_object* chan, int nr, uint32_t size,
                               bool immediate, struct nouveau_pushbuf** pp);

int __wrap_nouveau_pushbuf_new(struct nouveau_client* client, struct nouveau_object* chan, int nr, uint32_t size,
                               bool immediate, struct nouveau_pushbuf** pp) {
    const int rc = __real_nouveau_pushbuf_new(client, chan, nr, size, immediate, pp);
    if (rc == 0 && pp && *pp && gt4r::switch_gpu::narrow_waits_enabled()) {
        const auto* raw = reinterpret_cast<const uint8_t*>(*pp);
        struct nouveau_bo* fence_bo = nullptr;
        std::memcpy(&fence_bo, raw + 0x70, sizeof(fence_bo));
        if (fence_bo && fence_bo->size == 0x1000 && fence_bo->map) {
            auto* words = reinterpret_cast<uint32_t*>(fence_bo->map);
            constexpr uint32_t kInvSampler = 0x800004a2u;
            constexpr uint32_t kStock369 = 0x90110369u; // ONE_VALUE | ((ICACHE|DATA|CONSTANTS) << 16) | 0x369
            constexpr uint32_t kNarrow369 = (4u << 29) | (((1u << 4) | (1u << 12)) << 16) | 0x369u; // 0x90100369
            constexpr uint32_t kInvTexData = 0x8000050au;
            constexpr uint32_t kInvTexHdr = 0x80000509u;
            if (words[7] == kInvSampler && words[8] == kStock369 && words[9] == kInvTexData &&
                words[10] == kInvTexHdr) {
                words[8] = kNarrow369;
                gt4r::switch_gpu::light_cache_clean(&words[8], sizeof(uint32_t));
                gt4r::switch_gpu::g_narrow_patched.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    return rc;
}

// ---------------------------------------------------------------------------
// 2. NvGpuChannel lifecycle tracking for nvGpuChannelGetErrorInfo diagnostics
// ---------------------------------------------------------------------------
Result __real_nvGpuChannelCreate(NvGpuChannel* c, struct NvAddressSpace* as, NvChannelPriority prio);
void __real_nvGpuChannelClose(NvGpuChannel* c);

Result __wrap_nvGpuChannelCreate(NvGpuChannel* c, struct NvAddressSpace* as, NvChannelPriority prio) {
    const Result rc = __real_nvGpuChannelCreate(c, as, prio);
    if (R_SUCCEEDED(rc)) gt4r::switch_gpu::register_channel(c);
    return rc;
}

void __wrap_nvGpuChannelClose(NvGpuChannel* c) {
    gt4r::switch_gpu::unregister_channel(c);
    __real_nvGpuChannelClose(c);
}

// ---------------------------------------------------------------------------
// 3. GPFIFO 4x expansion + KickoffPb bounded retry & immediate fault capture
// ---------------------------------------------------------------------------
Result __real_nvioctlChannel_AllocGpfifoEx2(u32 fd, u32 num_entries, u32 flags, u32 unk0, u32 unk1, u32 unk2, u32 unk3,
                                            nvioctl_fence* fence_out);

Result __wrap_nvioctlChannel_AllocGpfifoEx2(u32 fd, u32 num_entries, u32 flags, u32 unk0, u32 unk1, u32 unk2, u32 unk3,
                                            nvioctl_fence* fence_out) {
    gt4r::switch_gpu::g_gpfifo_req.store(num_entries, std::memory_order_relaxed);
    if (num_entries > 0 && num_entries <= 0x800) {
        const u32 expanded = num_entries * 4u;
        const Result rc =
            __real_nvioctlChannel_AllocGpfifoEx2(fd, expanded, flags, unk0, unk1, unk2, unk3, fence_out);
        if (R_SUCCEEDED(rc)) {
            gt4r::switch_gpu::g_gpfifo_got.store(expanded, std::memory_order_relaxed);
            return rc;
        }
    }
    const Result rc = __real_nvioctlChannel_AllocGpfifoEx2(fd, num_entries, flags, unk0, unk1, unk2, unk3, fence_out);
    if (R_SUCCEEDED(rc)) gt4r::switch_gpu::g_gpfifo_got.store(num_entries, std::memory_order_relaxed);
    return rc;
}

Result __real_nvioctlChannel_KickoffPb(u32 fd, nvioctl_gpfifo_entry* entries, u32 num_entries, u32 flags,
                                       nvioctl_fence* fence_inout);

Result __wrap_nvioctlChannel_KickoffPb(u32 fd, nvioctl_gpfifo_entry* entries, u32 num_entries, u32 flags,
                                       nvioctl_fence* fence_inout) {
    const nvioctl_fence saved_fence = fence_inout ? *fence_inout : nvioctl_fence{};
    Result rc = __real_nvioctlChannel_KickoffPb(fd, entries, num_entries, flags, fence_inout);
    // Retry transient queue-full / busy errors (0x1d5c = NvErrorCode_TryAgain) with 1ms backoff up to 2s.
    constexpr Result kNvTryAgain = 0x1d5c;
    for (int retry = 0; rc == kNvTryAgain && retry < 2000; ++retry) {
        gt4r::switch_gpu::g_kickoff_retries.fetch_add(1, std::memory_order_relaxed);
        svcSleepThread(1'000'000ULL);
        if (fence_inout) *fence_inout = saved_fence;
        rc = __real_nvioctlChannel_KickoffPb(fd, entries, num_entries, flags, fence_inout);
    }
    if (R_FAILED(rc)) {
        LOG_ERROR("nvioctlChannel_KickoffPb failed (rc=0x%x, entries=%u)", (unsigned)rc, (unsigned)num_entries);
        gt4r::switch_gpu::poll_gpu_faults("KickoffPb");
    }
    return rc;
}

} // extern "C"
#endif

// ---------------------------------------------------------------------------
// Volume 30 Pillar 8.1: `nothing` (negative control) + `EXTRA_WORK 3000`
// (positive control) dual-control profiling framework.
// ---------------------------------------------------------------------------
namespace gt4r::perf {

namespace {

SlotStats summarize_slot(const std::vector<double>& render, const std::vector<double>& frame) {
    SlotStats s;
    const size_t n = std::min(render.size(), frame.size());
    s.samples = n;
    if (n == 0) return s;

    auto calc = [n](const std::vector<double>& v, double& mean, double& p50, double& stddev) {
        double sum = 0.0;
        for (size_t i = 0; i < n; ++i) sum += v[i];
        mean = sum / double(n);
        double var = 0.0;
        for (size_t i = 0; i < n; ++i) {
            const double d = v[i] - mean;
            var += d * d;
        }
        stddev = n > 1 ? std::sqrt(var / double(n - 1)) : 0.0;
        std::vector<double> sorted(v.begin(), v.begin() + ptrdiff_t(n));
        std::sort(sorted.begin(), sorted.end());
        p50 = sorted[n / 2];
    };
    calc(render, s.render_mean_ms, s.render_p50_ms, s.render_stddev_ms);
    calc(frame, s.frame_mean_ms, s.frame_p50_ms, s.frame_stddev_ms);
    return s;
}

double env_double_or(const char* name, double fallback) {
    const char* v = std::getenv(name);
    if (!v || !*v) return fallback;
    char* end = nullptr;
    const double x = std::strtod(v, &end);
    return (end != v && std::isfinite(x)) ? x : fallback;
}

} // namespace

DualControlReport evaluate_dual_control(int cycle, uint32_t extra_work_us,
                                        const std::vector<double>& base_render, const std::vector<double>& base_frame,
                                        const std::vector<double>& nothing_render,
                                        const std::vector<double>& nothing_frame,
                                        const std::vector<double>& extra_render,
                                        const std::vector<double>& extra_frame) {
    DualControlReport r;
    r.cycle = cycle;
    r.extra_work_us = extra_work_us;
    r.baseline = summarize_slot(base_render, base_frame);
    r.nothing = summarize_slot(nothing_render, nothing_frame);
    r.extra_work = summarize_slot(extra_render, extra_frame);

    r.nothing_delta_render_ms = r.nothing.render_mean_ms - r.baseline.render_mean_ms;
    r.nothing_delta_frame_ms = r.nothing.frame_mean_ms - r.baseline.frame_mean_ms;
    r.extra_delta_render_ms = r.extra_work.render_mean_ms - r.baseline.render_mean_ms;
    r.extra_delta_frame_ms = r.extra_work.frame_mean_ms - r.baseline.frame_mean_ms;

    // Negative control `nothing`: must stay within min(2.0 ms, max(0.6 ms, 2.5 * pooled SE)) of baseline
    // so an outlier hitch cannot mask real scene variance by inflating SE.
    const double n_base = std::max<double>(1.0, double(r.baseline.samples));
    const double n_noth = std::max<double>(1.0, double(r.nothing.samples));
    const double se_frame = std::sqrt((r.baseline.frame_stddev_ms * r.baseline.frame_stddev_ms) / n_base +
                                      (r.nothing.frame_stddev_ms * r.nothing.frame_stddev_ms) / n_noth);
    const double noise_limit = std::min(2.0, std::max(0.6, 2.5 * se_frame));
    r.nothing_verdict = std::fabs(r.nothing_delta_frame_ms) <= noise_limit ? "NOT_SEEN" : "NOISY_SCENE";

    // Positive control `EXTRA_WORK`: expected render-thread increase = extra_work_us / 1000.0 ms.
    const double expected_ms = double(extra_work_us) / 1000.0;
    if (r.extra_delta_render_ms < expected_ms * 0.65 || r.extra_delta_render_ms > expected_ms * 1.65) {
        r.extra_work_verdict = "TIMER_DISTORTED";
    } else if (r.extra_delta_frame_ms < expected_ms * 0.45) {
        r.extra_work_verdict = "GPU_OR_VSYNC_BOUND";
    } else if (r.extra_delta_frame_ms >= expected_ms * 0.70) {
        r.extra_work_verdict = "CPU_CMD_BOUND";
    } else {
        r.extra_work_verdict = "MIXED_BOTTLENECK";
    }
    return r;
}

DualControlProfiler& DualControlProfiler::global() {
    static DualControlProfiler instance;
    return instance;
}

DualControlProfiler::DualControlProfiler() {
    const char* dc = std::getenv("GT4R_DUAL_CONTROL");
    cyclic_ = dc && *dc && std::strcmp(dc, "0") != 0;
    const double win = env_double_or("GT4R_DUAL_CONTROL_WINDOW", 120.0);
    window_frames_ = uint32_t(std::clamp(win, 15.0, 1800.0));
    const double ew = env_double_or("GT4R_EXTRA_WORK_US", cyclic_ ? 3000.0 : 0.0);
    const uint32_t ew_clamped = uint32_t(std::clamp(ew, 0.0, 50000.0));
    if (cyclic_) {
        extra_work_us_ = ew_clamped > 0 ? ew_clamped : 3000u;
        base_render_.reserve(window_frames_);
        base_frame_.reserve(window_frames_);
        nothing_render_.reserve(window_frames_);
        nothing_frame_.reserve(window_frames_);
        extra_render_.reserve(window_frames_);
        extra_frame_.reserve(window_frames_);
        LOG_INFO("DualControl(Vol30): enabled (window=%u frames/slot, extra_work=%u us)", window_frames_,
                 extra_work_us_);
    } else if (ew_clamped > 0) {
        standalone_extra_us_ = ew_clamped;
        LOG_INFO("DualControl(Vol30): standalone EXTRA_WORK=%u us active on render thread", standalone_extra_us_);
    }
}

void DualControlProfiler::inject_render_work() {
    uint32_t us = 0;
    if (cyclic_) {
        if (warmup_left_ == 0 && slot_ == ControlSlot::ExtraWork3000) us = extra_work_us_;
    } else {
        us = standalone_extra_us_;
    }
    if (us == 0) return;

    const Uint64 start = SDL_GetTicksNS();
    const Uint64 target = start + Uint64(us) * 1000ull;
    volatile uint32_t sink = 0;
    while (SDL_GetTicksNS() < target) {
        for (int i = 0; i < 64; ++i) sink = sink + uint32_t(i) + 1u;
    }
    (void)sink;
}

bool DualControlProfiler::note_frame(double render_cpu_ms, double frame_ms) {
    if (!cyclic_) return false;
    if (warmup_left_ > 0) {
        --warmup_left_;
        return false;
    }
    switch (slot_) {
    case ControlSlot::Baseline:
        base_render_.push_back(render_cpu_ms);
        base_frame_.push_back(frame_ms);
        if (base_render_.size() >= window_frames_) slot_ = ControlSlot::Nothing;
        return false;
    case ControlSlot::Nothing:
        nothing_render_.push_back(render_cpu_ms);
        nothing_frame_.push_back(frame_ms);
        if (nothing_render_.size() >= window_frames_) slot_ = ControlSlot::ExtraWork3000;
        return false;
    case ControlSlot::ExtraWork3000:
        extra_render_.push_back(render_cpu_ms);
        extra_frame_.push_back(frame_ms);
        if (extra_render_.size() < window_frames_) return false;
        break;
    }

    ++cycle_;
    const DualControlReport rep = evaluate_dual_control(cycle_, extra_work_us_, base_render_, base_frame_,
                                                        nothing_render_, nothing_frame_, extra_render_, extra_frame_);
    LOG_INFO("DualControl(Vol30) cycle #%d (%u frames/slot): "
             "baseline(render=%.2fms frame=%.2fms) | "
             "nothing(dRender=%+.2fms dFrame=%+.2fms -> %s) | "
             "EXTRA_WORK_%u(dRender=%+.2fms dFrame=%+.2fms -> %s)",
             rep.cycle, window_frames_, rep.baseline.render_mean_ms, rep.baseline.frame_mean_ms,
             rep.nothing_delta_render_ms, rep.nothing_delta_frame_ms, rep.nothing_verdict.c_str(), rep.extra_work_us,
             rep.extra_delta_render_ms, rep.extra_delta_frame_ms, rep.extra_work_verdict.c_str());

    base_render_.clear();
    base_frame_.clear();
    nothing_render_.clear();
    nothing_frame_.clear();
    extra_render_.clear();
    extra_frame_.clear();
    slot_ = ControlSlot::Baseline;
    return true;
}

} // namespace gt4r::perf
