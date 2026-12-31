#pragma once

// What the race view needs of a car from the database: where its wheels are and how large, the
// rev counter's numbers, its paints. docs/formats/model.md "Wheels as the game places them",
// docs/formats/race_display.md "The meters".

#include "gt4r/formats/db/specdb.h"
#include "gt4r/race/rail_simulation.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace gt3r {
class Vfs;
}

namespace gt4r::race {

// Index 0 front, 1 rear; metres.
struct CarSpec {
    float wheelbase = 2.6f;
    float half_track[2] = {0.75f, 0.75f};  // from the car's middle to a hub's middle
    float ride_height[2] = {0.13f, 0.13f}; // the body's underside above the road
    float tire_width[2] = {0.2f, 0.2f};
    float tire_radius[2] = {0.31f, 0.31f}; // R: rim radius + sidewall
    float rim_radius[2] = {0.2f, 0.2f};    // r
    // The height the top of a tire may reach in the model's frame (the car file's info +0x58 / +0x5C;
    // 0: no limit): the drawn hub rises at most to this less R.
    float tire_top[2] = {0, 0};
    float red_line = 7000, rev_limit = 7500; // revolutions per minute
    bool from_database = false; // false: a row was missing and the values above are stand-ins
    // Tourist Trophy motorcycle geometry (CHASSIS 117-byte row: +0x00..+0x4F floats + +0x50 GT4 fields).
    bool is_motorcycle = false;
    float cg_height = 0.56f;
    float front_axle_z = 0.55f;
    float rear_axle_z = -0.55f;
    float max_steer_rad = 0.40f;
    float tire_crown[2] = {0.06f, 0.09f};
    // Exact Tourist Trophy motorcycle kinematic rig from CAR4 info +0x4C (bike_info):
    // body origin sits at the swingarm pivot (0,0,0), NOT wheelbase midpoint.
    // CB_SW 20 = steering head/upper fork/bars: T(steer_top) * Rx(+rake) * Ry(-steer)
    // CB_SW 21 = lower fork/fender/calipers (nested in 20): M_20 * T(0, -fork_length + comp, -fork_offset)
    // CB_SW 22 = rear swingarm/chain/caliper: Rx(swing_rest_rad + swing_delta), rear axle at (0, 0, swing_length).
    struct BikeRig {
        bool valid = false;
        float steer_top[3] = {0.0f, 0.52f, -0.49f};
        float rake_rad = 0.44f;
        float fork_offset = 0.04f;
        float fork_length = 0.72f;
        float fork_travel_min = -0.06f, fork_travel_max = 0.06f;
        float steer_min = -0.45f, steer_max = 0.45f;
        float rear_axle[3] = {0.0f, -0.10f, 0.58f};
        float swing_rest_rad = 0.17f;
        float swing_length = 0.59f;
        float swing_min = -0.15f, swing_max = 0.12f;
        float front_axle_rest[3] = {0.0f, -0.11f, -0.84f};
        float body_mid_z = -0.13f; // 0.5 * (front_axle_rest[2] + rear_axle[2]) in body space
    } bike;
};
CarSpec read_car_spec(db::SpecDb& db, const std::string& car_label);

// The race icons use the fitted parts' physical dimensions in meters. Catalog dimensions can be blank.
struct CarIconSize {
    float length = 4.4f, height = 1.35f, width = 1.7f;
    static CarIconSize read(ByteSpan chassis, ByteSpan racing_modify);

    // The gap and Race Monitor's front view (CarIconMaker kind 0). Side views turn 90 degrees.
    static constexpr float kUnitsPerMeter = 30;
    float yaw_degrees() const;
};

// The Pat0 paint of each of a car's paint rows (VARIATION +0x04, less 1), in the paints' order (not the rows').
std::vector<u32> car_paints(db::SpecDb& db, const std::string& car_label);
// A paint's chip words (its row's +0x24 .. +0x33, 0x445B28): its colors and their flags, as the menus' color chips take them.
std::array<u32, 4> paint_chip(db::SpecDb& db, const std::string& car_label, u32 paint);

// The body's box (VARIATION +0x10, metres): height above the model's y = 0, width, length ahead of and behind its origin.
std::optional<std::array<float, 4>> car_box(db::SpecDb& db, const std::string& car_label);

// The car's open-top kind (GENERIC_CAR +0x14, 0x448968): 0 a closed car, 1 a convertible with a closed and an open body, 2
// an open car; 0 when the car has no row.
int open_top_kind(db::SpecDb& db, const std::string& car_label);
// Whether a race draws a car's open body (car/open/<model>) in place of its closed one (car/lod/<model>), as RaceBase::vf38
// (0x3882F8) decides it for each car: kind 2 always; kind 1 in a race of at most two cars on a course that is not dirt (the
// COURSE row's +0x10 not 2), unless it is the split-screen battle (RaceSplitBattleBase::vf25). Arcade's open-top option is
// this rule: choosing the open top cuts the field to two cars.
bool open_body(int open_top_kind, size_t cars, bool dirt_course, bool split_screen);

// The chosen race file, with the Spec II Tank Car's driver restored on the disc body only.
std::optional<Bytes> read_race_body(const gt3r::Vfs& vfs, const std::string& path, bool spec_ii);

// The stand-in simulation's car of those sizes.
RailCar rail_car(const CarSpec& spec);

} // namespace gt4r::race
