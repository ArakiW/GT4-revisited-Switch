// The console's own self-check: it measures the frames and the pad, and says what the
// pad's answer means for the port (which way round the console's stick Y goes).

#include "test_framework.h"

#include "base/config.h"
#include "gt4r/app/selfcheck.h"
#include "gt4r/input/player_controls.h"
#include "input/bindings.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <filesystem>
#include <string>

using namespace gt4r;
using namespace gt4r::input;

namespace {

// A made-up pad, no real device opened (the real drivers are off; only SDL's virtual one runs).
struct VirtualPad {
    SDL_JoystickID id = 0;
    SDL_Joystick* joystick = nullptr;
    SDL_Gamepad* gamepad = nullptr;
    bool plug() {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "GT4R self-check test pad";
        id = SDL_AttachVirtualJoystick(&d);
        joystick = id ? SDL_OpenJoystick(id) : nullptr;
        gamepad = id ? SDL_OpenGamepad(id) : nullptr;
        return joystick != nullptr;
    }
    void unplug() {
        if (gamepad) SDL_CloseGamepad(gamepad);
        if (joystick) SDL_CloseJoystick(joystick);
        if (id) SDL_DetachVirtualJoystick(id);
        gamepad = nullptr, joystick = nullptr, id = 0;
    }
    void axis(SDL_GamepadAxis a, float v) { SDL_SetJoystickVirtualAxis(joystick, int(a), Sint16(std::lround(v * 32767))); }
};

void pump(gt3r::InputManager& in) {
    SDL_UpdateJoysticks();
    SDL_Event e;
    while (SDL_PollEvent(&e)) in.handle_event(e);
    in.update(1 / 60.0);
}

// The config with the Switch's race controls, as the game puts them in.
gt3r::IniDocument switch_config() {
    gt3r::IniDocument ini;
    for (const auto& [target, sources] : switch_race_bindings()) ini.set("player1.race", target, sources);
    ini.set("player1", "race", "modern");
    return ini;
}

} // namespace

// The check sees the pad and says that pushing the stick up accelerates.
TEST(self_check_says_up_is_the_throttle) {
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_XINPUT_ENABLED}) SDL_SetHint(hint, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) SKIP("SDL's joysticks do not start here");
    {
        gt3r::InputManager in;
        const gt3r::IniDocument config = switch_config();
        in.load(config);
        VirtualPad pad;
        if (!pad.plug()) {
            std::printf("  no virtual joysticks: %s\n", SDL_GetError());
        } else {
            SelfCheck check;
            check.start(config);
            // The stick up (SDL's Y is negative there) through the check's first phase.
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, -1.0f);
            for (int i = 0; i < 120; ++i) {
                pump(in);
                check.sample(in, 16.0);
            }
            const SelfCheckResult& r = check.result();
            std::printf("  the throttle %f at Y %d, the brake %f at Y %d\n", r.throttle, r.throttle_y, r.brake, r.brake_y);
            CHECK(r.moved);
            CHECK(r.up_throttle);
            CHECK(!r.up_brake);
            CHECK(r.throttle > 0.9f);
            CHECK(r.brake == 0.0f);
            CHECK(r.throttle_y < 0);
            const std::string verdict = SelfCheck::verdict_of(r);
            std::printf("  the verdict: %s\n", verdict.c_str());
            CHECK(verdict.find("accelerates") != std::string::npos);
            CHECK(verdict.find("invert_y") == std::string::npos);
        }
        pad.unplug();
    }
}

// The other sign: the stick up brakes, and the check says so, and says what to do.
TEST(self_check_says_up_is_the_brake) {
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_XINPUT_ENABLED}) SDL_SetHint(hint, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) SKIP("SDL's joysticks do not start here");
    {
        gt3r::InputManager in;
        const gt3r::IniDocument config = switch_config();
        in.load(config);
        VirtualPad pad;
        if (!pad.plug()) {
            std::printf("  no virtual joysticks: %s\n", SDL_GetError());
        } else {
            SelfCheck check;
            check.start(config);
            // The stick up, but the console's Y goes the other way: SDL's Y is positive there.
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, 1.0f);
            for (int i = 0; i < 120; ++i) {
                pump(in);
                check.sample(in, 16.0);
            }
            const SelfCheckResult& r = check.result();
            std::printf("  the throttle %f at Y %d, the brake %f at Y %d\n", r.throttle, r.throttle_y, r.brake, r.brake_y);
            CHECK(r.up_brake);
            CHECK(!r.up_throttle);
            CHECK(r.brake > 0.9f);
            CHECK(r.throttle == 0.0f);
            const std::string verdict = SelfCheck::verdict_of(r);
            std::printf("  the verdict: %s\n", verdict.c_str());
            CHECK(verdict.find("brakes") != std::string::npos);
            CHECK(verdict.find("invert_y") != std::string::npos);
        }
        pad.unplug();
    }
}


// The report says what the machine's memory is: on a desktop build (the test's machine)
// there is no console to ask, and the report says that rather than making a number up.
TEST(self_check_report_carries_the_memory) {
    SelfCheck check;
    check.start(gt3r::IniDocument{});
    const std::string report = check.report();
    std::printf("  the memory line: %s\n", report.c_str());
    CHECK(report.find("the memory:") != std::string::npos);
}
// The report says what the machine's filesystem does with a file that is put in place of
// another one: measured, not assumed.
TEST(self_check_measures_the_file_replacement) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt4r-selfcheck-files";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string note = file_replacement_note(dir.string());
    std::printf("  the files line: %s\n", note.c_str());
    CHECK(!note.empty());
    CHECK(note.find("rename") != std::string::npos);
    // (The probe leaves nothing behind.)
    CHECK(!std::filesystem::exists(dir / "fscheck.new"));
    CHECK(!std::filesystem::exists(dir / "fscheck.dat"));
}

// A stick that never moves: the check cannot decide, and says that.
TEST(self_check_says_the_stick_did_not_move) {
    SelfCheckResult r;
    r.moved = false;
    const std::string verdict = SelfCheck::verdict_of(r);
    std::printf("  the verdict: %s\n", verdict.c_str());
    CHECK(verdict.find("did not move") != std::string::npos);
}
