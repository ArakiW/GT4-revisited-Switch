#include "gt4r/race/posed_figure.h"

#include <algorithm>
#include <cmath>

namespace gt4r::race {

const gt3r::render::GpuModel* PosedFigure::pose(gt3r::render::GpuContext& ctx, const gt3r::render::GpuModel& stored, const FigureSkin& skin,
                                                const mdls::Palette& palette) {
    if (skin_ != &skin) model_.reset(), palette_.clear(), skin_ = &skin;
    if (skin.bound_.empty()) return nullptr;
    if (model_ && palette.size() == palette_.size()) {
        bool same = true;
        for (size_t i = 0; i < palette.size() && same; ++i)
            for (int k = 0; k < 16; ++k)
                if (std::fabs(palette[i].m[k] - palette_[i].m[k]) > 1e-5f) {
                    same = false;
                    break;
                }
        if (same) return model_.get();
    }
    ++skin.made_;
    bool ok = false;
    if (!model_) {
        model_ = std::make_unique<gt3r::render::GpuModel>(ctx, stored);
        skin.bound_.pose(palette, skin.meshes_);
        ok = model_->update_geometry(skin.meshes_);
    } else {
        if (!model_->uses_tex_array()) {
            skin.bound_.pose_flat(palette, verts_, &bounds_);
            if (verts_.size() == model_->vertex_count() && model_->update_vertices(verts_)) {
                for (u32 mi = 0; mi < u32(bounds_.size()); ++mi)
                    model_->set_mesh_bounds(mi, bounds_[mi].center, bounds_[mi].radius, true);
                ok = true;
            }
        }
        if (!ok) {
            skin.bound_.pose(palette, skin.meshes_);
            ok = model_->update_geometry(skin.meshes_);
        }
    }
    if (!ok) {
        model_.reset();
        palette_.clear();
        return nullptr;
    }
    palette_ = palette;
    return model_.get();
}

} // namespace gt4r::race
