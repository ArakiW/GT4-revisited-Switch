#include "gt4r/input/race_feedback.h"

#include "gt4r/sim/session.h"

#include <algorithm>
#include <cmath>

namespace gt4r::input {

namespace ex = gt3r::sim::exact;
namespace rules = sim::rules;

namespace {

// The throttle trigger's level from how far past their best the driven tires slip: nothing up to it (hard throttle often
// holds Gran Turismo 4's tires at their best), then a slow start and a rise to 0.6 at two and a half times it. A level
// under 0.05 sends nothing (an Xbox pad's impulse trigger plays any level at 0.3 or more).
float slip_level(float past) {
    const float x = std::clamp(past / 1.5f, 0.0f, 1.0f);
    const float level = 0.6f * x * std::sqrt(x);
    return level < 0.05f ? 0.0f : level;
}

// The slip of a driven tire as the shared engine measures it (VehicleTelemetry::traction_level) on Gran Turismo 4's tire
// records: 1 at its best.
float traction_at(const ex::Car& c, const sim::Extra& g, const rules::WheelLayout& l, int w) {
    const ex::Wheel& wh = c.w[size_t(w)];
    const rules::Tire& tire = rules::tire_record(g.tires, l, w, wh.surface);
    const float best = -tire.slip_drive.host(), peak = tire.peak_slip.host(), circle = wh.circle.host() * wh.peak_force.host();
    if (best <= 0 || peak <= 0) return 0;
    const float along = std::max(-wh.slip_ratio.host(), 0.0f) / best;
    const float angle = std::fabs(c.t[size_t(w)].slip_angle.host()) * wh.slip_fade.host() / peak;
    const float across = std::max(angle, circle > 0 ? std::hypot(wh.force_a.host(), wh.force_b.host()) / circle : 0.0f);
    return slip_level(std::hypot(along, across) - 1);
}

// The wheels the TCS reads (0x3F79A0's: by the drive layout, the front's, the rear's or all).
bool driven(const sim::Extra& g, const rules::WheelLayout& l, int w) {
    const u8 layout = g.drive.d.layout;
    const s8 fa = l.fore_aft[size_t(w)];
    return layout == 1 ? fa > 0 : layout == 0 || (layout >= 5 && layout < 8) ? fa < 0 : true;
}

bool surface_paved(u8 s) {
    return s == 0 || s == 1 || (s >= 7 && s <= 12) || (s >= 20 && s <= 22);
}

// Body-frame collision side from collide::Hit::part (-1 left .. +1 right; 0 front/rear center).
float hit_part_bias(s32 part) {
    if (part >= 0 && part < 8) {
        // Points 0,1,6,7 are right (+lx); 2,3,4,5 are left (-lx).
        return (part == 0 || part == 1 || part == 6 || part == 7) ? 1.0f : -1.0f;
    }
    if (part >= 8 && part < 16) {
        const s32 e = part - 8;
        if (e == 0 || e == 6 || e == 7) return 1.0f;
        if (e == 2 || e == 3 || e == 4) return -1.0f;
    }
    return 0.0f;
}

void mix_band(float& amp, float& freq, float add_amp, float add_freq) {
    if (add_amp <= 1e-4f) return;
    const float next = std::min(1.0f, std::hypot(amp, add_amp));
    // Weighted frequency toward whichever physical source currently dominates this band.
    const float w0 = amp * amp, w1 = add_amp * add_amp;
    freq = (w0 + w1 > 1e-6f) ? (freq * w0 + add_freq * w1) / (w0 + w1) : add_freq;
    amp = next;
}

} // namespace

CarFeel car_feel(const sim::Session& s, size_t car) {
    CarFeel f;
    if (car >= s.cars().size()) return f;
    const ex::Car& c = s.record(car);
    const sim::Extra& g = s.gt4_record(car);
    const bool gt4 = s.gt4_rules();
    f.pad_output = c.control != 1 && c.control != 2 && c.driver_kind == 0;
    f.speed = std::fabs(c.speed.host());
    f.throttle = c.throttle_pedal.host(), f.brake = c.brake_pedal.host();
    f.rumble = gt4 || s.prologue_rules() ? g.feel.pad[1] : u8(std::clamp(int(c.rumble), 0, 255));
    f.small = gt4 || s.prologue_rules() ? g.feel.pad[0] : 0;
    f.steer_force = std::clamp(float(0x80 - int(s.steer_force(car))) / 127.0f, -1.0f, 1.0f);
    f.gear = c.gear;
    f.rev_limiter = c.rev_limiter != 0;
    f.race_hold = c.race_hold != 0;
    f.lat_g = std::clamp(c.lat_g.host(), -2.5f, 2.5f);
    const rules::WheelLayout& l = s.wheel_layout(car);
    const int n = gt4 ? std::min<int>(l.count, 4) : 4;
    for (int w = 0; w < n; ++w) {
        const ex::Wheel& wh = c.w[size_t(w)];
        CarFeel::Wheel& o = f.wheels[size_t(w)];
        const float load_n = wh.load.host();
        o.grounded = load_n > 0;
        o.side = gt4 ? u8(l.side[size_t(w)] & 1) : u8(w & 1);
        o.slip_ratio = wh.slip_ratio.host();
        o.slide = wh.slip_intensity.host();
        const u8 surface = wh.surface;
        o.kerb = surface == 1 || surface == 10 || surface == 11 || surface == 21;
        o.offroad = o.grounded && !surface_paved(surface);
        o.bump = o.grounded ? std::clamp(std::max(0.0f, wh.damper_f.host()) / 19600.0f, 0.0f, 1.0f) : 0.0f;
        o.load = o.grounded ? std::clamp(load_n / 5000.0f, 0.0f, 1.5f) : 0.0f;
    }
    f.offroad = g.phases.soft_wheels != 0;
    if (gt4) {
        for (const sim::collide::Hit& h : s.hits()) {
            if (h.car != int(car) || h.kind == 2) continue;
            const float j = std::fabs(h.strength.host()) * (h.kind == 1 ? 15000.0f : 1.0f);
            if (j > f.impulse) {
                f.impulse = j;
                f.hit_bias = hit_part_bias(h.part);
            }
        }
        if (const float m = c.p.mass.host(); m > 0) f.impact = f.impulse / m;
        for (int w = 0; w < n; ++w) {
            const ex::Wheel& wh = c.w[size_t(w)];
            if (!(wh.load.host() > 0)) continue;
            if (f.throttle > 0.05f && driven(g, l, w)) f.traction = std::max(f.traction, traction_at(c, g, l, w));
            if (f.brake <= 0.05f) continue;
            const size_t axle = size_t(l.axle[size_t(w)] & 1);
            const float slip = wh.slip_ratio.host();
            const float target = rules::tire_record(g.tires, l, w, wh.surface).slip_brake.host() * g.aids.slip_scale[axle].host();
            if (target <= 0 || slip <= 0) continue;
            float level = 0.4f * std::clamp((slip / target - 0.85f) / 0.15f, 0.0f, 1.0f);
            if (const float over = slip - target; over > 0) {
                const float gain = g.aids.abs_gain[axle].host();
                level = 0.4f + 0.6f * std::min(1.0f, gain > 0 ? over * gain * wh.slip_gain.host() : over / 0.5f);
            }
            f.abs_level = std::max(f.abs_level, level);
        }
        // (the TCS holds the slip short of the tire's best: its cut counts by itself, by how much of the pedal it takes
        // away, but not a gear change's)
        if (g.aids.tcs_status == 2 && c.clutch != 3 && f.throttle > 0)
            f.traction = std::max(f.traction, slip_level(1.5f * std::clamp(1 - c.throttle.host() / f.throttle, 0.0f, 1.0f)));
        f.traction *= std::min(f.throttle * 2, 1.0f);
        f.understeer = std::clamp(g.aids.understeer.host(), 0.0f, 1.0f);
        f.oversteer = std::clamp(g.aids.oversteer.host(), 0.0f, 1.0f);
    } else {
        f.impact = s.cars()[car].contact * 8.0f; // (Prologue's step: its contact's strength, 0 .. 1; ❓ judged)
    }
    return f;
}

FeedbackOptions FeedbackOptions::from(const PortConfig& port, u8 wheel) {
    FeedbackOptions o;
    o.vibration = get_feedback(port.of(Device::DualShock2), Device::DualShock2, "ON") != 0;
    const Device d = wheel == 1 ? Device::Cougar : wheel == 2 ? Device::Jaguar : Device::Cheetah;
    o.wheel = get_feedback(port.of(d), d, "ON") != 0;
    return o;
}

void RaceFeedback::step(const CarFeel& feel, float dt) {
    feel_ = feel;
    gt3r::sim::VehicleState s;
    gt3r::sim::VehicleTelemetry t;
    s.speed_kmh = feel.speed * 3.6f;
    gt3r::race::RumbleModel::Events e;
    for (size_t w = 0; w < 4; ++w) {
        s.wheels[w].grounded = feel.wheels[w].grounded;
        s.wheels[w].slip_ratio = feel.wheels[w].slip_ratio;
        t.smoke[w] = feel.wheels[w].slide;
        e.kerb = e.kerb || (feel.wheels[w].grounded && feel.wheels[w].kerb);
    }
    e.offroad = feel.offroad, e.impact = feel.impact;
    t.pad_output = feel.pad_output, t.pad_rumble = feel.rumble;
    gt3r::sim::ControlInputs in;
    in.throttle = feel.throttle, in.brake = feel.brake;
    model_.update(s, &t, e, in, dt);
    jolt_ = std::max(jolt_, std::min(1.0f, feel.impulse / 5000.0f));

    // Advance Switch 3D HD Rumble envelopes and oscillators cleanly on each sim step.
    const float safe_dt = std::clamp(dt, 0.0f, 0.1f);
    constexpr float kTwoPi = 6.2831853f;
    if (has_prev_gear_ && feel.gear != prev_gear_ && feel.speed > 3.0f && !feel.race_hold) {
        shift_env_ = 1.0f;
    }
    prev_gear_ = feel.gear;
    has_prev_gear_ = true;
    shift_env_ = std::max(0.0f, shift_env_ - safe_dt / 0.055f);

    const float hit_level = std::clamp((feel.impact - 0.8f) / 11.0f, 0.0f, 1.0f);
    if (hit_level > hit_env_) {
        hit_env_ = hit_level;
        hit_side_ = feel.hit_bias;
    } else {
        hit_env_ = std::max(0.0f, hit_env_ - safe_dt / 0.16f);
    }

    const float kerb_hz = std::clamp(feel.speed * 0.95f, 8.0f, 34.0f);
    const float off_hz = std::clamp(feel.speed * 0.55f, 5.0f, 22.0f);
    kerb_phase_ = std::fmod(kerb_phase_ + kTwoPi * kerb_hz * safe_dt, kTwoPi);
    offroad_phase_ = std::fmod(offroad_phase_ + kTwoPi * off_hz * safe_dt, kTwoPi);
    pulse_phase_ = std::fmod(pulse_phase_ + kTwoPi * 13.5f * safe_dt, kTwoPi);

    age_ = 0;
}

gt3r::PadRumble RaceFeedback::rumble(bool original, bool dualsense) const {
    if (!original) return model_.rumble(false, dualsense);
    gt3r::PadRumble r;
    if (!feel_.pad_output) return r;
    r.small = (feel_.small & 1) ? 255 : 0, r.large = feel_.rumble;
    return r;
}

gt3r::InputManager::SwitchHdRumble RaceFeedback::hd_rumble(bool original) const {
    gt3r::InputManager::SwitchHdRumble out;
    if (!feel_.pad_output) return out;

    if (original) {
        // DualShock 2's eccentric motor has static friction below ~36/127, whereas Switch's
        // linear LRA reacts immediately to low values; apply a deadzone so normal throttle
        // doesn't produce an uninterrupted low-level buzz.
        const float large = std::clamp((float(feel_.rumble) - 36.0f) / 91.0f, 0.0f, 1.0f);
        const float small = (feel_.small & 1) ? 0.45f : 0.0f;
        out.l_amp_low = large * 0.85f;
        out.l_freq_low = 140.0f;
        out.l_amp_high = small * 0.6f;
        out.l_freq_high = 290.0f;
        out.r_amp_low = large * 0.72f;
        out.r_freq_low = 155.0f;
        out.r_amp_high = small;
        out.r_freq_high = 320.0f;
        return out;
    }

    const float speed_norm = std::clamp(feel_.speed / 55.0f, 0.0f, 1.0f); // ~200 km/h
    const float moving = std::clamp((feel_.speed - 0.8f) / 4.5f, 0.0f, 1.0f);

    float kerb_l = 0, kerb_r = 0;
    float off_l = 0, off_r = 0;
    float bump_l = 0, bump_r = 0;
    float slide_l = 0, slide_r = 0;
    bool any_grounded = false;

    for (const CarFeel::Wheel& w : feel_.wheels) {
        if (!w.grounded) continue;
        any_grounded = true;
        const bool right = (w.side != 0);
        const float lw = std::max(0.35f, w.load);
        if (w.kerb) {
            (right ? kerb_r : kerb_l) = std::max(right ? kerb_r : kerb_l, lw);
        }
        if (w.offroad) {
            (right ? off_r : off_l) = std::max(right ? off_r : off_l, lw);
        }
        // Ignore mild squat/dive pitch during normal digital-button acceleration/braking;
        // fire only on genuine road bumps, ruts, and crest landings.
        if (!feel_.race_hold && w.bump > 0.18f) {
            const float b = std::clamp((w.bump - 0.18f) / 0.82f, 0.0f, 1.0f);
            const float shaped = b * std::sqrt(b);
            (right ? bump_r : bump_l) = std::max(right ? bump_r : bump_l, shaped);
        }
        if (w.slide > 0.18f) {
            const float s = std::clamp((w.slide - 0.18f) / 0.82f, 0.0f, 1.0f) * std::min(1.0f, lw);
            (right ? slide_r : slide_l) = std::max(right ? slide_r : slide_l, s);
        }
    }
    // Prologue / fallback when soft_wheels is set without distinct unpaved wheel surface tags.
    if (feel_.offroad && off_l <= 0.0f && off_r <= 0.0f) {
        off_l = off_r = 0.75f;
    }

    // 1. Stereo kerb rumble strips: crisp rhythmic ridges isolated to Left or Right actuator.
    if ((kerb_l > 0.0f || kerb_r > 0.0f) && moving > 0.0f) {
        const float ridge = 0.62f + 0.38f * std::sin(kerb_phase_);
        const float k_lo_f = 112.0f + 56.0f * speed_norm;
        const float k_hi_f = 245.0f + 135.0f * speed_norm;
        const float kl = std::min(1.0f, kerb_l) * moving * ridge;
        const float kr = std::min(1.0f, kerb_r) * moving * ridge;
        // ~14% chassis bleed keeps one-sided kerbs unmistakably 3D without feeling disconnected.
        mix_band(out.l_amp_low, out.l_freq_low, (kl + kr * 0.14f) * 0.50f, k_lo_f);
        mix_band(out.l_amp_high, out.l_freq_high, (kl + kr * 0.10f) * 0.56f, k_hi_f);
        mix_band(out.r_amp_low, out.r_freq_low, (kr + kl * 0.14f) * 0.50f, k_lo_f);
        mix_band(out.r_amp_high, out.r_freq_high, (kr + kl * 0.10f) * 0.56f, k_hi_f);
    }

    // 2. Stereo off-road gravel / dirt / grass texture with subtle L/R phase offset.
    if ((off_l > 0.0f || off_r > 0.0f) && moving > 0.0f) {
        const float tex_l = 0.68f + 0.32f * std::sin(offroad_phase_);
        const float tex_r = 0.68f + 0.32f * std::sin(offroad_phase_ + 1.9f);
        const float o_lo_f = 78.0f + 46.0f * speed_norm;
        const float o_hi_f = 185.0f + 95.0f * speed_norm;
        const float ol = std::min(1.0f, off_l) * moving * tex_l;
        const float or_ = std::min(1.0f, off_r) * moving * tex_r;
        mix_band(out.l_amp_low, out.l_freq_low, (ol + or_ * 0.22f) * 0.44f, o_lo_f);
        mix_band(out.l_amp_high, out.l_freq_high, (ol + or_ * 0.18f) * 0.34f, o_hi_f);
        mix_band(out.r_amp_low, out.r_freq_low, (or_ + ol * 0.22f) * 0.44f, o_lo_f);
        mix_band(out.r_amp_high, out.r_freq_high, (or_ + ol * 0.18f) * 0.34f, o_hi_f);
    }

    // 3. Per-wheel suspension bumps / crest landings (damper compression).
    if (bump_l > 0.0f || bump_r > 0.0f) {
        const float b_lo_f = 92.0f + 42.0f * speed_norm;
        mix_band(out.l_amp_low, out.l_freq_low, (bump_l + bump_r * 0.20f) * 0.52f, b_lo_f);
        mix_band(out.r_amp_low, out.r_freq_low, (bump_r + bump_l * 0.20f) * 0.52f, b_lo_f);
    }

    // 4. Tire slip / cornering scrub / understeer & oversteer biased by loaded side.
    const float lat_bias = std::clamp(feel_.lat_g * 0.35f, -0.45f, 0.45f);
    const float raw_aid = std::max(feel_.understeer * 0.75f, feel_.oversteer * 0.90f);
    const float slip_aid = raw_aid > 0.22f ? std::clamp((raw_aid - 0.22f) / 0.78f, 0.0f, 1.0f) : 0.0f;
    const float sl = std::max(slide_l, slip_aid * (0.65f - lat_bias));
    const float sr = std::max(slide_r, slip_aid * (0.65f + lat_bias));
    if ((sl > 0.02f || sr > 0.02f) && moving > 0.0f) {
        const float s_hi_f = 260.0f + 95.0f * speed_norm;
        mix_band(out.l_amp_high, out.l_freq_high, sl * moving * 0.34f, s_hi_f);
        mix_band(out.r_amp_high, out.r_freq_high, sr * moving * 0.34f, s_hi_f);
        mix_band(out.l_amp_low, out.l_freq_low, sl * moving * 0.12f, 130.0f);
        mix_band(out.r_amp_low, out.r_freq_low, sr * moving * 0.12f, 130.0f);
    }

    // 5. Braking ABS pulsing (crisp 13.5 Hz tactile pedal chatter on heavy lockup only).
    if (feel_.abs_level > 0.40f && feel_.brake > 0.25f && feel_.speed > 5.0f) {
        const float pulse = std::sin(pulse_phase_) > 0.15f ? 1.0f : 0.0f;
        const float a = std::clamp((feel_.abs_level - 0.40f) / 0.60f, 0.0f, 1.0f) * moving * pulse;
        const float w_l = 0.85f - 0.15f * lat_bias;
        const float w_r = 0.85f + 0.15f * lat_bias;
        mix_band(out.l_amp_high, out.l_freq_high, a * w_l * 0.36f, 285.0f + 45.0f * feel_.abs_level);
        mix_band(out.r_amp_high, out.r_freq_high, a * w_r * 0.36f, 285.0f + 45.0f * feel_.abs_level);
        mix_band(out.l_amp_low, out.l_freq_low, a * w_l * 0.18f, 128.0f);
        mix_band(out.r_amp_low, out.r_freq_low, a * w_r * 0.18f, 128.0f);
    }

    // 6. Severe throttle wheelspin / tire hop (silent during normal digital-button acceleration).
    if (feel_.traction > 0.28f && feel_.throttle > 0.25f && feel_.speed > 2.5f) {
        const float hop = std::sin(pulse_phase_ * 1.4f) > 0.0f ? 1.0f : 0.15f;
        const float t = std::clamp((feel_.traction - 0.28f) / 0.72f, 0.0f, 1.0f) * hop;
        mix_band(out.l_amp_low, out.l_freq_low, t * 0.22f, 122.0f + 32.0f * t);
        mix_band(out.r_amp_low, out.r_freq_low, t * 0.22f, 122.0f + 32.0f * t);
        mix_band(out.l_amp_high, out.l_freq_high, t * 0.20f, 235.0f + 50.0f * t);
        mix_band(out.r_amp_high, out.r_freq_high, t * 0.20f, 235.0f + 50.0f * t);
    }

    // 7. Crisp mechanical gear-shift kick (55 ms).
    if (shift_env_ > 0.01f) {
        const float k = shift_env_ * shift_env_;
        mix_band(out.l_amp_low, out.l_freq_low, k * 0.34f, 138.0f);
        mix_band(out.r_amp_low, out.r_freq_low, k * 0.30f, 146.0f);
        mix_band(out.l_amp_high, out.l_freq_high, k * 0.22f, 290.0f);
        mix_band(out.r_amp_high, out.r_freq_high, k * 0.28f, 305.0f);
    }

    // 8. Subtle rev-limiter tap when bouncing off redline.
    if (feel_.rev_limiter && moving > 0.2f && !feel_.race_hold) {
        const float tap = std::sin(pulse_phase_ * 1.25f) > 0.0f ? 1.0f : 0.0f;
        mix_band(out.l_amp_high, out.l_freq_high, tap * 0.14f, 340.0f);
        mix_band(out.r_amp_high, out.r_freq_high, tap * 0.14f, 355.0f);
    }

    // 9. Directional 3D wall & car collision thump (strongest on impacted side).
    if (hit_env_ > 0.01f) {
        const float e = std::sqrt(hit_env_);
        const float left_w = std::clamp(0.68f - 0.36f * hit_side_, 0.28f, 1.0f);
        const float right_w = std::clamp(0.68f + 0.36f * hit_side_, 0.28f, 1.0f);
        const float h_lo_f = 72.0f + 42.0f * hit_env_;
        const float h_hi_f = 215.0f + 95.0f * hit_env_;
        mix_band(out.l_amp_low, out.l_freq_low, e * left_w * 0.92f, h_lo_f);
        mix_band(out.r_amp_low, out.r_freq_low, e * right_w * 0.92f, h_lo_f);
        mix_band(out.l_amp_high, out.l_freq_high, e * left_w * 0.52f, h_hi_f);
        mix_band(out.r_amp_high, out.r_freq_high, e * right_w * 0.52f, h_hi_f);
    }

    // 10. Only fall back to GT4's legacy pad rumble when no per-wheel telemetry is present;
    // GT4's pad[1] includes continuous fx_drive / fx_brake terms which otherwise cause a
    // constant flat buzz on Switch LRAs whenever digital throttle or brake is held.
    if (!any_grounded && feel_.rumble > 48) {
        const float base = std::clamp((float(feel_.rumble) - 48.0f) / 79.0f, 0.0f, 1.0f) * 0.32f;
        mix_band(out.l_amp_low, out.l_freq_low, base, 145.0f);
        mix_band(out.r_amp_low, out.r_freq_low, base * 0.92f, 152.0f);
    }

    return out;
}

gt3r::ForceFeedbackState RaceFeedback::force(const FeedbackOptions& options) const {
    gt3r::ForceFeedbackState f;
    f.speed_kmh = feel_.speed * 3.6f;
    f.brake = feel_.brake;
    if (feel_.pad_output) {
        f.abs_level = feel_.abs_level, f.traction = feel_.traction;
        f.steer_force = feel_.steer_force;
        f.jolt = jolt_;
        f.understeer = feel_.understeer, f.oversteer = feel_.oversteer;
    }
    f.triggers_on = options.vibration, f.wheel_on = options.wheel;
    return f;
}

void RaceFeedback::frame(gt3r::InputManager& input, int player, const FeedbackOptions& options, double dt) {
    if (!feeling() || !feel_.pad_output) return stop(input, player);
    age_ += dt;
    sent_ = true;
#if defined(SDL_PLATFORM_SWITCH) || defined(__SWITCH__)
    const float strength = std::clamp(input.rumble_strength(player), 0.0f, 2.0f);
    if (options.vibration && strength > 0.0f) {
        gt3r::InputManager::SwitchHdRumble q = hd_rumble(input.gt3_rumble(player));
        auto q_amp = [strength](float a) {
            return a <= 0.0f ? 0.0f : std::round(std::clamp(a * strength, 0.0f, 1.0f) * 50.0f) * 0.02f;
        };
        auto q_freq = [](float f) { return std::round(f * 0.5f) * 2.0f; };
        q.l_amp_low = q_amp(q.l_amp_low), q.l_freq_low = q_freq(q.l_freq_low);
        q.l_amp_high = q_amp(q.l_amp_high), q.l_freq_high = q_freq(q.l_freq_high);
        q.r_amp_low = q_amp(q.r_amp_low), q.r_freq_low = q_freq(q.r_freq_low);
        q.r_amp_high = q_amp(q.r_amp_high), q.r_freq_high = q_freq(q.r_freq_high);
        const bool same = has_last_hd_ && q.l_amp_low == last_hd_.l_amp_low && q.l_freq_low == last_hd_.l_freq_low &&
                          q.l_amp_high == last_hd_.l_amp_high && q.l_freq_high == last_hd_.l_freq_high &&
                          q.r_amp_low == last_hd_.r_amp_low && q.r_freq_low == last_hd_.r_freq_low &&
                          q.r_amp_high == last_hd_.r_amp_high && q.r_freq_high == last_hd_.r_freq_high;
        if (!same) {
            if (input.set_hd_rumble(player, q)) {
                last_hd_ = q;
                has_last_hd_ = true;
            } else {
                has_last_hd_ = false;
                input.set_rumble(player, rumble(input.gt3_rumble(player), input.dualsense(player)));
            }
        }
    } else {
        if (!has_last_hd_ || last_hd_.l_amp_low != 0.0f || last_hd_.l_amp_high != 0.0f ||
            last_hd_.r_amp_low != 0.0f || last_hd_.r_amp_high != 0.0f) {
            const gt3r::InputManager::SwitchHdRumble zero{};
            input.set_hd_rumble(player, zero);
            last_hd_ = zero;
            has_last_hd_ = true;
        }
        input.set_rumble(player, {});
    }
#else
    input.set_rumble(player, options.vibration ? rumble(input.gt3_rumble(player), input.dualsense(player)) : gt3r::PadRumble{});
#endif
    if (options.vibration || options.wheel) input.set_force_feedback(player, force(options));
    else input.stop_force_feedback(player);
    jolt_ = 0;
}

void RaceFeedback::stop(gt3r::InputManager& input, int player) {
    age_ = 1e9, jolt_ = 0;
    has_prev_gear_ = false;
    shift_env_ = 0;
    hit_env_ = 0;
    hit_side_ = 0;
    kerb_phase_ = 0;
    offroad_phase_ = 0;
    pulse_phase_ = 0;
    model_.reset();
    if (!sent_) return;
    sent_ = false;
#if defined(SDL_PLATFORM_SWITCH) || defined(__SWITCH__)
    last_hd_ = {};
    has_last_hd_ = false;
    input.set_hd_rumble(player, {});
#endif
    input.set_rumble(player, {});
    input.stop_force_feedback(player);
}

} // namespace gt4r::input
