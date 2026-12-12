#include "gt4r/app/selfcheck.h"

#include "base/file.h"
#include "base/log.h"
#include "gt4r/platform/memory.h"
#include "gt4r/save/replace.h"
#include "input/input_manager.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace gt4r {

namespace {

// The frames the track's loading takes: they are not the picture's pace.
constexpr int kWarmup = 30;

// The strongest pad's own axes, as SDL has them: left x, left y, right x, right y.
void sdl_axes(int out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) {
        if (SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i])) {
            for (int a = 0; a < 4; ++a) {
                const int v = SDL_GetGamepadAxis(g, SDL_GamepadAxis(a));
                if (v > out[a] || -v > out[a]) out[a] = v;   // the strongest of the pads
            }
        }
    }
    if (ids) SDL_free(ids);
}

std::string num(double v, int decimals = 2) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

// What the machine's filesystem said, in words.
std::string error_name(const std::error_code& ec) {
    if (ec == std::errc::file_exists) return "the file is already there";
    if (ec == std::errc::function_not_supported) return "the filesystem has no rename";
    if (ec == std::errc::permission_denied) return "not allowed";
    if (ec == std::errc::no_such_file_or_directory) return "there is no such file";
    if (ec == std::errc::read_only_file_system) return "the filesystem is read-only";
    return "error " + std::to_string(ec.value());
}

} // namespace

void SelfCheck::start(const gt3r::IniDocument& config) {
    wheel_ = input::WheelSettings::load(config);
    result_ = SelfCheckResult{};
    times_.clear();
}

void SelfCheck::sample(const gt3r::InputManager& manager, double frame_ms) {
    SelfCheckResult& r = result_;
    ++r.frames;
    // The first frames are the track's loading, not the picture's pace: they are not counted.
    if (r.frames <= kWarmup) return;
    ++r.timed;
    times_.push_back(frame_ms);
    r.mean_ms += frame_ms;
    r.worst_ms = std::max(r.worst_ms, frame_ms);
    r.seconds += frame_ms / 1000.0;
    if (frame_ms > 1000.0 / 60.0) ++r.over_budget;

    int axes[4];
    sdl_axes(axes);
    const int y = axes[3];
    if (r.timed == 1) r.y_low = r.y_high = y;
    else {
        r.y_low = std::min(r.y_low, y);
        r.y_high = std::max(r.y_high, y);
    }
    if (y != 0) r.moved = true;

    // The pad as the game reads it: the same call the race's own input makes.
    const input::RaceInput in = input::read_player(manager, 0, wheel_, input::Mode::Drive);
    const auto pedal = [](bool analog, int v) { return analog ? float(v) / 4096.0f : v ? 1.0f : 0.0f; };
    const float throttle = pedal(in.frame.flags & 2, in.frame.throttle);
    const float brake = pedal(in.frame.flags & 4, in.frame.brake);
    const float steer = in.frame.flags & 1 ? -float(in.frame.steer) / 4096.0f : 0.0f;

    if (throttle > r.throttle) r.throttle = throttle, r.throttle_y = y;
    if (brake > r.brake) r.brake = brake, r.brake_y = y;
    r.steer = std::max(r.steer, std::fabs(steer));

    // The first third of the frames: the stick up. The second third: the stick down.
    const int third = (want_frames_ - kWarmup) / 3;
    const int frame = r.frames - kWarmup;
    if (frame <= third) {
        if (throttle >= 0.2f) r.up_throttle = true;
        if (brake >= 0.2f) r.up_brake = true;
    } else if (frame <= 2 * third) {
        if (throttle >= 0.2f) r.down_throttle = true;
        if (brake >= 0.2f) r.down_brake = true;
    }
}

std::string SelfCheck::verdict_of(const SelfCheckResult& r) {
    if (!r.moved)
        return "The stick did not move at all: push the right stick up for the first seconds of the check, down for the next ones.";
    if (r.up_throttle && !r.up_brake)
        return "Pushing the right stick UP accelerates: this console's Y sign is the one the port expects. Nothing to change.";
    if (r.up_brake && !r.up_throttle)
        return "Pushing the right stick UP brakes: this console's Y sign is the other way round. Put [switch] invert_y = 1 in config.ini (or take it out, if it is already there).";
    if (r.up_throttle && r.up_brake)
        return "Both pedals answered while the stick was up: the check cannot tell which way it was pushed. Push it only up first, then only down.";
    return "No pedal answered while the stick was up: the controller may not be connected, or the stick did not move in that phase.";
}

std::string SelfCheck::report() const {
    const SelfCheckResult& r = result_;
    std::vector<double> sorted = times_;
    std::sort(sorted.begin(), sorted.end());
    const double median = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
    const double p95 = sorted.empty() ? 0.0 : sorted[std::min(sorted.size() - 1, sorted.size() * 95 / 100)];
    const double mean = r.timed ? r.mean_ms / r.timed : 0.0;

    std::string s = "GT4 Revisited: the console's own self-check\n\n";
    s += std::string("the frames: ") + std::to_string(r.timed) + " counted in " + num(r.seconds, 1) + " s (the first " +
         std::to_string(kWarmup) + ", the track's loading, are not counted)\n";
    s += std::string("the frame's own time: the mean ") + num(mean) + " ms, the median " + num(median) + " ms, the 95% " + num(p95) +
         " ms, the worst " + num(r.worst_ms) + " ms\n";
    s += std::string("the frames over 60 Hz's budget (16.67 ms): ") + std::to_string(r.over_budget) + " of " + std::to_string(r.timed) + "\n";
    s += std::string("the picture's rate: ") + num(mean > 0.01 ? 1000.0 / mean : 0.0, 1) + " fps\n";
    // The memory: on the console, how much the game was given and how much of it is in
    // use. That is the number that says whether a race fits on the console at all.
    {
        const gt4r::platform::MemoryInfo mem = gt4r::platform::memory_info();
        if (mem.known) {
            // A machine that answers zero did not answer: the emulator knows the
            // console's memory but not what the game was given.
            if (mem.available)
                s += std::string("the memory: ") + num(double(mem.available) / (1024.0 * 1024.0), 0) +
                     " MB given to the game, " + num(double(mem.used) / (1024.0 * 1024.0), 0) + " MB of it in use";
            else
                s += "the memory: the machine did not say how much the game was given";
            if (mem.system_total)
                s += std::string("; the console has ") + num(double(mem.system_total) / (1024.0 * 1024.0), 0) + " MB";
            s += "\n";
        } else {
            s += "the memory: this machine did not tell\n";
        }
    }
    // The files: what this machine's filesystem does when a file is put in place of another
    // one. The saves are written that way, so it says whether they can be.
    if (!r.files.empty()) s += std::string("the files: ") + r.files + "\n";
    s += "\n";
    s += std::string("the right stick (SDL's own Y): ") + std::to_string(r.y_low) + " to " + std::to_string(r.y_high) + "\n";
    s += std::string("the most throttle: ") + num(r.throttle) + " (at SDL's Y " + std::to_string(r.throttle_y) + ")\n";
    s += std::string("the most brake: ") + num(r.brake) + " (at SDL's Y " + std::to_string(r.brake_y) + ")\n";
    s += std::string("the most steering: ") + num(r.steer) + "\n";
    s += std::string("the stick up (the first third): the throttle ") + (r.up_throttle ? "yes" : "no") + ", the brake " + (r.up_brake ? "yes" : "no") + "\n";
    s += std::string("the stick down (the second third): the throttle ") + (r.down_throttle ? "yes" : "no") + ", the brake " + (r.down_brake ? "yes" : "no") + "\n";
    s += std::string("\nVERDICT: ") + verdict_of(r) + "\n";
    return s;
}

void SelfCheck::finish(const std::string& data_dir) {
    // What this machine's filesystem does with a file that is put in place of another one:
    // measured here, on the machine the game runs on.
    result_.files = file_replacement_note(data_dir);
    const std::string text = report();
    LOG_INFO("Self-check:\n%s", text.c_str());
    const std::string path = data_dir + "selfcheck.txt";
    gt3r::Bytes data;
    data.reserve(text.size());
    for (char c : text) data.push_back(static_cast<u8>(c));
    if (gt3r::write_host_file(path, data)) LOG_INFO("Self-check written: %s", path.c_str());
    else LOG_WARN("The self-check's file could not be written: %s", path.c_str());
}

std::string file_replacement_note(const std::string& folder) {
    namespace fs = std::filesystem;
    const fs::path dir(folder);
    const fs::path tmp = dir / "fscheck.new";
    const fs::path target = dir / "fscheck.dat";
    std::error_code ec;
    fs::create_directories(dir, ec);
    {
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) return "the game's folder cannot be written in";
        out << "old";
    }
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::error_code ignored;
            fs::remove(target, ignored);
            return "the game's folder cannot be written in";
        }
        out << "new";
    }
    // The rename as the machine does it: does it replace a file that is there?
    ec.clear();
    fs::rename(tmp, target, ec);
    std::string note;
    if (!ec) {
        note = "the machine's rename puts a file in place of another one";
    } else {
        const std::error_code refused = ec;
        std::string why;
        if (!gt4r::save::replace_file(tmp, target, &why))
            note = "a file could not be replaced at all: " + why;
        else
            note = "the machine's rename cannot replace a file that is there (" + error_name(refused) +
                   "); the game's own way of replacing it does";
    }
    // The machine's own copy of a file: it may not have one (on the console it does not).
    {
        const fs::path copy = dir / "fscheck.copy";
        std::error_code copy_error;
        fs::copy_file(target, copy, fs::copy_options::none, copy_error);
        if (copy_error)
            note += "; the machine's own copy of a file is not implemented (" + copy_error.message() + ")";
        else {
            note += "; the machine's own copy of a file works";
            std::error_code ignored;
            fs::remove(copy, ignored);
        }
    }
    // The file's own bytes: the new ones, not the old ones.
    {
        std::ifstream in(target, std::ios::binary);
        const std::string got(std::istreambuf_iterator<char>(in), {});
        if (got != "new") note += "; the file that was put in place does not hold the new bytes";
    }
    ec.clear();
    fs::remove(tmp, ec);
    fs::remove(target, ec);
    fs::remove(dir / "fscheck.copy", ec);
    return note;
}

} // namespace gt4r
