// The Switch's C library (newlib) has no realtime signals on this target: SA_SIGINFO,
// sa_sigaction and siginfo_t::si_addr do not exist there, so the shared engine's crash
// handler (engine/gt3r/src/platform/crash_handlers.cpp) cannot be compiled for the
// console. The game's CMakeLists leaves that file out of the Switch build, and this is
// the console's own: the same crash note in the log file, for the two causes that do
// work here (an uncaught C++ error and abort()).
//
// A crash on the console is therefore the system's own (the Homebrew Menu's crash
// screen) rather than a note in the log file.

#include "platform/crash_handlers.h"

#include "base/flight_recorder.h"
#include "base/log.h"
#include "base/log_file.h"
#include "gt4r/platform/switch_gpu_opt.h"

#include <atomic>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>

namespace gt3r::platform {

namespace {

std::terminate_handler g_old_terminate = nullptr;
std::atomic<bool> g_dumped_flight{false};

[[noreturn]] void on_terminate() {
    gt4r::switch_gpu::poll_gpu_faults("on_terminate");
    std::string what = "Closed by an uncaught error";
    if (std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& ex) {
            what += ": ";
            what += ex.what();
        } catch (...) {
            what += " (not a std::exception)";
        }
    } else {
        what += " (std::terminate with no error)";
    }
    log_file::crash_note(log_file::redact(what).c_str());
    if (!g_dumped_flight.exchange(true, std::memory_order_acq_rel)) {
        flight_recorder::dump_crash([](const char* line) { log_file::crash_note(line); });
    }
    if (g_old_terminate) g_old_terminate();
    std::abort();
}

} // namespace

void install_crash_handlers() {
    static bool done = false;
    if (done) return;
    done = true;
    (void)flight_recorder::global();
    g_old_terminate = std::set_terminate(on_terminate);
}

void log_recent_events() {
    if (g_dumped_flight.exchange(true, std::memory_order_acq_rel)) return;
    flight_recorder::dump_crash([](const char* line) { LOG_ERROR("%s", line); });
}

void crash_test(const char* kind) {
    const std::string k = kind ? kind : "";
    if (k == "throw") {
        throw std::runtime_error("GT3R_CRASH_TEST: could not read sdmc:/switch/gt4r/test.bin");
    }
    if (k == "segv") {
        volatile int* p = nullptr;
        *p = 1;
    }
    if (k == "abort") std::abort();
}

} // namespace gt3r::platform
