#include "gt4r/disc/release_layout.h"

#include <set>
#include <string_view>

namespace gt4r {

namespace {

struct Move {
    std::string_view from, to;
    bool whole; // the path itself, else a folder prefix
};
constexpr Move kMoves[] = {
    {"sound_gt/sound/se.inf", "sound/gt4se.inf", true},
    {"sound_gt/sound/", "sound/", false},
    {"carsound/", "sound/", false},
    {"sound_gt/ads/", "bgm/", false},
    {"sound_gt/spu/", "music/", false},
    // Tourist Trophy (TT.VOL) layout -> canonical engine paths
    {"sound_tt/sound/se.inf", "sound/gt4se.inf", true},
    {"sound_tt/sound/", "sound/", false},
    {"motosound/", "sound/", false},
    {"sound_tt/ads/", "bgm/", false},
    {"sound_tt/spu/", "music/", false},
    {"projects-tt/ttmode/", "projects/gtmode/", false},
    {"projects-tt/", "projects/", false},
    {"race_display/tt/", "race_display/gt4/", false},
    {"replayTT/", "replay/", false},
    {"photoTT/", "photo/", false},
};

bool starts(const std::string& s, std::string_view p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }

} // namespace

size_t present_retail_paths(std::vector<ImageFile>& files) {
    bool beta_or_tt = false;
    bool has_sound = false;
    for (const ImageFile& f : files) {
        if (starts(f.path, "sound/")) has_sound = true;
        if (starts(f.path, "sound_gt/") || starts(f.path, "sound_tt/") || starts(f.path, "projects-tt/"))
            beta_or_tt = true;
    }
    if (!beta_or_tt) return 0;
    if (has_sound) {
        // Only suppress sound_gt moves if sound/ already exists, still allow TT project/display aliases.
    }
    std::set<std::string> taken;
    for (const ImageFile& f : files) taken.insert(f.path);
    size_t moved = 0;
    for (ImageFile& f : files)
        for (const Move& m : kMoves) {
            if (m.whole ? f.path != m.from : !starts(f.path, m.from)) continue;
            std::string to = m.whole ? std::string(m.to) : std::string(m.to) + f.path.substr(m.from.size());
            if (!taken.insert(to).second) break; // (a path the disc has stays its own)
            taken.erase(f.path);
            f.path = std::move(to);
            ++moved;
            break;
        }
    return moved;
}

} // namespace gt4r
