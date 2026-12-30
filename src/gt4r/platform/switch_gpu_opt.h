#pragma once

// Switch Maxwell (GM20B) hardware optimizations, nvGpuChannelGetErrorInfo fault diagnostics,
// and the Volume 30 `nothing` + `EXTRA_WORK 3000` dual-control profiling framework.
//
// On Nintendo Switch (switch-mesa 20.1.0-rc3 + libdrm_nouveau + libnx), the linker wraps
// nouveau_pushbuf_new, nvGpuChannelCreate/Close, nvioctlChannel_AllocGpfifoEx2, and
// nvioctlChannel_KickoffPb so we can:
//   1. narrow_waits=2: patch libdrm_nouveau's per-kickoff 0x369 command word from 0x90110369
//      (ICACHE|DATA|CONSTANTS) to 0x90100369 (DATA|CONSTANTS), preserving Maxwell's Shader ICache
//      across kickoffs (Mesa nvc0_program_upload emits its own 0x1011 ICACHE flush on shader upload).
//   2. light_cache: use armDCacheClean (DC CVAC) + dsb st instead of armDCacheFlush (DC CIVAC)
//      for CPU->GPU command/data sync so CPU L1/L2 lines remain hot.
//   3. GPFIFO resilience: 4x kernel GPFIFO allocation with safe fallback + bounded KickoffPb retry.
//   4. nvGpuChannelGetErrorInfo fault forensics: non-blocking error-event poll + 20x5ms error info
//      decode to gt4r.log, flight recorder, and sdmc:/switch/gt4r/gpu-stop.txt.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gt4r::switch_gpu {

struct RuntimeStats {
    bool narrow_waits_enabled = true;
    bool light_cache_enabled = true;
    uint32_t narrow_waits_patched_pushbufs = 0;
    uint32_t gpfifo_requested = 0;
    uint32_t gpfifo_granted = 0;
    uint32_t kickoff_retries = 0;
    uint32_t active_channels = 0;
    uint32_t faults_detected = 0;
};

// Runtime toggle readers (default ON; set env to "0" to disable for A/B testing).
bool narrow_waits_enabled();
bool light_cache_enabled();

// Volume 30 light_cache: DC CVAC (clean without invalidating CPU L1/L2) + dsb st on Switch.
void light_cache_clean(const void* addr, size_t size);

// Non-blocking check of all tracked NvGpuChannel error notifications. If signaled, polls
// nvGpuChannelGetErrorInfo up to 20 x 5 ms, decodes MMU/PBDMA fault info, logs it, and
// writes sdmc:/switch/gt4r/gpu-stop.txt. Returns number of channels that reported a fault.
int poll_gpu_faults(const char* where);

// Logs a one-line summary of active Switch Maxwell optimizations and GLES skip/ring stats.
void log_startup_summary();

RuntimeStats stats();

} // namespace gt4r::switch_gpu

namespace gt4r::perf {

enum class ControlSlot : uint8_t {
    Baseline = 0,
    Nothing = 1,       // Negative control: identical code path, must report NOT_SEEN
    ExtraWork3000 = 2, // Positive control: +3000 us spin on render/cmd thread
};

struct SlotStats {
    size_t samples = 0;
    double render_mean_ms = 0.0;
    double render_p50_ms = 0.0;
    double render_stddev_ms = 0.0;
    double frame_mean_ms = 0.0;
    double frame_p50_ms = 0.0;
    double frame_stddev_ms = 0.0;
};

struct DualControlReport {
    int cycle = 0;
    uint32_t extra_work_us = 3000;
    SlotStats baseline;
    SlotStats nothing;
    SlotStats extra_work;
    double nothing_delta_render_ms = 0.0;
    double nothing_delta_frame_ms = 0.0;
    double extra_delta_render_ms = 0.0;
    double extra_delta_frame_ms = 0.0;
    std::string nothing_verdict;    // "NOT_SEEN" (healthy) or "NOISY_SCENE"
    std::string extra_work_verdict; // "GPU_OR_VSYNC_BOUND", "CPU_CMD_BOUND", "MIXED_BOTTLENECK", or "TIMER_DISTORTED"
};

// Pure evaluation helper (unit-testable without SDL or Switch hardware).
DualControlReport evaluate_dual_control(int cycle, uint32_t extra_work_us,
                                        const std::vector<double>& base_render, const std::vector<double>& base_frame,
                                        const std::vector<double>& nothing_render, const std::vector<double>& nothing_frame,
                                        const std::vector<double>& extra_render, const std::vector<double>& extra_frame);

// Live runtime controller driven from App::iterate(). Zero cost when env vars are unset.
// Env vars:
//   GT4R_DUAL_CONTROL=1          Enable cyclic Baseline -> Nothing -> ExtraWork3000 profiling
//   GT4R_DUAL_CONTROL_WINDOW=120 Frames per slot (default 120 = 2s at 60 FPS; min 15)
//   GT4R_EXTRA_WORK_US=3000      Calibrated busy-spin on render thread (works standalone too)
class DualControlProfiler {
public:
    static DualControlProfiler& global();

    bool active() const { return cyclic_ || standalone_extra_us_ > 0; }
    bool cyclic() const { return cyclic_; }
    ControlSlot current_slot() const { return slot_; }

    // Call inside the render/command-recording thread (between render_start and render_end).
    // Spins for extra_work_us when in ExtraWork3000 slot (or standalone GT4R_EXTRA_WORK_US).
    void inject_render_work();

    // Call once per frame with measured render_cpu_ms and total frame_ms.
    // When a full 3-slot cycle completes, logs the report and returns true.
    bool note_frame(double render_cpu_ms, double frame_ms);

private:
    DualControlProfiler();

    bool cyclic_ = false;
    uint32_t window_frames_ = 120;
    uint32_t extra_work_us_ = 3000;
    uint32_t standalone_extra_us_ = 0;
    uint32_t warmup_left_ = 30;
    ControlSlot slot_ = ControlSlot::Baseline;
    int cycle_ = 0;
    std::vector<double> base_render_, base_frame_;
    std::vector<double> nothing_render_, nothing_frame_;
    std::vector<double> extra_render_, extra_frame_;
};

} // namespace gt4r::perf
