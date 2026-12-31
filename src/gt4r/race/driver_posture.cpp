#include "gt4r/race/driver_posture.h"

#include "gt4r/formats/model/car_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gt4r::race::posture {

namespace ee = gt3r::ee;

FigureClass figure_class(int kind) {
    if (kind == 0) return FigureClass::None;
    if (kind == 0x10 || kind == 0x11) return FigureClass::Torso;
    if (kind == 0x20 || kind == 0x21) return FigureClass::Board;
    return FigureClass::Whole;
}

namespace {

F read_f(ByteSpan d, size_t o) { return F::raw(rd32(d, o)); }
V3 read_v(ByteSpan d, size_t o) { return {read_f(d, o), read_f(d, o + 4), read_f(d, o + 8)}; }

// The solver's frame: the car's with x and z negated.
V3 turned_about(V3 v) { return {-v.x, v.y, -v.z}; }

// The monster-truck-like car's own places (MTRGeometry), for the rider and the one behind.
void mtr_cockpit(Cockpit& c, bool second) {
    const auto v = [](float x, float y, float z) { return V3{f(x), f(y), f(z)}; };
    c.seat = second ? v(0, 0.250999987f, -0.497999996f) : v(0, 0.280999988f, 0.289999992f);
    const float px = second ? 0.152999997f : 0.0709999949f, py = second ? -0.0319999978f : 0.0229999982f, pz = second ? -0.520999968f : -1.25699997f;
    c.pedal[0] = v(-px, py, pz), c.pedal[1] = v(px, py, pz);
    const float wy = second ? 0.542999983f : 0.550999999f, wz = second ? -0.0239999983f : -0.813999951f;
    c.wheel = v(0, wy, wz);
    c.column = v(0, 0.246846989f, 0.969054997f);
    c.wheel_radius = f(0.189999998f);
    c.lever = c.place_6c = v(-0.220999986f, wy, wz);
    c.recline = f(second ? -0.367999971f : -0.242999986f);
    c.lever_scale = c.scale_78 = f(0.121299997f);
    c.handlebars = true;
    c.no_heave = true;
    const float gx = second ? -0.205999985f : -0.221599966f, gy = second ? 0.492499948f : 0.438399941f, gz = second ? -0.0229999982f : -0.867949843f;
    c.grip[0] = v(gx, gy, gz), c.grip[1] = v(-gx, gy, gz);
    const float ax = second ? -0.254183978f : -0.354090989f, ay = second ? -0.925774992f : -0.916163981f, az = second ? -0.27987799f : 0.187785f;
    c.grip_axis[0] = v(ax, ay, az), c.grip_axis[1] = v(-ax, ay, az);
}

// Kind 0x0A's (SpecialCarGeometry).
void special_cockpit(Cockpit& c) {
    const auto v = [](float x, float y, float z) { return V3{f(x), f(y), f(z)}; };
    c.seat = v(0, 0.375f, 0.099999994f);
    c.pedal[0] = v(-0.224999994f, 0.202999994f, 0.289999992f), c.pedal[1] = v(0.224999994f, 0.202999994f, 0.289999992f);
    c.wheel = v(0, 1.051f, -0.813999951f);
    c.column = v(0, 0.246846989f, 0.969054997f);
    c.wheel_radius = f(0.189999998f);
    c.lever = c.place_6c = v(-0.220999986f, 0.550999999f, -0.813999951f);
    c.recline = f(1.08155537f);
    c.handlebars = true;
}

// Detect Tourist Trophy motorcycle CAR4 files regardless of cockpit kind byte (TT uses 0x00, 0x40, 0x46, 0x50).
bool has_tt_bike_info(ByteSpan file, const car::CarFile& car) {
    if (!car.info || car.info + 0x54 > file.size()) return false;
    const u32 bi = rd32(file, car.info + 0x4C);
    if (!bi || bi + 0xE4 > file.size()) return false;
    auto rd_f32 = [&](u32 off) {
        float val = 0.0f;
        std::memcpy(&val, file.data() + bi + off, 4);
        return val;
    };
    const float f_rim = rd_f32(0x48), f_tr = rd_f32(0x4C);
    const float r_rim = rd_f32(0x54), r_tr = rd_f32(0x58);
    return f_rim > 0.10f && f_rim < 0.40f && f_tr > f_rim && f_tr < 0.55f &&
           r_rim > 0.10f && r_rim < 0.40f && r_tr > r_rim && r_tr < 0.55f;
}

// Transform a point or direction from TT's CB_SW 20 steering-head local frame into bike body space:
// M_20(steer) = Translate(steer_top) * RotateX(+rake) * RotateY(-steer).
V3 tt_m20_point(const Cockpit& c, V3 local, float steer) {
    const float cs = std::cos(steer), ss = std::sin(steer);
    const float x = local.x.host(), y = local.y.host(), z = local.z.host();
    const float x1 = x * cs - z * ss;
    const float y1 = y;
    const float z1 = x * ss + z * cs;
    const float cr = std::cos(c.rake_rad.host()), sr = std::sin(c.rake_rad.host());
    return {f(c.steer_top.x.host() + x1),
            f(c.steer_top.y.host() + y1 * cr - z1 * sr),
            f(c.steer_top.z.host() + y1 * sr + z1 * cr)};
}

V3 tt_m20_dir(const Cockpit& c, V3 local, float steer) {
    const float cs = std::cos(steer), ss = std::sin(steer);
    const float x = local.x.host(), y = local.y.host(), z = local.z.host();
    const float x1 = x * cs - z * ss;
    const float y1 = y;
    const float z1 = x * ss + z * cs;
    const float cr = std::cos(c.rake_rad.host()), sr = std::sin(c.rake_rad.host());
    const float ox = x1, oy = y1 * cr - z1 * sr, oz = y1 * sr + z1 * cr;
    const float len = std::sqrt(ox * ox + oy * oy + oz * oz);
    if (len < 1e-6f) return {f(0), f(-1), f(0)};
    return {f(ox / len), f(oy / len), f(oz / len)};
}

// Compute live rubber-grip centerlines and inward handlebar tube axes (pointing toward steering stem = thumb +Z)
// in bike body space for a given steering angle.
void tt_grips_for_steer(const Cockpit& c, float steer, V3 (&grip)[2], V3 (&bar_in)[2]) {
    for (int k = 0; k < 2; ++k) {
        V3 bar = tt_m20_dir(c, c.grip_axis_local[k], steer);
        // grip_axis_local points outward toward bar ends (-X left, +X right); invert so bar_in ALWAYS points inward
        // toward the steering stem (+X for left k=0, -X for right k=1 in bike space).
        float ix = -bar.x.host(), iy = -bar.y.host(), iz = -bar.z.host();
        if ((k == 0 && ix < 0.0f) || (k == 1 && ix > 0.0f)) ix = -ix, iy = -iy, iz = -iz;
        bar_in[k] = {f(ix), f(iy), f(iz)};
        grip[k] = tt_m20_point(c, c.grip_local[k], steer);
    }
}

// Tourist Trophy motorcycle cockpit (kinds 0x00, 0x40, 0x46, 0x50): read exact steering head, rake,
// saddle profile, CB_SW 20 clip-on grips & bar axes, and footpegs from bike_info (info +0x4C).
void tt_motorcycle_cockpit(Cockpit& c, ByteSpan file, const car::CarFile& car) {
    const auto v = [](float x, float y, float z) { return V3{f(x), f(y), f(z)}; };
    const u32 bi = (car.info && car.info + 0x50 <= file.size()) ? rd32(file, car.info + 0x4C) : 0;
    c.handlebars = true;
    c.no_heave = true;
    c.is_tt_bike = true;
    c.style = 2;
    c.wheel_radius = f(0.24f);
    c.column = v(0.0f, 0.40f, 0.916f);
    c.lever_scale = c.scale_78 = f(0.1213f);
    if (bi && bi + 0xE4 <= file.size()) {
        c.steer_top = read_v(file, bi + 0x04);
        const V3 steer_bot = read_v(file, bi + 0x10);
        c.rake_rad = f(std::atan2(-(steer_bot.z.host() - c.steer_top.z.host()),
                                  -(steer_bot.y.host() - c.steer_top.y.host())));
        c.seat_front = read_v(file, bi + 0x78);
        c.seat_center = read_v(file, bi + 0x84);
        c.seat_rear = read_v(file, bi + 0x90);
        c.grip_local[1] = read_v(file, bi + 0x9C);
        c.grip_axis_local[1] = read_v(file, bi + 0xA8);
        c.grip_local[0] = read_v(file, bi + 0xB4);
        c.grip_axis_local[0] = read_v(file, bi + 0xC0);
        c.peg[1] = read_v(file, bi + 0xCC);
        c.peg[0] = read_v(file, bi + 0xD8);
    } else {
        c.steer_top = v(0.0f, 0.5232f, -0.4920f);
        c.rake_rad = f(0.4416f);
        c.seat_front = v(0.0f, 0.4046f, 0.0934f);
        c.seat_center = v(0.0f, 0.4304f, 0.2672f);
        c.seat_rear = v(0.0f, 0.4857f, 0.4150f);
        c.grip_local[0] = v(-0.2433f, -0.0607f, -0.0007f);
        c.grip_local[1] = v(0.2433f, -0.0607f, -0.0007f);
        c.grip_axis_local[0] = v(-0.7984f, -0.2302f, 0.5564f);
        c.grip_axis_local[1] = v(0.7984f, -0.2302f, 0.5564f);
        c.peg[0] = v(-0.2159f, -0.0241f, 0.1947f);
        c.peg[1] = v(0.2159f, -0.0241f, 0.1947f);
    }
    // Rest-pose grips in body space (M_20(0) * grip_local) and inward bar axes (thumb +Z).
    tt_grips_for_steer(c, 0.0f, c.grip, c.grip_axis);
    // Forward-control scooters (kind 0x46) and cruisers have pegs well ahead of seat_center.
    c.tt_forward_pegs = (c.kind == 0x46) || (c.peg[0].z.host() < c.seat_center.z.host() - 0.22f);
    // e3rider00/rmrider00 LOWER_SPINE bottom sits 7.0 cm below PELVIS origin; placing PELVIS 5.5 cm above
    // the saddle crown (6.2 cm on wide scooter seats) seats the rider's glutes flush on the pad with zero air gap
    // and clear of seat_rear / tail cowl.
    const float t_seat = c.tt_forward_pegs ? 0.52f : 0.36f;
    const float seat_lift = c.tt_forward_pegs ? 0.062f : 0.055f;
    const float sx = c.seat_front.x.host() + (c.seat_center.x.host() - c.seat_front.x.host()) * t_seat;
    const float sy = c.seat_front.y.host() + (c.seat_center.y.host() - c.seat_front.y.host()) * t_seat + seat_lift;
    const float sz = c.seat_front.z.host() + (c.seat_center.z.host() - c.seat_front.z.host()) * t_seat - 0.030f;
    c.seat = v(sx, sy, sz);
    // Ankle targets offset above and behind footpegs so boot arch/ball (Z_local ~ +0.09 m, Y_local ~ -0.025 m)
    // rests squarely ON TOP of the footpegs/floorboards.
    const float ankle_up = c.tt_forward_pegs ? 0.052f : 0.044f;
    const float ankle_back = c.tt_forward_pegs ? 0.065f : 0.085f;
    for (int k = 0; k < 2; ++k)
        c.pedal[k] = v(c.peg[k].x.host(), c.peg[k].y.host() + ankle_up, c.peg[k].z.host() + ankle_back);
    c.wheel = {f(0.0f), c.grip[0].y, c.grip[0].z};
    c.lever = c.place_6c = c.grip[0];
    // Unified forward-lean angle derived from pelvis-to-grip geometry so elbows hold an athletic bend (~30-45 deg):
    // cruisers/scooters sit upright (~0.24-0.36 rad), streetbikes ~0.50-0.75, sport/GP bikes crouch ~0.92-1.12 rad.
    const float dy = c.grip[0].y.host() - c.seat.y.host();
    const float dz = c.seat.z.host() - c.grip[0].z.host();
    float base = std::clamp(0.48f + (dz - 0.40f) * 1.45f - dy * 1.45f, 0.22f, 1.06f);
    if (c.kind == 0x50) base = std::clamp(base + 0.08f, 0.88f, 1.12f); // GP racers crouch deeper
    c.recline = f(base);
    c.sport_tuck = f(c.tt_forward_pegs ? 0.10f : (base > 0.65f ? 0.22f : 0.18f));
}

} // namespace

Cockpit read_posture_cockpit(ByteSpan file, bool co_driver) {
    const car::CarFile car = car::CarFile::parse(file);
    if (!car.info || car.info + 0x58 > file.size()) throw FormatError("car file without an info block");
    Cockpit c;
    c.kind = file[car.info + 2];
    if (c.kind == 0x40 || c.kind == 0x46 || c.kind == 0x50 || has_tt_bike_info(file, car)) {
        tt_motorcycle_cockpit(c, file, car);
        return c;
    }
    const u32 parts = rd32(file, car.info + 0x50);
    if (!parts || parts + 0x100 > file.size()) throw FormatError("car file without a parts block");
    c.wheel = read_v(file, parts);
    c.column = read_v(file, parts + 0x0C);
    c.wheel_radius = read_f(file, parts + 0x18);
    c.pedal[0] = read_v(file, parts + 0x1C);
    c.pedal[1] = read_v(file, parts + 0x28);
    c.seat = read_v(file, parts + 0x34);
    c.recline = read_f(file, parts + 0x40);
    c.lever = read_v(file, parts + 0x4C);
    c.lever_pivot = read_v(file, parts + 0x58);
    c.lever_scale = read_f(file, parts + 0x64);
    c.place_6c = read_v(file, parts + 0x6C);
    c.scale_78 = read_f(file, parts + 0x78);
    c.place_7c = read_v(file, parts + 0x7C);
    if (c.kind == 0x0A) {
        special_cockpit(c);
    } else if (c.kind == 0x0F) {
        mtr_cockpit(c, co_driver);
    } else if (co_driver) { // moved to the other seat (0x38CDE8)
        const V3 other = read_v(file, parts + 0xC4);
        const V3 move = other.x == f(0) && other.y == f(0) && other.z == f(0) ? V3{-c.seat.x + -c.seat.x, f(0), f(0)} : other - c.seat;
        c.wheel = c.wheel + move;
        c.pedal[0] = c.pedal[0] + move;
        c.pedal[1] = c.pedal[1] + move;
        c.seat = c.seat + move;
    }
    c.lever_kind = rd16(file, parts + 0x6A);
    if (c.kind == 0x0A) c.style = 1;
    else if (c.kind == 0x0F) c.style = 2;
    else if (c.lever_kind >= 3 && c.lever_kind <= 5) c.style = c.lever_kind;
    return c;
}

void move_to_other_side(Cockpit& c) {
    const V3 move{-c.seat.x + -c.seat.x, f(0), f(0)};
    c.wheel = c.wheel + move;
    c.pedal[0] = c.pedal[0] + move;
    c.pedal[1] = c.pedal[1] + move;
    c.seat = c.seat + move;
    for (V3* p : {&c.lever, &c.place_6c, &c.place_third}) p->x = -p->x;
}

bool seat_driver(std::vector<Cockpit>& seats, bool left) {
    if (seats.empty()) return false;
    const Cockpit& driver = seats[0];
    if (driver.handlebars || driver.seat.x == f(0) || (driver.seat.x < f(0)) == left) return false;
    for (Cockpit& c : seats) move_to_other_side(c);
    return true;
}

void move_seats(std::vector<Cockpit>& seats, V3 seat) {
    if (seats.empty()) return;
    const V3 move = seat - seats[0].seat;
    for (Cockpit& c : seats) {
        for (V3* p : {&c.seat, &c.wheel, &c.pedal[0], &c.pedal[1], &c.lever, &c.place_6c, &c.place_third}) *p = *p + move;
        if (c.handlebars) c.grip[0] = c.grip[0] + move, c.grip[1] = c.grip[1] + move;
    }
}

DriverRecord blend_records(const DriverRecord& a, const DriverRecord& b, F t) {
    if (t == f(0)) return a;
    if (t == f(1)) return b;
    DriverRecord r;
    const F one = f(1), zero = f(0), rest = one - t;
    for (size_t i = 0; i < r.v.size(); ++i) r.v[i] = (a.v[i] * rest) + (b.v[i] * t);
    // Values that went round, and a hand that took a new grip.
    const F ra = clamp(a.at(0x1C), zero, one), rb = clamp(b.at(0x1C), zero, one);
    if (f(0.799999952f) < rb - ra) {
        const F v = (rb * t) + ((ra + one) * rest);
        r.at(0x1C) = v - ee::int_to_f(ee::to_int(v));
    }
    for (u32 k = 0; k < 2; ++k) {
        const u32 from = 0x48 + 4 * k, to = 0x40 + 4 * k, part = 0x50 + 4 * k;
        if (!(a.at(from) == a.at(to)) || b.at(from) == b.at(to)) continue;
        r.at(from) = b.at(from);
        r.at(to) = a.at(to);
        r.at(part) = clamp((clamp(b.at(part), zero, one) * t) + rest, zero, one);
    }
    const F pa = a.at(0xE0), pb = b.at(0xE0);
    if (f(0.5f) < pb - pa || f(0.5f) < pa - pb) {
        const s32 whole_b = ee::to_int(pb);
        const F whole_a = ee::int_to_f(ee::to_int(pa));
        const F v = (pb * t) + ((ee::int_to_f(whole_b) + (pa - whole_a)) * rest);
        const s32 n = ee::to_int(v);
        r.at(0xE0) = n == whole_b ? v : whole_a + (v - ee::int_to_f(n));
    }
    return r;
}

namespace {

// The places both postures share. Returns which hand changes gear (an index, 1 right).
int set_places(Places& p, const Cockpit& c, V3 seat_move) {
    for (int k = 0; k < 2; ++k) p.foot[k] = turned_about(c.pedal[k]);
    p.seat = turned_about(c.seat + seat_move);
    p.wheel = turned_about(c.wheel);
    set_column(p, turned_about(c.column));
    p.lever[0] = turned_about(c.lever);
    p.wheel_radius = c.wheel_radius;
    int hand = 0;
    if (c.handlebars) {
        p.handlebars = 1;
        for (int k = 0; k < 2; ++k) p.grip[k] = turned_about(c.grip[k]), p.grip_axis[k] = turned_about(c.grip_axis[k]);
        p.shift_hand = 0;
    } else if (c.wheel.x < c.lever.x) {
        p.shift_hand = 2;
        hand = 1;
    } else {
        p.shift_hand = 1;
    }
    p.steer_high = f(kHalfPi);
    p.steer_low = c.recline;
    return hand;
}

constexpr Quat half_turn() { return {F::raw(0), F::raw(0x3F800000), F::raw(0), F::raw(0)}; } // about y

} // namespace

PostureInput still_posture(const Cockpit& c) {
    PostureInput in;
    Controls& k = in.controls;
    Places& p = in.places;
    p.turn = mul(identity(), half_turn());
    const int hand = set_places(p, c, V3{});
    p.pos = V3{};
    k.wheel_angle = f(0);
    if (c.is_tt_bike) {
        k.tt_bike_rig = 1;
        k.fixed_recline = 1;
        k.recline_max = f(1.28f);
        k.recline = c.recline;
        k.spine_length = f(-0.025f);
        k.elbow[0] = k.elbow[1] = f(0.32f);
        k.knee[0] = k.knee[1] = f(0.18f);
        k.heel_tilt[0] = k.heel_tilt[1] = f(c.tt_forward_pegs ? -0.18f : 0.12f);
        k.head_yaw_range = f(0.85f);
        k.head_pitch = f(-0.06f);
        in.gaze.kind = 1;
        in.gaze.at = {c.seat.x, f(c.seat.y.host() + 0.55f), f(c.seat.z.host() - 12.0f)};
        return in;
    }
    if (c.handlebars && c.style == 2) k.recline_max = f(1.05f);
    const F a = p.steer_low + f(0);
    k.recline = k.fixed_recline ? a : clamp(a, k.recline_min, k.recline_max);
    k.elbow[hand] = k.elbow[!hand] = clamp(f(0.199999988f), f(0), f(1));
    in.gaze.kind = 1;
    in.gaze.at = {c.seat.x, c.seat.y, c.seat.z - f(5)};
    return in;
}

namespace {

// What a lever's turn does to the hand on it (0x3B1DB0's block and the three after it).
struct LeverMotion {
    F along{}, across{}; // +0x0C, +0x10: its two turns
    F foot[2]{};         // +0x58, +0x5C
};

LeverMotion lever_motion(int style, const DriverRecord& r) { // 0x3B1DB0
    LeverMotion m;
    if (style == 3) {
        m.across = r.at(0x24);
    } else if (style == 4 || style == 5) {
        m.along = r.at(0x24);
    } else {
        m.across = (r.at(0x20) * f(3.13999987f)) * f(0.0625f);
        m.along = (r.at(0x24) * f(3.13999987f)) * f(0.0625f);
    }
    if (style == 1) {
        m.foot[0] = m.foot[1] = r.at(0x14);
        const F w = r.at(0x34), zero = f(0), one = f(1);
        if (w < zero) m.foot[0] = m.foot[0] * (one - (clamp(-w / f(kHalfPi), zero, one) * f(0.5f)));
        else m.foot[1] = m.foot[1] * (one - (clamp(w / f(kHalfPi), zero, one) * f(0.5f)));
    }
    return m;
}

V3 lever_offset(const Cockpit& c, const LeverMotion& m) { // 0x3B21D8
    F s1, c1, s0, c0;
    ee::sincos(m.across, s1, c1);
    const F x = -c.lever_pivot.x, y = c.lever_pivot.y, z = -c.lever_pivot.z;
    const F w = (x * s1) + (y * c1);
    ee::sincos(m.along, s0, c0);
    return {(((x * c1) - (y * s1)) + c.lever_pivot.x) * c.lever_scale, (((w * c0) - (z * s0)) - c.lever_pivot.y) * c.lever_scale,
            (((w * s0) + (z * c0)) + c.lever_pivot.z) * c.lever_scale};
}

V3 column_lever_offset(const Cockpit& c, const LeverMotion& m) { // 0x3B1FA8
    const Quat q = axis_angle(turned_about(c.column), m.along);
    const V3 v = rotate(q, {-c.lever_pivot.x, c.lever_pivot.y, -c.lever_pivot.z});
    return {(v.x + c.lever_pivot.x) * c.lever_scale, (v.y - c.lever_pivot.y) * c.lever_scale, (v.z + c.lever_pivot.z) * c.lever_scale};
}

V3 second_lever_offset(const Cockpit& c, F angle) { // 0x3B2370
    F s, k;
    ee::sincos(angle, s, k);
    const F z = -c.place_7c.z;
    return {(-c.place_7c.x + c.place_7c.x) * c.scale_78, (((c.place_7c.y * k) - (z * s)) - c.place_7c.y) * c.scale_78,
            (((c.place_7c.y * s) + (z * k)) + c.place_7c.z) * c.scale_78};
}

V3 third_lever_offset(F angle) { // 0x3B2440
    F s, k;
    ee::sincos(angle, s, k);
    const F y = f(-0.972279966f), z = f(-0.197115988f), scale = f(0.826922953f);
    return {f(0), (((k * y) - (s * z)) - y) * scale, (((s * y) + (k * z)) + f(0.197115988f)) * scale};
}

// A curve through points 1 / spacing apart (0x4860E8 on the table of a kind 0x0A car's pedaling, 0x6A2478): the lying
// driver's heave.
F pedaling(F x) {
    static constexpr float kTable[10] = {0, 0, 0.2f, 0.8f, 0.25f, 1, 0.8f, 0.4f, 1, 0.2f};
    const float* k = kTable + (x < f(kTable[4]) ? 0 : 4);
    const F t = (x - f(k[0])) / (f(k[4]) - f(k[0]));
    const F a = f(k[1]), b = f(k[2]), e = f(k[3]), d = f(k[5]);
    const F p = (b - e) * f(3), q = (a - b) * f(3);
    return (((((((d - a) + p) * t) + (q - p)) * t) - q) * t) + a;
}

} // namespace

ModelBlock model_block(const Cockpit& c, const DriverRecord& r, bool co_driver, bool by_class) {
    ModelBlock b;
    b.wheel_angle = r.at(0x34);
    const FigureClass cls = by_class ? figure_class(c.kind) : FigureClass::Whole;
    if (co_driver || c.handlebars || cls == FigureClass::Board || c.style == 5) return b;
    const LeverMotion m = lever_motion(c.style, r);
    F s1, c1, s0, c0;
    ee::sincos(m.across, s1, c1);
    ee::sincos(m.along, s0, c0);
    const F zero = f(0), one = f(1), ns1 = -s1;
    b.lever = true;
    b.lever_matrix = {c1, c0 * ns1, ns1 * ns1, zero, s1, c0 * c1, c1 * -s0, zero, zero, s0, c0, zero, zero, zero, zero, one};
    return b;
}

PostureInput driving_posture(const Cockpit& c, const DriverRecord& r, V3 pos, V3 angles, bool co_driver, bool by_class) {
    const F zero = f(0), one = f(1);
    PostureInput in;
    Controls& k = in.controls;
    Places& p = in.places;
    const FigureClass cls = by_class ? figure_class(c.kind) : FigureClass::Whole;
    bool move_lever = true, move_feet = true;
    if (cls == FigureClass::Board) {
        k.no_twist = 1;
        k.arms = 0;
        k.legs = 0;
        move_lever = move_feet = false;
    } else if (cls == FigureClass::Torso) {
        k.legs = 0;
        k.no_twist = 1;
        k.plain_hands = 1;
        move_feet = false;
    }
    if (co_driver) k.free_hands = 1;
    if (c.is_tt_bike) {
        // Dedicated Tourist Trophy motorcycle posture: live handlebar-tracking grips (M_20(steer)),
        // fixed forward crouch + speed aero tuck, cornering hang-off (hip slide, torso lean, inside knee out),
        // flat boots on footpegs, and horizon-leveled apex gaze.
        const float steer = r.at(0x34).host();
        const float tuck = std::clamp(r.at(0x9C).host(), 0.0f, 1.0f);
        const float hip_x = r.at(0x14).host(); // + = right in bike space
        const float hip_back = r.at(0x18).host(); // + = back toward seat_rear during tuck
        const Quat car_turn = from_euler(angles.x, angles.y, angles.z);
        p.pos = pos;
        p.turn = mul(car_turn, half_turn());
        // Place seat with subtle cornering lateral shift and tuck slide (in bike space before turned_about).
        set_places(p, c, V3{f(hip_x), f(-0.012f * tuck), f(hip_back)});
        // Update live handlebar grips & orthogonal palm normals for the exact current steering angle!
        V3 live_grip[2], live_palm[2];
        tt_grips_for_steer(c, steer, live_grip, live_palm);
        for (int n = 0; n < 2; ++n) {
            p.grip[n] = turned_about(live_grip[n]);
            p.grip_axis[n] = turned_about(live_palm[n]);
        }
        p.wheel = turned_about({f(0.0f), live_grip[0].y, live_grip[0].z});
        k.tt_bike_rig = 1;
        k.fixed_recline = 1;
        k.recline_max = f(1.28f);
        k.recline = f(std::clamp(c.recline.host() + tuck * c.sport_tuck.host(), 0.20f, 1.26f));
        k.spine_length = f(-0.025f - 0.020f * tuck);
        k.raw_lean = 1;
        k.lean = clamp(r.at(0x08), f(-0.52f), f(0.52f));
        k.twist = clamp(r.at(0x88), f(-0.40f), f(0.40f));
        k.pelvis_roll = clamp(r.at(0xA8), f(-0.28f), f(0.28f));
        k.wheel_angle = r.at(0x34);
        k.elbow[0] = k.elbow[1] = f(0.32f - 0.06f * tuck);
        k.knee[0] = clamp(r.at(0xE4), f(0.10f), f(0.68f));
        k.knee[1] = clamp(r.at(0xE8), f(0.10f), f(0.68f));
        k.heel_tilt[0] = k.heel_tilt[1] = f(c.tt_forward_pegs ? -0.18f : 0.12f);
        k.head_yaw_range = f(0.85f);
        k.head_up_part = clamp(r.at(0x64), zero, one);
        k.head_pitch = f(-0.07f - 0.05f * tuck);
        k.head_roll = r.at(0x00);
        F s, cs;
        ee::sincos(-r.at(0x68), s, cs);
        k.head_up = rotate(car_turn, {zero, cs, s});
        in.has_gaze = true;
        in.gaze.kind = 1;
        in.gaze.at = {r.at(0x58), r.at(0x5C), r.at(0x60)};
        return in;
    }
    const int style = c.style;
    F seat_up = zero, seat_back = zero, lean_more = zero;
    if (style == 1) {
        set_reclined(k);
        seat_up = (r.at(0x14) * f(0.0124999993f)) + zero;
        const F most = f(0.314159214f), least = -most;
        const F inv = one / (most - least);
        const F slope = inv * f(-0.199999988f), at = inv * ((most * f(0.099999994f)) - (least * f(-0.099999994f)));
        seat_back = ((r.at(0x14) * f(-0.049999997f)) + zero) + clamp((slope * r.at(0x0C)) + at, f(-0.099999994f), f(0.099999994f));
    }
    if (c.handlebars && c.style == 2) k.recline_max = f(1.05f);
    if (style == 3) {
        k.grip_kind = 1;
        lean_more = r.at(0x9C) + zero;
        k.recline_max = f(kHalfPi);
    } else if (style == 4) {
        k.grip_kind = 2;
        lean_more = zero + r.at(0x9C);
    }
    const LeverMotion motion = lever_motion(style, r);
    F chest_up = zero;
    const F heave = r.at(0x10), little = f(0.00999999978f);
    if (little < heave) {
        chest_up = little;
        seat_up = seat_up + (heave - little);
    } else {
        chest_up = heave + chest_up;
    }
    k.chest_offset_world = {zero, chest_up, zero};
    const int hand = set_places(p, c, V3{zero, seat_up, seat_back});
    p.lever[1] = turned_about(c.place_6c);
    p.lever[2] = style == 3 ? turned_about(c.place_third) : turned_about(c.place_6c);
    if (!c.handlebars) {
        k.wrist_phase[0][hand] = r.at(0xB4);
        k.wrist_phase[1][hand] = r.at(0xCC);
        k.wrist_phase[2][hand] = r.at(0xDC);
    }
    const Quat car_turn = from_euler(angles.x, angles.y, angles.z);
    p.pos = pos;
    p.turn = mul(car_turn, half_turn());
    p.gesture = r.at(0xE0);
    k.phase = r.at(0xE0);
    k.wheel_angle = r.at(0x34);
    for (u32 n = 0; n < 2; ++n) {
        k.grip_from[n] = r.at(0x48 + 4 * n);
        k.grip_to[n] = r.at(0x40 + 4 * n);
        k.grip_blend[n] = clamp(r.at(0x50 + 4 * n), zero, one);
        k.grip_out[n] = r.at(0x70 + 4 * n);
        k.grip_back[n] = r.at(0x78 + 4 * n);
        if (style == 5) k.grip_out[n] = k.grip_out[n] * r.at(0xD0), k.grip_back[n] = k.grip_back[n] * r.at(0xD0);
        k.wrist_base[n] = r.at(0xAC + 4 * n);
        k.knee[n] = clamp(r.at(0xE4 + 4 * n), zero, one);
        k.clavicle_forward_base[n] = r.at(0x8C + 4 * n);
        k.gesture_grip[0][n] = r.at(0x28 + 4 * n);
    }
    if (style == 5) k.raise_choice[1] = 1;
    const F lean = r.at(0x08);
    {
        F a, twist = (lean * f(0.199999988f)) + r.at(0x88);
        if (style != 1) {
            a = p.steer_low + (lean_more + r.at(0x0C));
        } else {
            a = p.steer_low + (r.at(0x0C) * f(0.099999994f));
            twist = twist * f(0.099999994f);
        }
        k.recline = k.fixed_recline ? a : clamp(a, k.recline_min, k.recline_max);
        k.raw_lean = 1;
        k.lean = clamp(lean, f(-0.785398126f), f(0.785398126f));
        k.twist = clamp(twist, f(-0.942477643f), f(0.942477643f));
    }
    k.pelvis_roll = clamp(r.at(0xA8), f(-0.314159214f), f(0.314159214f));
    k.spine_length = r.at(0xB8);
    k.gaze_twist = r.at(0xBC);
    // The gear change.
    const F steer[3] = {r.at(0x1C), r.at(0xC0), r.at(0xD0)};
    const F ph = r.at(0xE0);
    F busy = zero;
    if (ph <= one) {
        busy = ((one - ph) * steer[0]) + (ph * steer[1]);
    } else if (ph <= f(2)) {
        const F q = ph - one;
        busy = ((one - q) * steer[1]) + (q * steer[2]);
    } else if (ph <= f(3)) {
        const F q = ph - f(2);
        busy = ((one - q) * steer[2]) + (q * steer[0]);
    }
    F elbow = f(0.199999988f), other = f(0.199999988f);
    if (!co_driver && !c.handlebars) {
        elbow = hand == 0 ? r.at(0x38) : r.at(0x3C);
        other = hand != 0 ? r.at(0x38) : r.at(0x3C);
        if (move_lever) {
            k.gesture_offset[0] = style == 5 ? column_lever_offset(c, motion) : lever_offset(c, motion);
            if (c.handlebars && c.style == 2) k.recline_max = f(1.05f);
    if (style == 3) {
                k.gesture_offset[1] = second_lever_offset(c, r.at(0xC4));
                k.gesture_offset[2] = third_lever_offset(r.at(0xD4));
            }
            if (busy < f(0.5f)) {
                const F t = busy + busy;
                elbow = (clamp((f(0.900000036f) * busy) + f(0.299999982f), f(0.299999982f), f(0.75f)) * t) + (elbow * (one - t));
            } else {
                const F u = one - busy;
                const F t = u + u;
                elbow = (clamp((f(-0.900000036f) * busy) + f(1.19999993f), f(0.299999982f), f(0.75f)) * t) + (elbow * (one - t));
            }
        }
    }
    for (int n = 0; n < 3; ++n) k.phase_steer[n] = clamp(steer[n], zero, one);
    k.elbow[hand] = clamp(elbow, zero, one);
    k.elbow[!hand] = clamp(other, zero, one);
    in.gaze.kind = 1;
    in.gaze.at = {r.at(0x58), r.at(0x5C), r.at(0x60)};
    F head_up_part = one;
    if (move_feet) {
        if (style == 1) {
            k.foot_offset[0] = {zero, motion.foot[0] * f(0.060999997f), motion.foot[0] * f(-0.466999978f)};
            k.foot_offset[1] = {zero, motion.foot[1] * f(0.060999997f), motion.foot[1] * f(-0.466999978f)};
            k.seat_offset = {zero, pedaling(r.at(0x14)) * f(0.099999994f), zero};
            head_up_part = f(0.25f);
        } else if (style != 3 && style != 4 && !c.no_heave) {
            k.foot_offset[0].y = r.at(0x30) * f(-0.0799999982f);
            k.foot_offset[1].y = ee::max(r.at(0x14), r.at(0x18)) * f(-0.0799999982f);
        }
    }
    k.head_up_part = clamp(r.at(0x64) * head_up_part, zero, one);
    k.head_pitch = ((r.at(0x04) - r.at(0x6C)) + (r.at(0x68) * f(0.099999994f))) + f(0.0872664526f);
    k.head_roll = r.at(0x00) + (r.at(0x68) * f(0.25f));
    F s, cs;
    ee::sincos(-r.at(0x68), s, cs);
    k.head_up = rotate(car_turn, {zero, cs, s});
    if (style == 1) in.has_gaze = false;
    return in;
}

} // namespace gt4r::race::posture
