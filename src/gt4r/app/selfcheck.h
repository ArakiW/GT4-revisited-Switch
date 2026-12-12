#pragma once

// The console's own self-check: what the hardware can do, measured on the hardware.
//
// Two things a machine without a console cannot know are the console's frame rate and
// which way round the console's stick Y goes. This runs the race for a few seconds,
// watches the pad and the clock, and writes what it saw into the game's folder
// ("selfcheck.txt"): the frame times, the pedals the pad gave, the stick's own value
// at each pedal's strongest, and what that means for the port.

#include "gt4r/input/player_controls.h"
#include "gt4r/input/race_input.h"

#include <string>
#include <vector>

namespace gt3r {
class IniDocument;
class InputManager;
}

namespace gt4r {

// What the check saw.
struct SelfCheckResult {
    int frames = 0, timed = 0;   // the frames seen, and the ones the picture's pace was taken from
    double seconds = 0, mean_ms = 0, median_ms = 0, p95_ms = 0, worst_ms = 0;
    int over_budget = 0;   // the frames that took longer than 60 Hz's budget (16.67 ms)
    std::string files;      // what the machine's filesystem does with a file put in place of another one
    // The pad, as the game read it and as SDL saw it.
    float throttle = 0, brake = 0, steer = 0;
    int throttle_y = 0, brake_y = 0;   // SDL's right Y at each pedal's strongest
    int y_low = 0, y_high = 0;         // the right Y's own range
    bool moved = false;                // the stick moved at all
    bool up_throttle = false, up_brake = false;         // the first third: the stick up
    bool down_throttle = false, down_brake = false;     // the second third: the stick down
};

// The check: it watches the frames and the pad.
class SelfCheck
{
public:
    // Start it: the wheel's settings come from the config.
    void start(const gt3r::IniDocument& config);
    // One frame of the check: the frame's own interval, and the pad as it is now.
    void sample(const gt3r::InputManager& manager, double frame_ms);
    // Whether the check has run its time.
    bool done() const { return result_.frames >= want_frames_; }
    // What it saw.
    const SelfCheckResult& result() const { return result_; }
    // The report, as text.
    std::string report() const;
    // What the result means for the port: the stick's up half gives the throttle, or it
    // gives the brake (the console's Y sign is the other way round).
    static std::string verdict_of(const SelfCheckResult& r);
    // Write the report into the game's folder, and say it in the log.
    void finish(const std::string& data_dir);

private:
    int want_frames_ = 750;   // the warm-up (the track's loading) and then three thirds of ten seconds
    SelfCheckResult result_;
    std::vector<double> times_;
    input::WheelSettings wheel_;
};

// What the machine's filesystem does when a file is put in place of another one, measured
// in the game's own folder: the report's "the files" line.
std::string file_replacement_note(const std::string& folder);

} // namespace gt4r
