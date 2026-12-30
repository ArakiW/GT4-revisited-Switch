#include "test_framework.h"
#include "gt4r/platform/switch_gpu_opt.h"

#include <vector>

TEST(dual_control_gpu_bound_verdict) {
    std::vector<double> base_r(120, 4.2), base_f(120, 16.67);
    std::vector<double> noth_r(120, 4.25), noth_f(120, 16.70);
    std::vector<double> extra_r(120, 7.22), extra_f(120, 16.72); // +3.02ms render, +0.05ms frame -> GPU/VSync bound

    const auto rep = gt4r::perf::evaluate_dual_control(1, 3000, base_r, base_f, noth_r, noth_f, extra_r, extra_f);
    CHECK(rep.nothing_verdict == "NOT_SEEN");
    CHECK(rep.extra_work_verdict == "GPU_OR_VSYNC_BOUND");
    CHECK(rep.extra_delta_render_ms > 2.9 && rep.extra_delta_render_ms < 3.2);
}

TEST(dual_control_cpu_cmd_bound_verdict) {
    std::vector<double> base_r(120, 12.0), base_f(120, 18.0);
    std::vector<double> noth_r(120, 12.05), noth_f(120, 18.02);
    std::vector<double> extra_r(120, 15.01), extra_f(120, 21.00); // +3.01ms render, +3.00ms frame -> CPU/cmd bound

    const auto rep = gt4r::perf::evaluate_dual_control(2, 3000, base_r, base_f, noth_r, noth_f, extra_r, extra_f);
    CHECK(rep.nothing_verdict == "NOT_SEEN");
    CHECK(rep.extra_work_verdict == "CPU_CMD_BOUND");
}

TEST(dual_control_noisy_and_distorted_verdict) {
    std::vector<double> base_r(60, 5.0), base_f(60, 16.6);
    std::vector<double> noth_r(60, 5.1), noth_f(60, 20.5); // +3.9ms drift on identical code -> noisy!
    std::vector<double> extra_r(60, 5.4), extra_f(60, 16.7); // only +0.4ms when 3.0ms was injected -> timer distorted!

    const auto rep = gt4r::perf::evaluate_dual_control(3, 3000, base_r, base_f, noth_r, noth_f, extra_r, extra_f);
    CHECK(rep.nothing_verdict == "NOISY_SCENE");
    CHECK(rep.extra_work_verdict == "TIMER_DISTORTED");
}
