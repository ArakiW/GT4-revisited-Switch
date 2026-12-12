#pragma once

#include <SDL3/SDL_stdinc.h>

// The frame's own work, split: the items collected for the view, the draw prepared (the wet road's picture, the
// lamps' glows) and the draw itself (the renderer's culling, sorting and drawing), with the draw's own counters.
// The world's render adds up (race_world.cpp); the screen takes it and clears it (screen_race.cpp).

inline bool gt4r_profile_enabled() {
    static const bool on = SDL_getenv("GT4R_PROFILE") != nullptr;
    return on;
}

struct FrameWork {
    double collect = 0, prepare = 0, draw = 0; // milliseconds
    // Of them: the car's reflection map (in the collect), the road's reflection and the lamps' glows (in the prepare).
    double env = 0, wet = 0, glow = 0;
    // Detailed sub-phase profiling (ms, logged when GT4R_PROFILE=1).
    double clut = 0, anim = 0, anim_pose = 0, anim_sync = 0, cars_add = 0, wet_items = 0, wet_render = 0;
    double draw_clip = 0, draw_encode = 0, draw_gles = 0, draw_ubo = 0, draw_post = 0;
    int gles_passes = 0;
    int draw_calls = 0, meshes_drawn = 0, meshes_culled = 0;
    int dc_batch = 0, dc_ordered = 0, dc_in_order_blend = 0, dc_other_blend = 0;
};

// The work since it was last taken.
inline FrameWork gt4r_frame_work{};

// The work taken: the counters cleared, so the next frame starts from zero.
inline FrameWork gt4r_take_frame_work() {
    const FrameWork w = gt4r_frame_work;
    gt4r_frame_work = {};
    return w;
}
