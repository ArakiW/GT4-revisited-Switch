// The Switch's own race controls: the right stick's halves are the throttle and the brake (the console's
// triggers are digital: libnx reads ZL and ZR as buttons, never as an analog value), as the engine's
// bindings make them.

#include "test_framework.h"

#include "base/config.h"
#include "gt4r/input/player_controls.h"
#include "input/bindings.h"

#include <algorithm>

#include <SDL3/SDL.h>

#include <cmath>

using namespace gt4r;
using namespace gt4r::input;

namespace {

// A made-up pad, no real device opened (the real drivers are off; only SDL's virtual one runs).
struct VirtualPad {
    SDL_JoystickID id = 0;
    SDL_Joystick* joystick = nullptr;
    bool plug() {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "GT4R Switch test pad";
        id = SDL_AttachVirtualJoystick(&d);
        joystick = id ? SDL_OpenJoystick(id) : nullptr;
        return joystick != nullptr;
    }
    void unplug() {
        if (joystick) SDL_CloseJoystick(joystick);
        if (id) SDL_DetachVirtualJoystick(id);
        joystick = nullptr, id = 0;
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

// The Switch's set covers the engine's driving controls while intentionally leaving free-look
// camera axes (RX / RY) unbound by default so neither steering (left stick) nor analog
// throttle/brake (right stick) accidentally drifts the camera.
TEST(switch_controls_cover_the_engine_race_layout) {
    gt3r::Profile ours;
    for (const auto& [target, sources] : switch_race_bindings()) ours.add(target, sources);
    const gt3r::Profile modern = gt3r::make_race_preset("modern", "racing");
    int missing = 0;
    for (const gt3r::Binding& b : modern.bindings) {
        if (b.source.kind != gt3r::InputSource::Kind::PadButton && b.source.kind != gt3r::InputSource::Kind::PadAxis) continue; // (the keyboard's)
        if (b.target.kind == gt3r::PadTarget::Kind::Axis && (b.target.axis == gt3r::PadAxis::RX || b.target.axis == gt3r::PadAxis::RY)) continue;
        const bool found = std::any_of(ours.bindings.begin(), ours.bindings.end(),
                                       [&](const gt3r::Binding& o) { return o.target == b.target; });
        if (!found) {
            ++missing;
            std::printf("  missing: %s\n", b.target.to_string().c_str());
        }
    }
    CHECK(missing == 0);
    // Neither RX nor RY is bound by default (RY=pad.lefty caused rightward camera drift when steering).
    for (const auto& [target, sources] : switch_race_bindings()) {
        CHECK(target != "RX" && target != "RY");
    }
}

// The throttle and the brake: the right stick's up and down halves, in proportion (the stick's up is the
// negative half of SDL's Y axis).
TEST(switch_controls_right_stick_is_the_throttle) {
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_XINPUT_ENABLED}) SDL_SetHint(hint, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) SKIP("SDL's joysticks do not start here");
    {
        gt3r::InputManager in;
        in.load(switch_config());
        VirtualPad pad;
        if (!pad.plug()) {
            std::printf("  no virtual joysticks: %s\n", SDL_GetError());
        } else {
            pad.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -1), pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -1);
            pump(in), pump(in);
            const WheelSettings wheel;
            // At rest: nothing.
            RaceInput f = read_player(in, 0, wheel);
            CHECK(f.frame.throttle == 0 && f.frame.brake == 0);
            // Half up: the throttle, in proportion (the dead zone takes a little of it).
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, -0.5f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            std::printf("  half up: throttle %u, brake %u\n", f.frame.throttle, f.frame.brake);
            CHECK(f.frame.brake == 0);
            CHECK(f.frame.throttle > 1500 && f.frame.throttle < 2100);
            // Full up: all of it.
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, -1.0f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            CHECK(f.frame.throttle == 4096 && f.frame.brake == 0);
            // Half down: the brake, in proportion.
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, 0.5f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            std::printf("  half down: throttle %u, brake %u\n", f.frame.throttle, f.frame.brake);
            CHECK(f.frame.throttle == 0);
            CHECK(f.frame.brake > 1500 && f.frame.brake < 2100);
            // Full down: all of the brake.
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, 1.0f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            CHECK(f.frame.brake > 4000 && f.frame.brake <= 4096 && f.frame.throttle == 0);
            // The triggers still do it, at full (they are digital there).
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, 0.0f);
            pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1.0f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            CHECK(f.frame.throttle == 4096 && f.frame.brake == 0);
            pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -1.0f);
            pad.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1.0f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            CHECK(f.frame.brake > 4000 && f.frame.brake <= 4096 && f.frame.throttle == 0);
            // Steering diagonally downward and accelerating with slight right-stick tilt must not move the camera look stick.
            pad.axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -1.0f);
            pad.axis(SDL_GAMEPAD_AXIS_LEFTX, -0.8f);
            pad.axis(SDL_GAMEPAD_AXIS_LEFTY, 0.6f);
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTX, 0.5f);
            pad.axis(SDL_GAMEPAD_AXIS_RIGHTY, -0.8f);
            pump(in), pump(in);
            f = read_player(in, 0, wheel);
            CHECK(f.frame.throttle > 2500);
            CHECK(f.stick[2] == 0.0f && f.stick[3] == 0.0f);
            pad.unplug();
        }
    }
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK);
}

// The platform's own defaults: the Switch's race controls, unless the player bound their own.
TEST(switch_controls_defaults_keep_the_players_own) {
    gt3r::IniDocument empty;
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS", "1", true);
    apply_platform_defaults(empty);
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS");
    CHECK(empty.find("player1.race") != nullptr);
    CHECK(empty.get("player1.race", "Cross").value_or("").find("righty") != std::string::npos);
    CHECK(empty.get("player1", "race").value_or("") == "modern");

    gt3r::IniDocument own;
    own.set("player1.race", "Cross", "pad.righttrigger");
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS", "1", true);
    apply_platform_defaults(own);
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS");
    CHECK(own.get("player1.race", "Cross").value_or("") == "pad.righttrigger");
    CHECK(own.get("player1.race", "Square").value_or("").empty());

    // Legacy Switch config with RY=pad.lefty (camera right-drift bug) is automatically migrated.
    gt3r::IniDocument legacy;
    legacy.set("player1.race", "Cross", "pad.righty- deadzone=0.08 | pad.righttrigger");
    legacy.set("player1.race", "RX", "pad.rightx deadzone=0.08");
    legacy.set("player1.race", "RY", "pad.lefty deadzone=0.08");
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS", "1", true);
    apply_platform_defaults(legacy);
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "GT4R_SWITCH_CONTROLS");
    CHECK(!legacy.get("player1.race", "RY").has_value());
    CHECK(!legacy.get("player1.race", "RX").has_value());
    CHECK(legacy.get("player1.race", "Cross").value_or("").find("righty") != std::string::npos);
}
