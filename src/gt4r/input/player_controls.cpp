#include "gt4r/input/player_controls.h"

#include "base/config.h"
#include "base/log.h"
#include "input/touch_controls.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gt4r::input {

using gt3r::PadAxis;
using gt3r::PadButton;
using gt3r::PadState;

WheelSettings WheelSettings::load(const gt3r::IniDocument& ini) {
    WheelSettings w;
    if (const auto v = ini.get("wheel", "kind")) w.wheel = *v == "driving_force" || *v == "gt_force" ? 2 : 3;
    if (const auto v = ini.get("wheel", "rotation"))
        if (const float r = float(std::atof(v->c_str())); r > 0) w.rotation = std::clamp(r, 90.0f, 1440.0f);
    return w;
}

void WheelSettings::save(gt3r::IniDocument& ini) const {
    ini.set("wheel", "kind", wheel == 2 ? "driving_force" : "driving_force_pro");
    ini.set("wheel", "rotation", std::to_string(int(std::lround(rotation))));
}

std::string engine_word(std::string_view word) { return word == "original" ? "gt3" : std::string(word); }
std::string our_word(std::string_view engine) { return engine == "gt3" ? "original" : std::string(engine); }

namespace {

// Binding sets kept from before Nitrous was a control of its own on pads and keyboards (no [input] nitrous_control): it was on
// the race's Down, which keeps the driving line alone, and on R1 and a keyboard's F whatever was bound. What the player bound
// to Down goes to Nitrous; a set that bound nothing there gets the default, unless that input does something else in it.
void split_nitrous(gt3r::IniDocument& ini) {
    if (ini.get("input", "nitrous_control")) return;
    const std::string nitrous = gt3r::extra_control(kNitrousControl).to_string();
    struct Set {
        const char* name;
        const char* line;  // the layout's own input on Down
        const char* usual; // Nitrous' default
    };
    // (a joystick's set has no defaults, and may be taken for a wheel's later, whose Down looks back: its Down stays as well)
    for (const Set& set : {Set{"player1.race", "pad.dpdown", "pad.rightshoulder"}, Set{"player2.race", "pad.dpdown", "pad.rightshoulder"},
                           Set{"player1.keyboard.race", "", "key.F"}, Set{"player2.keyboard.race", "", ""}, Set{"player1.joystick.race", nullptr, ""},
                           Set{"player2.joystick.race", nullptr, ""}}) {
        const gt3r::IniDocument::Section* section = ini.find(set.name);
        if (!section || section->entries.empty() || ini.get(set.name, nitrous)) continue;
        std::vector<std::string> bound;
        bool line = false;
        std::string inputs; // every input of the set
        for (const auto& [target, sources] : section->entries) {
            inputs += sources + " | ";
            if (target != "Down") continue;
            for (size_t at = 0; at <= sources.size();) {
                const size_t end = std::min(sources.find('|', at), sources.size());
                std::string one = sources.substr(at, end - at);
                one.erase(0, one.find_first_not_of(' '));
                one.erase(one.find_last_not_of(' ') + 1);
                if (set.line && *set.line && one == set.line) line = true;
                else if (!one.empty()) bound.push_back(one);
                at = end + 1;
            }
        }
        const auto used = [&inputs](std::string_view input) { return !input.empty() && (inputs + " ").find(std::string(input) + " ") != std::string::npos; };
        std::string to;
        for (const std::string& one : bound) to += (to.empty() ? "" : " | ") + one;
        if (to.empty() && *set.usual) to = !used(set.usual) ? set.usual : line ? set.line : "";
        if (!bound.empty() && set.line) {
            if (line || (*set.line && !used(set.line))) ini.set(set.name, "Down", set.line);
            else ini.remove(set.name, "Down");
        }
        if (!to.empty()) ini.set(set.name, nitrous, to);
    }
}

} // namespace

void translate_config(gt3r::IniDocument& ini) {
    split_nitrous(ini);
    constexpr std::pair<const char*, const char*> kWords[] = {{"player1", "race"}, {"player1", "rumble"}, {"player2", "race"}, {"player2", "rumble"}, {"ffb", "wheel_mode"}};
    for (const auto& [section, key] : kWords)
        if (const auto v = ini.get(section, key); v && *v == "original") ini.set(section, key, engine_word(*v));
}

void save_config(const gt3r::InputManager& input, gt3r::IniDocument& ini) {
    input.save(ini);
    ini.set("input", "nitrous_control", "on"); // (its binding sets have Nitrous as its own control: split_nitrous)
    constexpr std::pair<const char*, const char*> kWords[] = {{"player1", "race"}, {"player1", "rumble"}, {"player2", "race"}, {"player2", "rumble"}, {"ffb", "wheel_mode"}};
    for (const auto& [section, key] : kWords)
        if (const auto v = ini.get(section, key)) ini.set(section, key, our_word(*v));
}

const std::vector<std::pair<std::string, std::string>>& switch_race_bindings() {
    // The Switch's controls. libnx reads ZL and ZR as buttons, never as an analog value, so a trigger
    // there is all or nothing: the throttle and the brake are the right stick's halves, which are analog
    // on every controller, with the triggers as an alternative. The stick's up is the negative half (SDL's
    // Y axis is up-negative; libnx's is up-positive and the SDL driver in the fork inverts it).
    static const std::vector<std::pair<std::string, std::string>> bindings = {
        {"Cross", "pad.righty- deadzone=0.08 | pad.righttrigger"}, // accelerate
        {"Square", "pad.righty+ deadzone=0.08 | pad.lefttrigger"},  // brake
        {"LX", "pad.leftx deadzone=0.08"},                          // steer
        {"LY", "pad.lefty deadzone=0.08"},
        // Free-look camera axes RX / RY are intentionally unbound by default on Switch:
        // left-stick Y caused rightward camera drift whenever steering pulled slightly down
        // (atan2(0, -y) = +pi in DriveCamera), and right-stick X conflicted with right-stick Y
        // analog throttle/brake. R3 (L1) still looks back, and players can bind look axes in Controls.
        {"Circle", "pad.east"},                                     // handbrake (B)
        {"Triangle", "pad.leftshoulder"},                           // reverse (L)
        {"R2", "pad.south"},                                        // shift up (A)
        {"L2", "pad.west"},                                         // shift down (X)
        {"R1", "pad.north"},                                        // change view (Y)
        {"L1", "pad.rightstick"},                                   // look back
        {"Start", "pad.start"},                                     // pause (+)
        {"Up", "pad.dpup"},
        {"Down", "pad.dpdown"},
        {"Left", "pad.dpleft"},
        {"Right", "pad.dpright"},
    };
    return bindings;
}

void apply_platform_defaults(gt3r::IniDocument& ini) {
#if defined(SDL_PLATFORM_SWITCH)
    const bool want = true;
#else
    const char* v = SDL_getenv("GT4R_SWITCH_CONTROLS");
    const bool want = v && *v == '1'; // (the tests ask for the Switch's controls on any platform)
#endif
    if (!want) return;
    // Apply Switch defaults & legacy camera-drift migration to both Player 1 and Player 2.
    const auto norm = [](std::optional<std::string> s) { return s ? gt3r::to_lower(gt3r::trim(*s)) : std::string(); };
    for (int p = 1; p <= 2; ++p) {
        const std::string psec = "player" + std::to_string(p);
        const std::string rsec = psec + ".race";
        if (ini.find(rsec)) {
            if (norm(ini.get(rsec, "RY")) == "pad.lefty deadzone=0.08") {
                ini.remove(rsec, "RY");
                if (norm(ini.get(rsec, "RX")) == "pad.rightx deadzone=0.08" &&
                    norm(ini.get(rsec, "Cross")).find("pad.righty-") != std::string::npos) {
                    ini.remove(rsec, "RX");
                }
                LOG_INFO("Controls: migrated legacy Switch race bindings for %s (removed RY=pad.lefty camera drift)", psec.c_str());
            }
            continue;
        }
        for (const auto& [target, sources] : switch_race_bindings()) ini.set(rsec, target, sources);
        ini.set(psec, "race", "modern");
    }
    LOG_INFO("Controls: the right stick up accelerates, down brakes (ZR and ZL do too, at full)");
}

SwitchPadStatus switch_pad_status(int player) {
    SwitchPadStatus out;
#ifdef __SWITCH__
    if (player < 0 || player > 7) return out;
    u32 style = 0;
    if (player == 0) {
        const u32 s_no1 = hidGetNpadStyleSet(HidNpadIdType_No1);
        const u32 s_hh = hidGetNpadStyleSet(HidNpadIdType_Handheld);
        style = s_no1 ? s_no1 : s_hh;
        out.handheld = (s_no1 == 0 && s_hh != 0);
    } else {
        style = hidGetNpadStyleSet(static_cast<HidNpadIdType>(HidNpadIdType_No1 + player));
    }
    if (style == 0) return out;
    out.connected = true;
    const bool is_full = (style & (HidNpadStyleTag_NpadHandheld | HidNpadStyleTag_NpadFullKey |
                                   HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadGc |
                                   HidNpadStyleTag_NpadSystemExt)) != 0;
    if (style & HidNpadStyleTag_NpadHandheld) out.kind = "handheld", out.handheld = true;
    else if (style & HidNpadStyleTag_NpadFullKey) out.kind = "pro";
    else if (style & HidNpadStyleTag_NpadJoyDual) out.kind = "joy_dual";
    else if (style & HidNpadStyleTag_NpadGc) out.kind = "gc";
    else if (!is_full && (style & HidNpadStyleTag_NpadJoyLeft)) out.kind = "joy_left", out.single_joycon = true;
    else if (!is_full && (style & HidNpadStyleTag_NpadJoyRight)) out.kind = "joy_right", out.single_joycon = true;
    else out.kind = "other";
#else
    (void)player;
#endif
    return out;
}

bool switch_open_2p_controller_applet(const char* p1_label, const char* p2_label) {
#ifdef __SWITCH__
    // Ensure horizontal hold mode is enabled so detached single Joy-Cons can pair via SL+SR.
    hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 2;
    arg.hdr.player_count_max = 2;
    arg.hdr.enable_take_over_connection = 1;
    arg.hdr.enable_left_justify = 1;
    arg.hdr.enable_permit_joy_dual = 1;
    // CRITICAL: enable_single_mode MUST be 0 for multiplayer! In Horizon OS / libnx,
    // enable_single_mode = 1 forces 1-PLAYER ONLY mode and overrides player_count_min/max.
    arg.hdr.enable_single_mode = 0;
    arg.hdr.enable_identification_color = 1;
    arg.identification_color[0] = {45, 160, 255, 255};
    arg.identification_color[1] = {255, 95, 75, 255};
    if (p1_label || p2_label) {
        arg.enable_explain_text = 1;
        if (p1_label) hidLaSetExplainText(&arg, p1_label, HidNpadIdType_No1);
        if (p2_label) hidLaSetExplainText(&arg, p2_label, HidNpadIdType_No2);
    }
    HidLaControllerSupportResultInfo info{};
    const Result rc = hidLaShowControllerSupportForSystem(&info, &arg, false);
    LOG_INFO("Switch 2P controller applet finished: rc=0x%x players=%d", unsigned(rc), int(info.player_count));
    return R_SUCCEEDED(rc);
#else
    (void)p1_label;
    (void)p2_label;
    return false;
#endif
}

void log_controllers() {
    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
        const bool opened = g == nullptr;
        if (opened) g = SDL_OpenGamepad(ids[i]);
        if (!g) continue;
        const char* name = SDL_GetGamepadName(g);
        const char* mapping = SDL_GetGamepadMapping(g);
        LOG_INFO("Controller %d: %s", i, name ? name : "(unnamed)");
        LOG_INFO("  mapping: %s", mapping ? mapping : "(none)");
        if (opened) SDL_CloseGamepad(g);
    }
    SDL_free(ids);
}

void register_extra_controls() {
    gt3r::clear_extra_controls();
    gt3r::name_extra_control(kNitrousControl, "Nitrous");
    gt3r::add_extra_control_default(kNitrousControl, "wheel", true, "joy.button6");
    for (const char* pad : {"pad", "quest"}) gt3r::add_extra_control_default(kNitrousControl, pad, true, "pad.rightshoulder");
    gt3r::add_extra_control_default(kNitrousControl, "keyboard", true, "key.F");
}

bool nitrous_held(const gt3r::InputManager& input, int player) {
    return input.race_pad(player).extra_down(kNitrousControl) || input.pad(player).extra_down(kNitrousControl);
}

namespace {

// The race pad's control that does what an action does (modern_input); nullopt: none does.
std::optional<gt3r::PadTarget> race_target(ButtonAction a) {
    gt3r::PadTarget t;
    t.kind = gt3r::PadTarget::Kind::Button;
    switch (a) {
    case ButtonAction::SteerLeft: t.button = PadButton::Left; break;
    case ButtonAction::SteerRight: t.button = PadButton::Right; break;
    case ButtonAction::ShiftDown: t.button = PadButton::L2; break;
    case ButtonAction::ShiftUp: t.button = PadButton::R2; break;
    case ButtonAction::Accel: t.button = PadButton::Cross; break;
    case ButtonAction::Brake: t.button = PadButton::Square; break;
    case ButtonAction::SideBrake: t.button = PadButton::Circle; break;
    case ButtonAction::ReverseGear: t.button = PadButton::Triangle; break;
    case ButtonAction::Special: return gt3r::extra_control(kNitrousControl);
    case ButtonAction::LicenseBestLine: t.button = PadButton::Down; break;
    case ButtonAction::PlayView: t.button = PadButton::R1; break;
    case ButtonAction::BackView: t.button = PadButton::L1; break;
    case ButtonAction::Ghost: t.button = PadButton::Up; break;
    case ButtonAction::Pause: t.button = PadButton::Start; break;
    default: return std::nullopt;
    }
    return t;
}
std::optional<gt3r::PadTarget> race_target(AxisAction a, gt3r::InputSource::Half half) {
    switch (a) {
    case AxisAction::Steer: {
        gt3r::PadTarget t;
        t.kind = gt3r::PadTarget::Kind::Axis, t.axis = PadAxis::LX, t.half = half;
        return t;
    }
    case AxisAction::ShiftDown: return race_target(ButtonAction::ShiftDown);
    case AxisAction::ShiftUp: return race_target(ButtonAction::ShiftUp);
    case AxisAction::Accel: return race_target(ButtonAction::Accel);
    case AxisAction::Brake: return race_target(ButtonAction::Brake);
    case AxisAction::SideBrake: return race_target(ButtonAction::SideBrake);
    case AxisAction::ReverseGear: return race_target(ButtonAction::ReverseGear);
    default: return std::nullopt;
    }
}

// The settings' names of the pad's buttons and sticks (button_names, axis_names).
std::string_view settings_name(PadButton b) {
    switch (b) {
    case PadButton::Left: return "LEFT";
    case PadButton::Right: return "RIGHT";
    case PadButton::Up: return "UP";
    case PadButton::Down: return "DOWN";
    case PadButton::Triangle: return "TRIANGLE";
    case PadButton::Circle: return "CIRCLE";
    case PadButton::Cross: return "CROSS";
    case PadButton::Square: return "SQUARE";
    case PadButton::L1: return "L1";
    case PadButton::R1: return "R1";
    case PadButton::L2: return "L2";
    case PadButton::R2: return "R2";
    case PadButton::L3: return "L3";
    case PadButton::R3: return "R3";
    case PadButton::Start: return "START";
    case PadButton::Select: return "SELECT";
    default: return "";
    }
}
std::string settings_name(PadAxis a, gt3r::InputSource::Half half) {
    std::string n = a == PadAxis::LX ? "LX" : a == PadAxis::LY ? "LY" : a == PadAxis::RX ? "RX" : "RY";
    if (half != gt3r::InputSource::Half::Full) n += half == gt3r::InputSource::Half::Negative ? "F" : "L"; // (F left or up)
    return n;
}

// The keys the player's button configuration of a device gives an action, pressed on the port.
void press_keys(GamePort& port, const PortConfig& config, Device d, ButtonAction action) {
    const std::span<const std::string_view> names = button_names(d);
    for (const std::string& key : keys_with(config.of(d), d, action))
        for (size_t i = 0; i < names.size(); ++i)
            if (names[i] == key)
                if (const int bit = button_bit(d, i); bit > 0) port.set(bit);
}

} // namespace

std::vector<gt3r::Binding> original_race_copy(const gt3r::Binding& menu) {
    using Half = gt3r::InputSource::Half;
    static const DeviceConfig original = default_config(Device::DualShock2);
    const gt3r::PadTarget& t = menu.target;
    const auto as = [&menu](const gt3r::PadTarget& to) {
        gt3r::Binding b = menu;
        b.target = to;
        return b;
    };
    if (t.kind == gt3r::PadTarget::Kind::Button) {
        if (t.button == PadButton::Start) return {menu}; // (the pause is the port's menu button, whatever the configuration)
        const auto to = race_target(ButtonAction(get_button(original, Device::DualShock2, settings_name(t.button))));
        if (!to) return {};
        return {as(*to)};
    }
    if (t.kind != gt3r::PadTarget::Kind::Axis) return {menu};
    const auto axis = [&](Half half) { return AxisAction(get_axis(original, Device::DualShock2, settings_name(t.axis, half))); };
    std::vector<gt3r::Binding> out;
    if (t.half != Half::Full) {
        // A key or a half of a stick on a half: what that half does, else the whole axis' action that way.
        AxisAction a = axis(t.half);
        if (a == AxisAction::None) a = axis(Half::Full);
        if (const auto to = race_target(a, t.half)) out.push_back(as(*to));
        return out;
    }
    // A whole stick: its own action, and each half's on that half of it.
    if (const auto to = race_target(axis(Half::Full), Half::Full)) out.push_back(as(*to));
    for (const Half half : {Half::Negative, Half::Positive})
        if (const auto to = race_target(axis(half), half)) {
            gt3r::Binding b = as(*to);
            if (b.source.half == Half::Full) b.source.half = half;
            out.push_back(b);
        }
    return out;
}

void register_original_race_copy() { gt3r::set_menu_race_copy(original_race_copy); }

namespace {
// A button of the on-screen driving controls held: its pad button taken off `pad`.
bool take_touch_button(const gt3r::TouchControls& controls, gt3r::PadState& pad, std::string_view key, PadButton button) {
    if (controls.layout() != gt3r::TouchLayout::Driving) return false;
    const auto& w = controls.widgets();
    if (std::none_of(w.begin(), w.end(), [key](const gt3r::TouchControls::Widget& c) { return c.active && std::string_view(c.key) == key; })) return false;
    pad.buttons &= u16(~(1u << unsigned(button)));
    pad.pressure[size_t(button)] = 0;
    return true;
}
} // namespace

bool take_touch_camera(const gt3r::TouchControls& controls, gt3r::PadState& pad) { return take_touch_button(controls, pad, "drive.camera", PadButton::R1); }
bool take_touch_look_back(const gt3r::TouchControls& controls, gt3r::PadState& pad) { return take_touch_button(controls, pad, "drive.look", PadButton::L1); }

std::optional<std::array<float, 2>> take_touch_look(const gt3r::TouchControls& controls, gt3r::PadState& pad) {
    // (the driving layout points the right stick only while a finger looks around, and then a whole push of it)
    if (controls.layout() != gt3r::TouchLayout::Driving) return std::nullopt;
    const float x = pad.axis_fine(PadAxis::RX), y = pad.axis_fine(PadAxis::RY);
    if (x == 0 && y == 0) return std::nullopt;
    pad.set_axis(PadAxis::RX, 0), pad.set_axis(PadAxis::RY, 0);
    return std::array<float, 2>{x, -y};
}

bool console_layout(const gt3r::InputManager& input, int player) { return input.race_uses_menu_pad(player); }

GamePort pad_port(const PadState& menu, const PadState& race) {
    GamePort port;
    port.pad = GamePort::Pad::DualShock; // (a pad without a DualShock 2's pressures: its buttons are pressed or not)
    port.buttons = u64(menu.buttons) << kPadSelect;
    for (PadAxis a : {PadAxis::LX, PadAxis::LY, PadAxis::RX, PadAxis::RY}) {
        const size_t at = a == PadAxis::RX ? 0 : a == PadAxis::RY ? 1 : a == PadAxis::LX ? 2 : 3;
        const PadState& from = a == PadAxis::LX ? race : menu; // (the steering's dead zone and curve are the race's)
        port.axis[at] = from.axis(a);
        port.fine[at] = from.axis_fine(a);
    }
    port.make_halves();
    // Ours: a half over the whole of a byte (0 .. 255, not the console's 0 .. 127), so a stick pushed fully reaches the full
    // pedal. The program reads a half through the pressures' table, where 127 is half the travel.
    for (size_t i = 16; i < 24; ++i) port.axis[i] = s16((port.axis[i] * 255 + 63) / 127);
    // A button pressed part way (an analog source on it: a trigger, a stick, a pedal) is its travel; pressed fully, the button.
    constexpr PadButton kTravel[12] = {PadButton::Left,  PadButton::Right, PadButton::Up, PadButton::Down, PadButton::Triangle, PadButton::Circle,
                                       PadButton::Cross, PadButton::Square, PadButton::L1, PadButton::R1,  PadButton::L2,       PadButton::R2};
    for (size_t i = 0; i < 12; ++i)
        if (menu.down(kTravel[i]) && menu.press(kTravel[i]) < 255) port.travel[i] = float(menu.press(kTravel[i])) / 255.0f;
    return port;
}

GamePort wheel_port(const PadState& menu, const PadState& race, const WheelSettings& wheel) {
    GamePort port;
    port.wheel = wheel.wheel;
    port.axis[24] = wheel_axis(wheel.wheel, race.axis_fine(PadAxis::LX), wheel.rotation);
    port.axis[25] = race.down(PadButton::Cross) ? race.press(PadButton::Cross) : 0;
    port.axis[26] = race.down(PadButton::Square) ? race.press(PadButton::Square) : 0;
    // (Cross and Square are the pedals; the two paddles are the wheel layout's L1 and R1)
    constexpr std::pair<PadButton, int> kButtons[] = {
        {PadButton::Left, kWheelLeft}, {PadButton::Right, kWheelRight}, {PadButton::Up, kWheelUp}, {PadButton::Down, kWheelDown}, {PadButton::Triangle, kWheelTriangle},
        {PadButton::Circle, kWheelCircle}, {PadButton::L1, kWheelL}, {PadButton::R1, kWheelR}, {PadButton::L3, kWheelL3}, {PadButton::R3, kWheelR3}, {PadButton::Start, kWheelStart}};
    for (const auto& [button, bit] : kButtons)
        if (race.down(button)) port.set(bit);
    // (a lever: the Driving Force Pro's, or the Driving Force's lower paddles)
    if (race.down(PadButton::R2)) port.set(wheel.wheel == 3 ? kWheelShiftUp : kWheelR2);
    if (race.down(PadButton::L2)) port.set(wheel.wheel == 3 ? kWheelShiftDown : kWheelL2);
    if (menu.down(PadButton::Select)) port.set(kWheelSelect);
    return port;
}

void press_mouse_pedals(GamePort& port, const PadState& race, const PortConfig& config) {
    const std::span<const std::string_view> names = button_names(Device::DualShock2);
    for (const auto& [button, action] : {std::pair{PadButton::Cross, ButtonAction::Accel}, std::pair{PadButton::Square, ButtonAction::Brake}}) {
        if (!race.down(button)) continue;
        const u8 pressed = race.press(button);
        for (const std::string& key : keys_with(config.of(Device::DualShock2), Device::DualShock2, action))
            for (size_t i = 0; i < names.size(); ++i) {
                if (names[i] != key) continue;
                const int bit = button_bit(Device::DualShock2, i);
                if (bit <= 0) continue;
                // (the port's travel is by the settings' place, Left .. R2: the DualShock 2's first 12 names)
                float* travel = i < port.travel.size() ? &port.travel[i] : nullptr;
                const bool full = port.button(bit) && (!travel || std::isnan(*travel));
                port.set(bit);
                if (!travel || full) continue;
                if (pressed == 255) *travel = NAN;
                else *travel = std::isnan(*travel) ? float(pressed) / 255.0f : std::max(*travel, float(pressed) / 255.0f);
            }
    }
}

RaceInput modern_input(const PadState& menu, const PadState& race) {
    RaceInput in;
    const auto axis = [](u8 pressure) { return s32(pressure) * 32767 / 255; };
    if (race.down(PadButton::Left)) press(in, ButtonAction::SteerLeft);
    if (race.down(PadButton::Right)) press(in, ButtonAction::SteerRight);
    if (in.frame.steer == 0) move(in, 2, AxisAction::Steer, s32(std::lround(std::clamp(race.axis_fine(PadAxis::LX), -1.0f, 1.0f) * 32767.0f)));
    if (race.down(PadButton::Cross)) move(in, 2, AxisAction::Accel, axis(race.press(PadButton::Cross)));
    if (race.down(PadButton::Square)) move(in, 2, AxisAction::Brake, axis(race.press(PadButton::Square)));
    if (race.down(PadButton::Circle)) press(in, ButtonAction::SideBrake);
    if (race.down(PadButton::Triangle)) {
        if (const u8 p = race.press(PadButton::Triangle); p < 255) move(in, 2, AxisAction::ReverseGear, axis(p));
        else press(in, ButtonAction::ReverseGear);
    }
    if (race.down(PadButton::R2)) press(in, ButtonAction::ShiftUp);
    if (race.down(PadButton::L2)) press(in, ButtonAction::ShiftDown);
    if (race.down(PadButton::R1)) press(in, ButtonAction::PlayView);
    if (race.down(PadButton::L1)) press(in, ButtonAction::BackView);
    if (race.down(PadButton::Up)) press(in, ButtonAction::Ghost);
    if (race.down(PadButton::Down)) press(in, ButtonAction::LicenseBestLine); // (the console's R3 looks back here)
    // (the nitrous is the Nitrous control's alone: read_player)
    if (menu.down(PadButton::Select)) press(in, ButtonAction::PlayView);
    if (race.down(PadButton::Start)) press(in, ButtonAction::Pause);
    in.stick = {race.axis_fine(PadAxis::LX), -race.axis_fine(PadAxis::LY), race.axis_fine(PadAxis::RX), -race.axis_fine(PadAxis::RY)};
    in.gear_gates = race.gears;
    in.has_clutch = race.has_clutch;
    in.frame.clutch = race.clutch;
    if (in.has_clutch) in.frame.flags |= sim::rules::kPadClutch;
    return in;
}

RaceInput read_player(const gt3r::InputManager& input, int player, const WheelSettings& wheel, Mode mode, bool trigger_sensitivity) {
    const PortConfig config; // (the game's own assignments; a saved game's are not read)
    const PadState &menu = input.pad(player), &race = input.race_pad(player);
    const bool nitrous = nitrous_held(input, player);
    const auto finish = [&](RaceInput in) {
        in.gear_gates = race.gears;
        in.has_clutch = race.has_clutch;
        in.frame.clutch = race.clutch;
        if (in.has_clutch) in.frame.flags |= sim::rules::kPadClutch;
        return in;
    };
    if (input.wheel_steering(player)) {
        GamePort port = wheel_port(menu, race, wheel);
        if (nitrous) press_keys(port, config, wheel.wheel == 2 ? Device::Jaguar : Device::Cheetah, ButtonAction::Special);
        return finish(read_port(port, config, mode, trigger_sensitivity));
    }
    if (console_layout(input, player)) {
        GamePort port = pad_port(menu, race);
        if (input.mouse_steering(player) == gt3r::InputManager::MouseSteering::Pedals) press_mouse_pedals(port, race, config);
        if (nitrous) press_keys(port, config, Device::DualShock2, ButtonAction::Special);
        return finish(read_port(port, config, mode, trigger_sensitivity));
    }
    if (mode == Mode::Watch) return finish({});
#ifdef __SWITCH__
    // Automatic ergonomic horizontal single Joy-Con racing controls (e.g. two detached Joy-Cons in 2P split-screen):
    // Read libnx JoyLeft / JoyRight state directly so horizontal stick rotation & SL/SR shoulder triggers work accurately.
    // Physical horizontal layout (rail + SL/SR on top, stick on left, 4 face buttons on right):
    //   Stick X (rotated from vertical Y): smooth analog steering
    //   Right face button (Down on L / X on R): Gas
    //   Bottom face button (Left on L / A on R): Brake
    //   Left face button (Up on L / B on R): Handbrake
    //   Top face button (Right on L / Y on R): Change View
    //   SL: Reverse / Shift Down, SR: Shift Up, Minus/Plus/Stick press: Pause
    if (const SwitchPadStatus sw = switch_pad_status(player); sw.connected && sw.single_joycon) {
        RaceInput in;
        const HidNpadIdType npad_id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
        float steer_x = 0.0f;
        u64 btns = 0;
        bool gas = false, brake = false, handbrake = false, view = false, sl = false, sr = false, pause = false;
        if (sw.kind == "joy_left") {
            HidNpadJoyLeftState st{};
            if (hidGetNpadStatesJoyLeft(npad_id, &st, 1) > 0) {
                // Left Joy-Con rotated 90 deg CCW (rail up): vertical +Y = left, vertical -Y = right.
                steer_x = -float(st.analog_stick_l.y) / 32767.0f;
                btns = st.buttons;
                gas       = (btns & HidNpadButton_Down) != 0;
                brake     = (btns & HidNpadButton_Left) != 0;
                handbrake = (btns & HidNpadButton_Up) != 0;
                view      = (btns & HidNpadButton_Right) != 0;
                sl        = (btns & HidNpadButton_LeftSL) != 0;
                sr        = (btns & HidNpadButton_LeftSR) != 0;
                pause     = (btns & (HidNpadButton_Minus | HidNpadButton_StickL)) != 0;
            }
        } else if (sw.kind == "joy_right") {
            HidNpadJoyRightState st{};
            if (hidGetNpadStatesJoyRight(npad_id, &st, 1) > 0) {
                // Right Joy-Con rotated 90 deg CW (rail up): vertical -Y = left, vertical +Y = right.
                steer_x = float(st.analog_stick_r.y) / 32767.0f;
                btns = st.buttons;
                gas       = (btns & HidNpadButton_X) != 0;
                brake     = (btns & HidNpadButton_A) != 0;
                handbrake = (btns & HidNpadButton_B) != 0;
                view      = (btns & HidNpadButton_Y) != 0;
                sl        = (btns & HidNpadButton_RightSL) != 0;
                sr        = (btns & HidNpadButton_RightSR) != 0;
                pause     = (btns & (HidNpadButton_Plus | HidNpadButton_StickR)) != 0;
            }
        }
        if (std::fabs(steer_x) >= 0.08f) {
            const float mag = (std::fabs(steer_x) - 0.08f) / 0.92f;
            const float norm_x = std::clamp(steer_x < 0 ? -mag : mag, -1.0f, 1.0f);
            move(in, 2, AxisAction::Steer, s32(std::lround(norm_x * 32767.0f)));
            in.stick[0] = norm_x;
        }
        if (gas) move(in, 2, AxisAction::Accel, 32767);
        if (brake) move(in, 2, AxisAction::Brake, 32767);
        if (handbrake) press(in, ButtonAction::SideBrake);
        if (view) press(in, ButtonAction::PlayView);
        if (sl) {
            press(in, ButtonAction::ShiftDown);
            press(in, ButtonAction::ReverseGear);
        }
        if (sr) press(in, ButtonAction::ShiftUp);
        if (pause) press(in, ButtonAction::Pause);
        if (mode == Mode::DriveNoDirections && (in.frame.flags & 1) == 0) in.frame.steer = 0;
        return finish(in);
    }
#endif
    RaceInput in = modern_input(menu, race);
    if (trigger_sensitivity) {
        auto scale_linear = [](u16 v) { return u16(std::min<s32>(s32(v) * 100 / 90, 0x1000)); };
        if (in.frame.flags & 2) in.frame.throttle = scale_linear(in.frame.throttle);
        if (in.frame.flags & 4) in.frame.brake = scale_linear(in.frame.brake);
    }
    if (nitrous) press(in, ButtonAction::Special);
    if (mode == Mode::DriveNoDirections && (in.frame.flags & 1) == 0) in.frame.steer = 0;
    return finish(in);
}

} // namespace gt4r::input
