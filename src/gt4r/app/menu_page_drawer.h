#pragma once

// Draws a menu page: its pictures, frames, colours and text as the layout and the scripts set
// them (docs/formats/menu.md, "Drawing"). Faces with content of their own (movies, 3D) are
// drawn by `draw_live`, called in their place in the page's order.

#include "gt4r/app/picture_shape.h"
#include "gt4r/app/app.h"
#include "formats/pcsx2_textures.h"
#include "gt4r/app/kanji_cells.h"
#include "gt4r/app/menu_image_key.h"
#include "gt4r/app/mod_car_pictures.h"
#include "gt4r/app/wheel_icon.h"

#include "base/log.h"
#include "app/overlay_draw.h"
#include "formats/text/charset.h"
#include "formats/text/text_layout.h"
#include "gt4r/menu/faces_flash.h"
#include "gt4r/menu/faces_frame.h"
#include "gt4r/menu/faces_graph.h"
#include "gt4r/menu/faces_tooltip.h"
#include "gt4r/menu/font.h"
#include "gt4r/menu/game.h"
#include "gt4r/menu/project.h"
#include "gt4r/menu/picture_place.h"
#include "gt4r/menu/pointer.h"
#include "gt4r/menu/prize_roulette.h"
#include "gt4r/menu/runtime.h"
#include "gt4r/menu/text_layout.h"
#include "gt4r/menu/transform.h"
#include "gt4r/save/game_data.h"

#include "disc/core_image.h"
#include "gt4r/disc/disc.h"
#include "formats/gs_memory.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <unordered_map>

namespace gt4r {

using menu::Rect;
using menu::Rgba;
using menu::Widget;

using menu::kActive;
using menu::kFocus;
using menu::kPrelight;
using menu::kInsensitive;
using menu::LiveWidget;
using menu::Affine;

inline constexpr int kFocusBits = kFocus | kPrelight; // a focused widget has both

// The shape buttons' colours in texts, from the disc's program (read once).
inline std::array<menu::TextColor, 4> program_button_colors(App& app) {
    static std::optional<std::array<menu::TextColor, 4>> found;
    static bool tried = false;
    if (!tried && app.disc()) {
        tried = true;
        try {
            found = menu::find_button_colors(app.disc()->program_image()->program);
        } catch (const std::exception& e) {
            LOG_WARN("The program's button colours: %s", e.what());
        }
    }
    return found.value_or(std::array<menu::TextColor, 4>{});
}

// Draws a page into a rectangle of the screen.
class PageDrawer {
public:
    explicit PageDrawer(App& app) : r_(app.renderer()), kanji_cells_(app.renderer()), vfs_(app.vfs()), app_(&app) {
        // (the system font by the program's region: Korea's kr_system.fnt; every Prologue's system.fnt, its lesson pages: race.fnt's FC_16 ..)
        const std::string region = app.disc() ? app.disc()->info().region : std::string{};
        const std::string system = app.disc() ? menu::system_font_path(region, app.disc()->info().game == Game::Prologue) : menu::system_font_path({});
        std::vector<std::string> font_paths = {system};
        if (region == "cn") font_paths.push_back("font/cn_menu.fnt");
        font_paths.push_back("font/menu.fnt");
        font_paths.push_back("font/race.fnt");
        for (const std::string& path : font_paths) {
            const std::optional<Bytes> file = app.vfs()->read(path);
            if (!file) continue;
            try {
                files_.push_back(menu::read_fonts(*file));
                for (const auto& [name, sp] : menu::read_font_spacing(*file)) spacing_.emplace(name, sp);
            } catch (const std::exception& e) {
                LOG_WARN("%s: %s", path.c_str(), e.what());
            }
        }
        for (const gt3r::text::FontFile& f : files_)
            for (const gt3r::text::LatinFont& font : f.fonts) fonts_.emplace(font.name, &font);
        button_colors_ = program_button_colors(app);
        online_test_ = app.disc() && save::online_test_product(app.disc()->info().product);
    }
    ~PageDrawer() {
        for (auto& [image, t] : textures_) SDL_DestroyTexture(t.texture);
        for (auto& [k, w] : wide_wings_) {
            if (w.left_tex) SDL_DestroyTexture(w.left_tex);
            if (w.right_tex) SDL_DestroyTexture(w.right_tex);
        }
        for (auto& [font, t] : atlases_) SDL_DestroyTexture(t);
        for (auto& [k, f] : flashes_)
            for (SDL_Texture* t : f.textures)
                if (t) SDL_DestroyTexture(t);
    }

    // How far the picture behind the pages reaches past them on each side (page units): a colour as wide as the page goes on
    // to the screen's edges (the race's menus' shades and strips over a wide picture).
    float beside = 0;
    // When true (and beside > 0), full-width menu backdrops, scrollable maps and 3D stages extend across [-beside, 640 + beside]
    // while keeping 2D menu widgets centered and unstretched inside [0, 640].
    bool wide_backdrop = false;
    int widgets_drawn = 0;
    // Where each widget was drawn (the page's 640 x 480, through its transforms, cut to its clip), in drawing order, when
    // set: what the mouse and fingers are over (menu/pointer.h). The caller empties it.
    std::vector<menu::DrawnBox>* boxes = nullptr;
    u64 menu_frame = 0; // the menus' picture count (Runtime::frame()): the flash faces' clock
    bool tip_hold = false; // L3 held (Runtime::Pad::kL3): the tool tips' scrolling stops (menu/faces_tooltip.h)
    // A face whose content is not the layout's pictures and text (a movie, a 3D view): drawn by
    // this in its place in the page (`at`: the page's 640 x 480; `dst`: on the screen).
    // `project`, `page`: where its pictures are.
    std::function<void(const LiveWidget& face, menu::Project* project, const std::string& page, const Rect& at, const SDL_FRect& dst, float opacity)> draw_live;

    // For a face drawn by another (app/logger_face.h), inside draw_live: the renderer, a point of the page on the screen,
    // the page's scale, a text drawn as a face with these properties would draw it, and a font's line height.
    SDL_Renderer* renderer() const { return r_; }
    SDL_FPoint screen_point(float x, float y) const { return to_screen(x, y); }
    float screen_scale() const { return scale_; }
    void draw_text(const Widget& w, const Rect& at, float opacity) { text(w, at, opacity, at); }
    float font_line_height(const std::string& name) const {
        const auto it = fonts_.find(name);
        return it == fonts_.end() ? 16.0f : float(it->second->line_height);
    }
    float font_ascent(const std::string& name) const {
        const auto it = fonts_.find(name);
        return it == fonts_.end() ? 12.0f : float(it->second->ascent);
    }

    // A text's size as its face draws it (for the boxes' packing and the scripts' getTextSize). The
    // program measures a text face when its text or layout is set and keeps the size (0x245950,
    // +0x114 to +0x11C); here the size is kept with what it was measured from and measured again
    // when any of that differs.
    void measure(const LiveWidget& face, float& w, float& h) {
        const Widget& d = face.data;
        std::string s = d.text("text");
        if (s.empty()) s = d.text("value");
        menu::TextStyle st = style_of(d);
        st.one_line = (d.type == "TextFace" || d.type == "ToolTipFace") && d.number("multiline") == 0;
        w = h = 0;
        if (!st.font || s.empty()) return;
        // (A face without a rectangle of its own fills its parent's.)
        std::optional<Rect> own = d.rect("geometry");
        if (!own && d.number("multiline") != 0 && d.number("packing") == 0)
            if (const LiveWidget* parent = face.parent_widget()) own = parent->data.rect("geometry");
        const std::optional<Rect> geometry = d.rect("geometry");
        const int flags = (d.number("multiline") != 0) | (d.number("packing") != 0) << 1 | (d.number("abbreviate") != 0) << 2 |
                          (int(d.number("adjust_scale")) & 3) << 9 | d.has("aligned") << 4 | (d.number("aligned") != 0) << 5 | (d.type == "TextFace") << 6 |
                          (d.type == "TextBoxFace") << 7 | int(fonts_.count("hn_14")) << 8;
        char head[224];
        std::snprintf(head, sizeof head, "%p %p %p %a %a %d %d %d %d %d %a %a %a|", static_cast<const void*>(st.font), static_cast<const void*>(st.gaiji),
                      static_cast<const void*>(st.kanji), double(st.scale_x), double(st.scale_y), st.spacing.wide_advance, st.spacing.pair,
                      int(st.spacing.gt3), int(st.one_line), flags, double(own ? own->w : -1), double(geometry ? geometry->w : -1),
                      double(geometry ? geometry->h : -1));
        std::string key = head + s;
        Measured& m = measured_[&face];
        m.seen = menu_frame;
        if (m.key != key) {
            m.key = std::move(key);
            measure_text(d, s, st, own, geometry, m.w, m.h);
        }
        w = m.w, h = m.h;
    }

    // The size of a face's text `s` in its style, `own` its rectangle (or its parent's) and `geometry` its own.
    void measure_text(const Widget& d, std::string s, menu::TextStyle st, const std::optional<Rect>& own, const std::optional<Rect>& geometry, float& w,
                      float& h) const {
        // A face of several lines (and a text box) breaks its lines at its width; an equalized
        // text is measured by the renderer's own break, not the word wrapper's that draws it
        // (0x2452A8: the license pages' information box).
        if (const std::optional<Rect>& g = own; g && g->w > 0 && (d.number("multiline") != 0 || d.type == "TextBoxFace") && d.number("packing") == 0) s = wrapped(s, st, g->w, d, false);
        // An abbreviated text measures as it is drawn, cut and ended in dots (the header's car name
        // is placed by its width: gtmode's refreshHeaderAlignment).
        if (const std::optional<Rect>& g = geometry; g && g->w > 0 && d.number("abbreviate") != 0 && d.number("adjust_scale") == 0 &&
                                                      s.find('\n') == std::string::npos)
            s = abbreviated(std::move(s), st, g->w);
        st.align = gt3r::text::HAlign::Left, st.valign = gt3r::text::VAlign::Top;
        const menu::TextLayout lay = menu::layout_menu_text(s, st, 0, 0);
        w = lay.width, h = lay.height;
        // adjustScale() makes the text's scale fit its face (text()): a box that packs the face asks for no more.
        if (const int adjust = int(d.number("adjust_scale")); adjust != 0 && geometry) {
            if ((adjust & 1) && geometry->w > 0) w = std::min(w, geometry->w);
            if ((adjust & 2) && geometry->h > 0) h = std::min(h, geometry->h);
        }
        // A text that is not `aligned` measures as wide as its rectangle and as high as its pen came
        // down: its line steps, without the last line (0x491618 to 0x491638).
        if (d.type == "TextFace" && d.has("aligned") && d.number("aligned") == 0) {
            w = d.number("multiline") != 0 && own ? own->w : 640.0f;
            h = float(st.font->line_height) * st.scale_y * float(lay.lines - 1);
        }
    }

    // The page's 640 x 480 into (x, y) at `scale`; `state`: the bits every widget is drawn in.
    // `project`: where the page's pictures and text are. `base`, `opacity`: the whole page's
    // (a transition's).
    void draw(menu::Project& project, const LiveWidget& page, float x, float y, float scale, int state, const Affine& base = {}, float opacity = 1) {
        use(project);
        ox_ = x, oy_ = y, scale_ = scale, page_ = page.name, widgets_drawn = 0, m_ = base;
        if (menu_frame % 60 == 0) {
            for (auto it = textures_.begin(); it != textures_.end();)
                if (menu_frame > it->second.used + 600) SDL_DestroyTexture(it->second.texture), it = textures_.erase(it);
                else ++it;
            for (auto it = wide_wings_.begin(); it != wide_wings_.end();)
                if (menu_frame > it->second.used + 600) {
                    if (it->second.left_tex) SDL_DestroyTexture(it->second.left_tex);
                    if (it->second.right_tex) SDL_DestroyTexture(it->second.right_tex);
                    it = wide_wings_.erase(it);
                } else ++it;
        }
        for (auto it = tips_.begin(); it != tips_.end();) // tips not shown for ten seconds
            if (menu_frame > it->second.seen + 600) it = tips_.erase(it);
            else ++it;
        if (menu_frame % 60 == 0) { // the sizes of faces not measured for ten seconds
            for (auto it = measured_.begin(); it != measured_.end();)
                if (menu_frame > it->second.seen + 600) it = measured_.erase(it);
                else ++it;
        }
        const Rect whole{0, 0, 640, 480};
        set_clip(whole);
        over_.clear();
        forced_ = state;
        widget(page, {0, 0, 640, 480}, opacity, whole, 0);
        // An option menu's open list lies over everything else of the page.
        const std::vector<Over> over = std::move(over_);
        over_.clear();
        for (const Over& o : over) {
            set_clip(whole);
            m_ = o.m;
            widget(*o.live, o.parent, o.opacity, whole, o.state);
        }
        SDL_SetRenderClipRect(r_, nullptr);
    }

    // One widget by itself (the cursor), its rectangle in the page's 640 x 480 through `m`.
    void draw_one(menu::Project& project, const std::string& page, const LiveWidget& w, float x, float y, float scale, const Affine& m = {}) {
        use(project);
        ox_ = x, oy_ = y, scale_ = scale, page_ = page, m_ = m;
        const Rect whole{0, 0, 640, 480};
        set_clip(whole);
        widget(w, whole, 1.0f, whole, 0);
        SDL_SetRenderClipRect(r_, nullptr);
    }

    // One widget by itself anywhere on the screen, not cut to the page (a button of the app's beside it): its rectangle's (0, 0)
    // at the screen's (x, y), the page's units at `scale`, at `opacity`.
    void draw_at(menu::Project& project, const std::string& page, const LiveWidget& w, float x, float y, float scale, float opacity = 1) {
        use(project);
        ox_ = x, oy_ = y, scale_ = scale, page_ = page, m_ = {}, forced_ = 0;
        SDL_Rect was{};
        const bool clipped = SDL_RenderClipEnabled(r_) && SDL_GetRenderClipRect(r_, &was);
        const Rect any{-100000, -100000, 200000, 200000};
        widget(w, {0, 0, 640, 480}, opacity, any, 0);
        SDL_SetRenderClipRect(r_, clipped ? &was : nullptr);
    }

private:
    SDL_FRect to_screen(const Rect& r) const { return {ox_ + r.x * scale_, oy_ + r.y * scale_, r.w * scale_, r.h * scale_}; }
    // A point of the page through the widgets' transforms, on the screen.
    SDL_FPoint to_screen(float x, float y) const {
        const menu::Point p = m_.apply(x, y);
        return {ox_ + p.x * scale_, oy_ + p.y * scale_};
    }
    // A rectangle through the transforms: the box around it.
    Rect bounds(const Rect& r) const {
        if (m_.identity()) return r;
        const menu::Point p[4] = {m_.apply(r.x, r.y), m_.apply(r.x + r.w, r.y), m_.apply(r.x + r.w, r.y + r.h), m_.apply(r.x, r.y + r.h)};
        float x0 = p[0].x, y0 = p[0].y, x1 = x0, y1 = y0;
        for (const menu::Point& q : p) x0 = std::min(x0, q.x), y0 = std::min(y0, q.y), x1 = std::max(x1, q.x), y1 = std::max(y1, q.y);
        return {x0, y0, x1 - x0, y1 - y0};
    }
    // A quad of the page, corners clockwise from the top left, through the transforms: a
    // picture's coordinates `uv` (0..1) and a colour at each corner.
    // A mod's picture drawn narrow for a 16:9 TV is drawn wider, at its shape (picture_shape.h).
    void quad(SDL_Texture* t, const Rect& at, const SDL_FPoint uv[4], const SDL_FColor color[4], SDL_BlendMode blend,
              float layout_width = -1.0f, bool widen = true) {
        const float xs[4] = {at.x, at.x + at.w, at.x + at.w, at.x}, ys[4] = {at.y, at.y, at.y + at.h, at.y + at.h};
        SDL_Vertex v[4];
        for (int i = 0; i < 4; ++i) v[i].position = to_screen(xs[i], ys[i]), v[i].color = color[i], v[i].tex_coord = uv[i];
        const int index[6] = {0, 1, 2, 0, 2, 3};
        if (t) SDL_SetTextureBlendMode(t, blend);
        else SDL_SetRenderDrawBlendMode(r_, blend);
        if (widen) shape::render_geometry(r_, t, v, 4, index, 6, layout_width);
        else SDL_RenderGeometry(r_, t, v, 4, index, 6);
    }
    bool wide_on() const { return wide_backdrop && beside > 0.5f; }
    bool axis_aligned_full() const {
        return m_.identity() || (std::fabs(m_.b) < 1e-4f && std::fabs(m_.c) < 1e-4f && m_.a >= 0.99f && m_.d >= 0.99f);
    }
    // A clip of the page (the stack's: each cut by the one before, 0x231A50) on the screen: the program's
    // scissor is in whole lines (menu::scissor; ❓ Prologue's is not read and kept as it is).
    void set_clip(const Rect& r) {
        Rect cr = r;
        if (fonts_.count("hn_14")) {
            if (wide_on() && r.x <= -beside + 0.5f && r.x + r.w >= 640.0f + beside - 0.5f) {
                const Rect s = menu::scissor({0, r.y, 640, r.h});
                cr = {r.x, s.y, r.w, s.h};
            } else {
                cr = menu::scissor(r);
            }
        }
        const SDL_FRect f = to_screen(cr);
        const int x0 = int(std::lround(f.x)), y0 = int(std::lround(f.y));
        const SDL_Rect c{x0, y0, int(std::lround(f.x + f.w)) - x0, int(std::lround(f.y + f.h)) - y0};
        SDL_SetRenderClipRect(r_, &c);
    }

    // By what the picture holds (image_key): a picture freed with its project leaves its
    // address to the next.
    SDL_Texture* texture(const gt3r::Tex1::Image* image) {
        if (!image || !image->width || !image->height) return nullptr;
        Cached& c = textures_[image_key(*image)];
        c.used = menu_frame;
        SDL_Texture*& t = c.texture;
        if (!t) {
            t = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(image->width), int(image->height));
            if (t) {
                SDL_UpdateTexture(t, nullptr, image->rgba.data(), int(image->width * 4));
                shape::mark(t, *image);
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
            }
        }
        return t;
    }

    // A picture over a rectangle in a face's colour, or in four for its corners clockwise from the top left. The
    // program gives one colour to a textured quad halved (0x4AA168: 255 leaves the picture as it is) and the colours
    // of corners whole (0x49A150: 255 makes it twice as bright, up to white).
    // `uv`: the picture's coordinates of the four corners clockwise from the top left (mImageFace's `texcoord`); none: the
    // whole picture. `held`: the picture itself; else `path`'s of the page, or with `from_disk` of the disc.
    void image(const std::string& path, Rect at, const std::vector<Rgba>& colors, float opacity, bool add, const SDL_FPoint* uv = nullptr,
               bool from_disk = false, const gt3r::Tex1::Image* held = nullptr, float base_w = -1.0f, bool widen = true) {
        const gt3r::Tex1::Image* img = held ? held : path.empty() ? nullptr : from_disk ? disk_image(path) : pack_image(path);
        SDL_Texture* t = texture(img);
        if (!t) return;
        SDL_SetTextureColorMod(t, 255, 255, 255);
        SDL_SetTextureAlphaMod(t, 255);
        const bool corners = colors.size() >= 4;
        const Rgba tint = colors.empty() ? Rgba{} : colors[0];
        const SDL_BlendMode blend = add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND;
        // Convert un-animated page width (640-wide canvas) to 480-wide UI units so widening never depends on
        // offscreen target pixel scale (transitions, car fades) or zoom/bounce animation.
        float layout_w = (base_w >= 0 ? base_w : at.w) * (shape::kPageWidth / 640.0f);
        // A pack's picture is drawn wider when its art is narrow against the disc's, whatever its size (not a plate or a background
        // that fills its box as the disc's does), and then with its art on the disc's, not only its middle.
        if (widen && shape::g_widen) {
            const auto disk = disk_places_.find(img);
            if (const menu::PicturePlace* place = disk != disk_places_.end() ? &disk->second : project_ ? project_->place(img) : nullptr) {
                widen = place->narrow, layout_w = 0;
                if (widen && !uv) at.x += place->move(shape::factor(t, 0, 0)) * at.w;
            }
        }
        if (m_.identity() && !uv && !corners && at.w >= 0 && at.h >= 0) {
            SDL_SetTextureColorMod(t, tint.r, tint.g, tint.b);
            SDL_SetTextureAlphaMod(t, u8(std::clamp(tint.a * opacity, 0.0f, 255.0f)));
            SDL_SetTextureBlendMode(t, blend);
            const SDL_FRect dst = to_screen(at);
            if (widen) shape::render_texture(r_, t, nullptr, &dst, layout_w);
            else SDL_RenderTexture(r_, t, nullptr, &dst);
            return;
        }
        static const SDL_FPoint whole[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        SDL_FColor c[4];
        for (size_t i = 0; i < 4; ++i) {
            const std::array<float, 4> k = menu::corner_color(corners ? colors[i] : tint, opacity, corners);
            c[i] = {k[0], k[1], k[2], k[3]};
        }
        quad(t, at, uv ? uv : whole, c, blend, layout_w, widen);
    }

    struct WideWings {
        enum class Mode { Transparent, EdgeClamp, TiledEdge, BlurredWings };
        Mode mode = Mode::EdgeClamp;
        float u_left = 0.0f, u_right = 1.0f;
        float tile_left_w = 0.0f, tile_right_w = 0.0f; // pixel width of left_tex / right_tex in source-image pixels
        SDL_Texture* left_tex = nullptr;
        SDL_Texture* right_tex = nullptr;
        u64 used = 0;
    };

    SDL_Texture* make_tiled_wing(const gt3r::Tex1::Image& img, int edge_col, int period, bool left_side, float& src_span_px) {
        const int w = int(img.width), h = int(img.height);
        const u32* px = img.rgba.data();
        const int target_w = std::max(period, int(std::ceil(float(w) * 0.30f)));
        const int reps = std::max(1, (target_w + period - 1) / period);
        const int out_w = reps * period;
        src_span_px = float(out_w);
        std::vector<u32> out(size_t(out_w) * size_t(h));
        for (int y = 0; y < h; ++y) {
            const u32* row = px + size_t(y) * size_t(w);
            u32* dst = out.data() + size_t(y) * size_t(out_w);
            if (left_side) {
                // Rightmost column of left wing (out_w - 1) sits immediately left of edge_col, matching periodic phase seamlessly.
                for (int x = 0; x < out_w; ++x) {
                    const int d = (out_w - x) % period;
                    const int src_off = (period - d) % period;
                    const int sx = std::clamp(edge_col + src_off, 0, w - 1);
                    dst[x] = row[sx];
                }
            } else {
                // Leftmost column of right wing (0) sits immediately right of edge_col, continuing period seamlessly.
                const int base = std::max(0, edge_col - period + 1);
                for (int x = 0; x < out_w; ++x) {
                    const int sx = std::clamp(base + (x % period), 0, w - 1);
                    dst[x] = row[sx];
                }
            }
        }
        SDL_Texture* tex = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, out_w, h);
        if (tex) {
            SDL_UpdateTexture(tex, nullptr, out.data(), out_w * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
        }
        return tex;
    }

    SDL_Texture* make_blurred_wing(const gt3r::Tex1::Image& img, int edge_col, bool left_side) {
        const int w = int(img.width), h = int(img.height);
        const u8* px = reinterpret_cast<const u8*>(img.rgba.data());
        constexpr int kW = 64;
        const int kH = std::clamp(h / 4, 64, 160);
        const int band = std::clamp(w / 10, 8, std::max(8, w / 3));
        std::vector<float> src(size_t(kW) * size_t(kH) * 4, 0.0f);
        auto sample = [&](int x, int y, int ch) -> float {
            const int cx = std::clamp(x, 0, w - 1), cy = std::clamp(y, 0, h - 1);
            return float(px[(size_t(cy) * size_t(w) + size_t(cx)) * 4 + size_t(ch)]);
        };
        for (int y = 0; y < kH; ++y) {
            const int sy = h > 1 ? int(std::lround(float(y) * float(h - 1) / float(kH - 1))) : 0;
            for (int x = 0; x < kW; ++x) {
                // t = 0 at the seam touching the 4:3 page, t = 1 at the far 16:9 edge.
                const float t = left_side ? float(kW - 1 - x) / float(kW - 1) : float(x) / float(kW - 1);
                const int dx = int(std::lround(t * float(band - 1)));
                const int sx = left_side ? std::clamp(edge_col + dx, 0, w - 1) : std::clamp(edge_col - dx, 0, w - 1);
                const size_t idx = (size_t(y) * size_t(kW) + size_t(x)) * 4;
                for (int c = 0; c < 4; ++c) src[idx + size_t(c)] = sample(sx, sy, c);
            }
        }
        // Three-pass separable box blur produces a silky wide Gaussian-like ambient fill with zero mirrored chevrons.
        std::vector<float> blurred = src, tmp(src.size(), 0.0f);
        auto blur_pass = [&](int rx, int ry) {
            for (int y = 0; y < kH; ++y) {
                for (int x = 0; x < kW; ++x) {
                    float sum[4] = {};
                    const int x0 = std::max(0, x - rx), x1 = std::min(kW - 1, x + rx);
                    const float inv = 1.0f / float(x1 - x0 + 1);
                    for (int k = x0; k <= x1; ++k) {
                        const size_t i = (size_t(y) * size_t(kW) + size_t(k)) * 4;
                        for (int c = 0; c < 4; ++c) sum[c] += blurred[i + size_t(c)];
                    }
                    const size_t o = (size_t(y) * size_t(kW) + size_t(x)) * 4;
                    for (int c = 0; c < 4; ++c) tmp[o + size_t(c)] = sum[c] * inv;
                }
            }
            for (int y = 0; y < kH; ++y) {
                const int y0 = std::max(0, y - ry), y1 = std::min(kH - 1, y + ry);
                const float inv = 1.0f / float(y1 - y0 + 1);
                for (int x = 0; x < kW; ++x) {
                    float sum[4] = {};
                    for (int k = y0; k <= y1; ++k) {
                        const size_t i = (size_t(k) * size_t(kW) + size_t(x)) * 4;
                        for (int c = 0; c < 4; ++c) sum[c] += tmp[i + size_t(c)];
                    }
                    const size_t o = (size_t(y) * size_t(kW) + size_t(x)) * 4;
                    for (int c = 0; c < 4; ++c) blurred[o + size_t(c)] = sum[c] * inv;
                }
            }
        };
        blur_pass(11, 10);
        blur_pass(11, 10);
        blur_pass(9, 8);
        std::vector<u8> out(size_t(kW) * size_t(kH) * 4, 255);
        for (int y = 0; y < kH; ++y) {
            for (int x = 0; x < kW; ++x) {
                const float t = left_side ? float(kW - 1 - x) / float(kW - 1) : float(x) / float(kW - 1);
                const float bm = std::clamp(t * 3.5f, 0.0f, 1.0f);
                const float s = bm * bm * (3.0f - 2.0f * bm);
                const float vig = 1.0f - 0.14f * t * t;
                const size_t idx = (size_t(y) * size_t(kW) + size_t(x)) * 4;
                for (int c = 0; c < 3; ++c) {
                    const float v = (src[idx + size_t(c)] * (1.0f - s) + blurred[idx + size_t(c)] * s) * vig;
                    out[idx + size_t(c)] = u8(std::clamp(std::lround(v), 0l, 255l));
                }
                const float a = src[idx + 3] * (1.0f - s) + blurred[idx + 3] * s;
                out[idx + 3] = u8(std::clamp(std::lround(a), 0l, 255l));
            }
        }
        SDL_Texture* tex = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, kW, kH);
        if (tex) {
            SDL_UpdateTexture(tex, nullptr, out.data(), kW * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
        }
        return tex;
    }

    WideWings& analyze_wide_wings(const gt3r::Tex1::Image& img, bool tall_backdrop) {
        const u64 key = image_key(img) ^ (tall_backdrop ? 0x9E3779B97F4A7C15ull : 0ull);
        auto it = wide_wings_.find(key);
        if (it != wide_wings_.end()) {
            it->second.used = menu_frame;
            return it->second;
        }
        WideWings& ww = wide_wings_[key];
        ww.used = menu_frame;
        const int w = int(img.width), h = int(img.height);
        if (w <= 0 || h <= 0 || img.rgba.size() < size_t(w) * size_t(h)) {
            ww.mode = WideWings::Mode::Transparent;
            return ww;
        }
        const u8* px = reinterpret_cast<const u8*>(img.rgba.data());
        const int rows = std::min(h, 32);
        auto col_stats = [&](int col, float& avg_a, float& avg_luma) {
            col = std::clamp(col, 0, w - 1);
            double sa = 0, sl = 0;
            for (int i = 0; i < rows; ++i) {
                const int y = rows > 1 ? i * (h - 1) / (rows - 1) : 0;
                const u8* p = px + (size_t(y) * size_t(w) + size_t(col)) * 4;
                sa += p[3];
                sl += 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
            }
            avg_a = float(sa / rows);
            avg_luma = float(sl / rows);
        };
        auto pick_edge = [&](bool left_side) {
            const int c0 = left_side ? 0 : w - 1;
            if (w < 16) return c0;
            const int c1 = left_side ? 1 : w - 2;
            const int c2 = left_side ? 2 : w - 3;
            float a0, l0, a1, l1, a2, l2;
            col_stats(c0, a0, l0), col_stats(c1, a1, l1), col_stats(c2, a2, l2);
            if ((a0 < 128.0f && a2 > 200.0f) || (a0 > 200.0f && a2 > 200.0f && l0 < 16.0f && l2 - l0 > 28.0f)) return c2;
            if ((a0 < 128.0f && a1 > 200.0f) || (a0 > 200.0f && a1 > 200.0f && l0 < 16.0f && l1 - l0 > 28.0f)) return c1;
            return c0;
        };
        const int lc = pick_edge(true), rc = pick_edge(false);
        float la = 0, ll = 0, ra = 0, rl = 0;
        col_stats(lc, la, ll), col_stats(rc, ra, rl);
        ww.u_left = (float(lc) + 0.5f) / float(w);
        ww.u_right = (float(rc) + 0.5f) / float(w);
        if (la < 12.0f && ra < 12.0f) {
            ww.mode = WideWings::Mode::Transparent;
            return ww;
        }
        if (!tall_backdrop || w < 64 || h < 64) {
            ww.mode = WideWings::Mode::EdgeClamp;
            return ww;
        }
        // Detect pre-baked periodic checkerboard/grid patterns (e.g. opt_bg_4.png, lang_bg2.png) along edges so they tile
        // pixel-for-pixel across 16:9 instead of streaking into zebra stripes.
        auto detect_period = [&](int edge_col, int dir) -> int {
            const int max_p = std::min(48, w / 6);
            if (max_p < 4) return 0;
            const int ystep = std::max(1, h / 24);
            auto mean_diff = [&](int shift, int span) {
                double sum = 0;
                int n = 0;
                for (int y = h / 8; y < h * 7 / 8; y += ystep) {
                    for (int k = 0; k < span; ++k) {
                        const int x0 = edge_col + dir * k;
                        const int x1 = edge_col + dir * (k + shift);
                        if (x0 < 0 || x0 >= w || x1 < 0 || x1 >= w) continue;
                        const u8* a = px + (size_t(y) * size_t(w) + size_t(x0)) * 4;
                        const u8* b = px + (size_t(y) * size_t(w) + size_t(x1)) * 4;
                        sum += (std::abs(int(a[0]) - int(b[0])) + std::abs(int(a[1]) - int(b[1])) + std::abs(int(a[2]) - int(b[2]))) / 3.0;
                        ++n;
                    }
                }
                return n > 0 ? float(sum / n) : 999.0f;
            };
            int best_p = 0;
            float best_score = 999.0f;
            for (int p = 4; p <= max_p; ++p) {
                const int span = std::min(p * 2, std::max(p, w / 8));
                const float d_half = mean_diff(p / 2, span);
                if (d_half < 4.5f) continue; // flat / smooth region, not a periodic tile
                const float d_full = mean_diff(p, span);
                if (d_full < 4.5f && d_full < d_half * 0.35f && d_full < best_score) {
                    best_score = d_full;
                    best_p = p;
                    if (d_full < 1.0f) break; // exact smallest period found
                }
            }
            return best_p;
        };
        const int pl = detect_period(lc, 1), pr = detect_period(rc, -1);
        if (pl >= 4 && pr >= 4) {
            ww.mode = WideWings::Mode::TiledEdge;
            ww.left_tex = make_tiled_wing(img, lc, pl, true, ww.tile_left_w);
            ww.right_tex = make_tiled_wing(img, rc, pr, false, ww.tile_right_w);
            return ww;
        }
        // Distinguish smooth studio/gradient backdrops (crisp edge clamp) from detailed photographs (soft blurred ambient wings).
        auto edge_detail = [&](int edge_col, int dir) {
            double vdiff = 0, hdiff = 0;
            int vn = 0, hn = 0;
            const int ystep = std::max(1, h / 48);
            const int span = std::max(4, w / 10);
            const int hstep = std::max(1, span / 6);
            for (int y = 0; y + ystep < h; y += ystep) {
                const u8* p0 = px + (size_t(y) * size_t(w) + size_t(edge_col)) * 4;
                const u8* p1 = px + (size_t(y + ystep) * size_t(w) + size_t(edge_col)) * 4;
                vdiff += (std::abs(int(p0[0]) - int(p1[0])) + std::abs(int(p0[1]) - int(p1[1])) + std::abs(int(p0[2]) - int(p1[2]))) / 3.0;
                ++vn;
                for (int d = hstep; d <= span; d += hstep) {
                    const int x = std::clamp(edge_col + dir * d, 0, w - 1);
                    const u8* q = px + (size_t(y) * size_t(w) + size_t(x)) * 4;
                    hdiff += (std::abs(int(p0[0]) - int(q[0])) + std::abs(int(p0[1]) - int(q[1])) + std::abs(int(p0[2]) - int(q[2]))) / 3.0;
                    ++hn;
                }
            }
            const float vd = vn > 0 ? float(vdiff / vn) : 0.0f;
            const float hd = hn > 0 ? float(hdiff / hn) : 0.0f;
            return std::max(vd, hd);
        };
        const float detail = std::max(edge_detail(lc, 1), edge_detail(rc, -1));
        if (detail < 10.0f) {
            ww.mode = WideWings::Mode::EdgeClamp;
            return ww;
        }
        ww.mode = WideWings::Mode::BlurredWings;
        ww.left_tex = make_blurred_wing(img, lc, true);
        ww.right_tex = make_blurred_wing(img, rc, false);
        return ww;
    }

    // Draws a full-width or edge-anchored backdrop ImageFace extending left and/or right into [-beside, 640 + beside]
    // while keeping the center [0, 640] unstretched.
    void wide_image(const std::string& path, Rect at, const std::vector<Rgba>& colors, float opacity, bool add, const SDL_FPoint* uv,
                    bool from_disk, const gt3r::Tex1::Image* held, float base_w, bool widen, bool extend_left, bool extend_right) {
        const gt3r::Tex1::Image* img = held ? held : path.empty() ? nullptr : from_disk ? disk_image(path) : pack_image(path);
        SDL_Texture* t = texture(img);
        if (!t || !img) return;
        const float left_w = extend_left ? std::max(0.0f, at.x + beside) : 0.0f;
        const float right_w = extend_right ? std::max(0.0f, 640.0f + beside - (at.x + at.w)) : 0.0f;
        const bool corners = colors.size() >= 4;
        const SDL_BlendMode blend = add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND;
        auto make_cols = [&](const std::vector<Rgba>& cols, SDL_FColor out[4]) {
            const bool c4 = cols.size() >= 4;
            const Rgba ct = cols.empty() ? Rgba{} : cols[0];
            for (size_t i = 0; i < 4; ++i) {
                const std::array<float, 4> k = menu::corner_color(c4 ? cols[i] : ct, opacity, c4);
                out[i] = {k[0], k[1], k[2], k[3]};
            }
        };
        // Case 1: Tiled / repeating background (`texcoord` repeats horizontally beyond 1.0): extrapolate UVs seamlessly.
        if (uv && std::fabs(uv[1].x - uv[0].x) > 1.05f && std::fabs(uv[0].x - uv[3].x) < 1e-3f && std::fabs(uv[1].x - uv[2].x) < 1e-3f && at.w > 1.0f) {
            const float du = (uv[1].x - uv[0].x) / at.w;
            const float u_left = uv[0].x - du * left_w;
            const float u_right = uv[1].x + du * right_w;
            const float min_u = std::min(u_left, u_right);
            const float shift = min_u < 0.0f ? std::ceil(-min_u) : 0.0f;
            SDL_SetTextureColorMod(t, 255, 255, 255);
            SDL_SetTextureAlphaMod(t, 255);
            if (!corners) {
                SDL_FColor c[4];
                make_cols(colors, c);
                const SDL_FPoint qv[4] = {{u_left + shift, uv[0].y}, {u_right + shift, uv[1].y}, {u_right + shift, uv[2].y}, {u_left + shift, uv[3].y}};
                quad(t, {at.x - left_w, at.y, left_w + at.w + right_w, at.h}, qv, c, blend, -1.0f, false);
            } else {
                SDL_FColor cc[4], cl[4], cr[4];
                make_cols(colors, cc);
                make_cols({colors[0], colors[0], colors[3], colors[3]}, cl);
                make_cols({colors[1], colors[1], colors[2], colors[2]}, cr);
                if (left_w > 0.1f) {
                    const SDL_FPoint ql[4] = {{u_left + shift, uv[0].y}, {uv[0].x + shift, uv[0].y}, {uv[3].x + shift, uv[3].y}, {u_left + shift, uv[3].y}};
                    quad(t, {at.x - left_w, at.y, left_w, at.h}, ql, cl, blend, -1.0f, false);
                }
                const SDL_FPoint qc[4] = {{uv[0].x + shift, uv[0].y}, {uv[1].x + shift, uv[1].y}, {uv[2].x + shift, uv[2].y}, {uv[3].x + shift, uv[3].y}};
                quad(t, at, qc, cc, blend, -1.0f, false);
                if (right_w > 0.1f) {
                    const SDL_FPoint qr[4] = {{uv[1].x + shift, uv[1].y}, {u_right + shift, uv[1].y}, {u_right + shift, uv[2].y}, {uv[2].x + shift, uv[2].y}};
                    quad(t, {at.x + at.w, at.y, right_w, at.h}, qr, cr, blend, -1.0f, false);
                }
            }
            return;
        }
        // Case 2: Non-tiled image: draw the center 4:3 page 1:1 untouched, then seamlessly fill left/right wings.
        image(path, at, colors, opacity, add, uv, from_disk, held, base_w, widen);
        if (left_w <= 0.1f && right_w <= 0.1f) return;
        const bool tall_backdrop = at.h >= 200.0f && img->width >= 128 && img->height >= 128;
        WideWings& ww = analyze_wide_wings(*img, tall_backdrop);
        if (ww.mode == WideWings::Mode::Transparent) return;
        const float v0 = uv ? uv[0].y : 0.0f, v1 = uv ? uv[1].y : 0.0f, v2 = uv ? uv[2].y : 1.0f, v3 = uv ? uv[3].y : 1.0f;
        const float u0 = uv ? std::clamp(uv[0].x, ww.u_left, ww.u_right) : ww.u_left;
        const float u1 = uv ? std::clamp(uv[1].x, ww.u_left, ww.u_right) : ww.u_right;
        SDL_FColor cl[4], cr[4];
        if (corners) {
            make_cols({colors[0], colors[0], colors[3], colors[3]}, cl);
            make_cols({colors[1], colors[1], colors[2], colors[2]}, cr);
        } else {
            make_cols(colors, cl);
            make_cols(colors, cr);
        }
        if (ww.mode == WideWings::Mode::TiledEdge && !uv && ww.left_tex && ww.right_tex && img->width > 0 && at.w > 1.0f) {
            const float px_per_page = float(img->width) / at.w;
            if (left_w > 0.1f && ww.tile_left_w > 0) {
                SDL_SetTextureColorMod(ww.left_tex, 255, 255, 255), SDL_SetTextureAlphaMod(ww.left_tex, 255);
                const float frac = std::clamp((left_w * px_per_page) / ww.tile_left_w, 0.01f, 1.0f);
                const SDL_FPoint ql[4] = {{1.0f - frac, v0}, {1.0f, v0}, {1.0f, v3}, {1.0f - frac, v3}};
                quad(ww.left_tex, {at.x - left_w, at.y, left_w, at.h}, ql, cl, blend, -1.0f, false);
            }
            if (right_w > 0.1f && ww.tile_right_w > 0) {
                SDL_SetTextureColorMod(ww.right_tex, 255, 255, 255), SDL_SetTextureAlphaMod(ww.right_tex, 255);
                const float frac = std::clamp((right_w * px_per_page) / ww.tile_right_w, 0.01f, 1.0f);
                const SDL_FPoint qr[4] = {{0.0f, v1}, {frac, v1}, {frac, v2}, {0.0f, v2}};
                quad(ww.right_tex, {at.x + at.w, at.y, right_w, at.h}, qr, cr, blend, -1.0f, false);
            }
        } else if (ww.mode == WideWings::Mode::BlurredWings && !uv && ww.left_tex && ww.right_tex) {
            SDL_SetTextureColorMod(ww.left_tex, 255, 255, 255), SDL_SetTextureAlphaMod(ww.left_tex, 255);
            SDL_SetTextureColorMod(ww.right_tex, 255, 255, 255), SDL_SetTextureAlphaMod(ww.right_tex, 255);
            const SDL_FPoint ql[4] = {{0, v0}, {1, v0}, {1, v3}, {0, v3}};
            const SDL_FPoint qr[4] = {{0, v1}, {1, v1}, {1, v2}, {0, v2}};
            if (left_w > 0.1f) quad(ww.left_tex, {at.x - left_w, at.y, left_w, at.h}, ql, cl, blend, -1.0f, false);
            if (right_w > 0.1f) quad(ww.right_tex, {at.x + at.w, at.y, right_w, at.h}, qr, cr, blend, -1.0f, false);
        } else {
            SDL_SetTextureColorMod(t, 255, 255, 255), SDL_SetTextureAlphaMod(t, 255);
            const SDL_FPoint ql[4] = {{u0, v0}, {u0, v0}, {u0, v3}, {u0, v3}};
            const SDL_FPoint qr[4] = {{u1, v1}, {u1, v1}, {u1, v2}, {u1, v2}};
            if (left_w > 0.1f) quad(t, {at.x - left_w, at.y, left_w, at.h}, ql, cl, blend, -1.0f, false);
            if (right_w > 0.1f) quad(t, {at.x + at.w, at.y, right_w, at.h}, qr, cr, blend, -1.0f, false);
        }
    }
    // A picture of the page's packs; a mod car's stands in by its body car's, a mod maker's is its own (mod_car_pictures.h).
    const gt3r::Tex1::Image* pack_image(const std::string& path) {
        const gt3r::Tex1::Image* img = project_->image(page_, path);
        if (img) return img;
        if (app_->db())
            if (const gt3r::Tex1::Image* course = app_->db()->mod_course_image(path)) return course;
        // Tourist Trophy scripts sometimes point non-from_disk ImageFaces at VFS .img files
        // (e.g. piece/bike_mini/*.img, piece/bike_logo/*.img) or image/piece/*.png equivalents.
        if (path.size() > 4 && path.compare(path.size() - 4, 4, ".img") == 0) {
            if (const gt3r::Tex1::Image* d = disk_image(path)) return d;
        }
        if (path.rfind("image/piece/", 0) == 0 && path.size() > 10 && path.compare(path.size() - 4, 4, ".png") == 0) {
            if (const gt3r::Tex1::Image* d = disk_image(path.substr(6, path.size() - 10) + ".img")) return d;
        }
        if (path.find("piece/car_") == std::string::npos && path.find("piece/bike_") == std::string::npos &&
            path.find("piece/tune") == std::string::npos && path.find("piece/wheel_mini/") == std::string::npos &&
            path.find("gtauto/logo/") == std::string::npos && path.find("gtmode/event/ticket/") == std::string::npos)
            return nullptr;
        const std::string key = page_ + "|" + path;
        if (const auto it = mod_pack_images_.find(key); it != mod_pack_images_.end()) return it->second.get();
        std::unique_ptr<gt3r::Tex1::Image>& slot = mod_pack_images_[key];
        if (std::optional<gt3r::Tex1::Image> own = mod_car_picture(*app_, path, [this](const std::string& other) -> std::optional<gt3r::Tex1::Image> {
                const gt3r::Tex1::Image* i = project_->image(page_, other);
                if (!i) { // (a body car of another maker: not in this page's packs; the disc's picture of it)
                    std::string disc = other;
                    while (!disc.empty() && disc[0] == '/') disc.erase(0, 1);
                    if (disc.rfind("image/", 0) == 0) disc.erase(0, 6);
                    if (disc.size() > 4 && disc.compare(disc.size() - 4, 4, ".png") == 0) i = disk_image(disc.substr(0, disc.size() - 4) + ".img");
                }
                return i ? std::optional<gt3r::Tex1::Image>(*i) : std::nullopt;
            }))
            slot = std::make_unique<gt3r::Tex1::Image>(std::move(*own));
        else if (path.find("piece/wheel_mini/") != std::string::npos) slot = drawn_wheel_tile(path);
        return slot.get();
    }
    // A wheel's tile the disc and its mod lack (a car model's stock rim: formats/db/mod_wheels.h): drawn from the face texture of
    // its showroom rim (wheel/menu/<label>, an MDLS set's first texture; app/wheel_icon.h). None for a glTF rim.
    std::unique_ptr<gt3r::Tex1::Image> drawn_wheel_tile(const std::string& path) {
        const size_t at = path.rfind('/');
        if (!vfs_ || at == std::string::npos || path.size() < at + 6) return nullptr;
        const std::string label = path.substr(at + 1, path.size() - at - 5);
        try {
            const std::optional<Bytes> file = vfs_->read("wheel/menu/" + label);
            if (!file) return nullptr;
            const std::vector<size_t> sets = gt3r::find_tex1_sets(*file);
            if (sets.empty()) return nullptr;
            const ByteSpan data = ByteSpan(*file).subspan(sets.front());
            const gt3r::Tex1 set = gt3r::Tex1::parse(data);
            if (set.textures.empty()) return nullptr;
            gt3r::GsMemory gs;
            set.upload(data, gs);
            const gt3r::Tex1::Image face = set.decode(gs, 0);
            if (face.width == 0 || face.width != face.height) return nullptr;
            return std::make_unique<gt3r::Tex1::Image>(angled_wheel_icon(face));
        } catch (const std::exception& e) {
            LOG_WARN("Wheel tile %s: %s", label.c_str(), e.what());
            return nullptr;
        }
    }
    // A picture face's `from_disk` picture: a Tex1 file of the disc (`piece/nation_bg/japan.img`).
    const gt3r::Tex1::Image* disk_image(const std::string& path) {
        if (app_ && app_->db())
            if (const gt3r::Tex1::Image* course = app_->db()->mod_course_image(path)) return course;
        const auto [at, fresh] = disk_images_.try_emplace(path);
        std::unique_ptr<gt3r::Tex1::Image>& slot = at->second;
        if (!fresh || !vfs_) return slot.get();
        std::string name = path;
        while (!name.empty() && name[0] == '/') name.erase(0, 1);
        try {
            const std::optional<Bytes> data = vfs_->read(name);
            if (data && gt3r::Tex1::is_tex1(*data)) {
                const gt3r::Tex1 set = gt3r::Tex1::parse(*data);
                if (!set.textures.empty()) {
                    gt3r::GsMemory gs;
                    set.upload(*data, gs);
                    if (auto replacement = gt3r::texture_pack::pcsx2_ui_picture(set, gs, 0)) {
                        if (!fonts_.count("hn_14"))
                            for (u32& c : replacement->rgba) c = (c & 0x00ffffffu) | ((c >> 24) * 63 / 128) << 24;
                        const std::optional<menu::PicturePlace> place = menu::PicturePlace::of_wide(*replacement, set, gs);
                        slot = std::make_unique<gt3r::Tex1::Image>(std::move(*replacement));
                        if (place) disk_places_.emplace(slot.get(), *place);
                    } else {
                        if (!fonts_.count("hn_14")) set.upload(menu::Project::face_alpha(set, *data), gs);
                        slot = std::make_unique<gt3r::Tex1::Image>(set.decode(gs, 0));
                    }
                }
            }
            if (!data) // a mod car's (mod_car_pictures.h)
                if (std::optional<gt3r::Tex1::Image> own = mod_car_picture(*app_, name, [this](const std::string& disc) -> std::optional<gt3r::Tex1::Image> {
                        const gt3r::Tex1::Image* i = disk_image(disc);
                        return i ? std::optional<gt3r::Tex1::Image>(*i) : std::nullopt;
                    }))
                    slot = std::make_unique<gt3r::Tex1::Image>(std::move(*own));
        } catch (const std::exception& e) {
            LOG_WARN("Menu picture %s: %s", path.c_str(), e.what());
        }
        return slot.get();
    }

    // A car's paint (mColorChipFace 0x159C38): its words' colours in bands down the face (or shaded
    // from one to the next), the gloss picture added to them: the first for a metallic paint, the
    // second for a solid one. With no colour nothing is drawn.
    void chip(const Widget& w, const Rect& at, float opacity, const std::vector<Rgba>& tint) {
        const auto& word = w.chip;
        int n = 0;
        for (u32 band : word) n += (band >> 24) & 1;
        if (n <= 0) return;
        const bool metallic = (word[0] >> 25) & 1, shaded = (word[0] >> 26) & 1, reversed = (word[0] >> 27) & 1;
        // The bands' ends, as parts of the height from the first color on.
        static const float ends[4][4] = {{1, 1, 1, 1}, {0.5f, 1, 1, 1}, {0.5f, 0.75f, 1, 1}, {0.5f, 0.75f, 0.875f, 1}};
        static const float shades[4][4] = {{1, 1, 1, 1}, {1, 1, 1, 1}, {0.5f, 1, 1, 1}, {0.5f, 0.75f, 1, 1}};
        auto color = [&](int i) {
            const u32 band = word[size_t(i)];
            return Rgba{u8(band), u8(band >> 8), u8(band >> 16), 255};
        };
        const int bands = shaded && n > 1 ? n - 1 : n;
        float from = 0;
        for (int i = 0; i < bands; ++i) {
            const float to = (shaded && n > 1 ? shades : ends)[n - 1][i];
            const float y0 = reversed ? 1 - to : from, y1 = reversed ? 1 - from : to;
            Rgba top = color(i), bottom = shaded && n > 1 ? color(i + 1) : top;
            if (reversed) std::swap(top, bottom);
            fill({at.x, at.y + at.h * y0, at.w, at.h * (y1 - y0)}, {top, top, bottom, bottom}, opacity, false);
            from = to;
        }
        image(w.text(metallic ? "image_path0" : "image_path1"), at, tint, opacity, true, nullptr, false, nullptr, -1.0f, false); // (blend mode 1, ALPHA 0x48: 0x1598B8, 0x215ED0)
    }

    // One colour, or four for the corners clockwise from the top left.
    // `round`: with one colour, the corners rounded to that radius (at most half the
    // rectangle's sides), each a fan of 8 steps (mColorFace, 0x2857C0).
    void fill(const Rect& at, const std::vector<Rgba>& colors, float opacity, bool add, float round = 0) {
        if (colors.empty()) return;
        auto color = [&](size_t i) {
            const Rgba c = colors[colors.size() >= 4 ? i : 0];
            return SDL_FColor{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f * opacity};
        };
        const SDL_BlendMode blend = add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND;
        const float r = std::min({round, at.w / 2, at.h / 2});
        if (colors.size() != 1 || r <= 0) {
            static const SDL_FPoint none[4] = {};
            const SDL_FColor c[4] = {color(0), color(1), color(2), color(3)};
            quad(nullptr, at, none, c, blend);
            return;
        }
        // A fan from the middle round the outline: each corner's arc of 8 steps.
        std::vector<SDL_Vertex> v;
        const SDL_FColor c = color(0);
        v.push_back({to_screen(at.x + at.w / 2, at.y + at.h / 2), c, {0, 0}});
        const float cx[4] = {at.x + at.w - r, at.x + at.w - r, at.x + r, at.x + r}, cy[4] = {at.y + r, at.y + at.h - r, at.y + at.h - r, at.y + r};
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i <= 8; ++i) {
                const float a = (-90.0f + 90.0f * float(k) + 90.0f * float(i) / 8.0f) * 0.017453292f;
                v.push_back({to_screen(cx[k] + r * std::cos(a), cy[k] + r * std::sin(a)), c, {0, 0}});
            }
        std::vector<int> index;
        const int n = int(v.size()) - 1;
        for (int i = 0; i < n; ++i) index.insert(index.end(), {0, 1 + i, 1 + (i + 1) % n});
        SDL_SetRenderDrawBlendMode(r_, blend);
        SDL_RenderGeometry(r_, nullptr, v.data(), int(v.size()), index.data(), int(index.size()));
    }

    // A flash face (mFlashFace, 0x292D70 / 0x292E70): its movie's frame at the face's time (1/60 s
    // a picture from its start or its reset(t); round with `repeat`, else nothing past the end),
    // fitted inside the rectangle and centred.
    void flash(const LiveWidget& live, const Rect& at, float opacity) {
        const Widget& w = live.data;
        const std::string path = w.text("flash_path");
        if (path.empty()) return;
        const bool disk = w.number("from_disk") != 0;
        const std::string key = (disk ? std::string("/") : page_ + "|") + path;
        Flash& f = flashes_[key];
        if (!f.tried) {
            f.tried = true;
            std::optional<Bytes> file;
            if (disk && vfs_) {
                std::string name = path;
                while (!name.empty() && name[0] == '/') name.erase(0, 1);
                file = vfs_->read(name);
            } else file = project_->entry(page_, path);
            try {
                if (file && menu::FlashMovie::is_movie(*file)) {
                    f.movie = menu::FlashMovie::parse(*file);
                    for (const menu::FlashMovie::Image& im : f.movie.images) {
                        SDL_Texture* tex = nullptr;
                        if (size_t(im.offset) + im.size <= file->size()) {
                            const ByteSpan tex1(file->data() + im.offset, im.size);
                            if (gt3r::Tex1::is_tex1(tex1)) {
                                const gt3r::Tex1 set = gt3r::Tex1::parse(tex1);
                                gt3r::GsMemory gs;
                                set.upload(tex1, gs);
                                const gt3r::Tex1::Image img = set.decode(gs, 0);
                                tex = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(img.width), int(img.height));
                                if (tex) {
                                    SDL_UpdateTexture(tex, nullptr, img.rgba.data(), int(img.width * 4));
                                    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
                                }
                            }
                        }
                        f.textures.push_back(tex);
                    }
                    f.ok = true;
                }
            } catch (const std::exception& e) {
                LOG_WARN("Flash %s: %s", path.c_str(), e.what());
            }
        }
        if (!f.ok || f.movie.width <= 0 || f.movie.height <= 0) return;
        Clock& c = clocks_[&live];
        const int restarts = int(w.number("flash_restarts"));
        if (c.path != key || c.restarts != restarts || menu_frame < c.start) c.path = key, c.restarts = restarts, c.start = menu_frame, c.from = w.number("flash_restart_at");
        float time = c.from + float(menu_frame - c.start) / 60.0f;
        const float length = f.movie.frames > 0 && f.movie.rate > 0 ? float(f.movie.frames) / f.movie.rate : 0;
        if (length > 0 && time >= length) time = (!w.has("repeat") || w.number("repeat") != 0) ? std::fmod(time, length) : length;
        const float k = std::min(at.w / f.movie.width, at.h / f.movie.height);
        const float ox = at.x + (at.w - f.movie.width * k) / 2, oy = at.y + (at.h - f.movie.height * k) / 2;
        for (const menu::FlashQuad& q : f.movie.at(time)) {
            if (q.image < 0 || size_t(q.image) >= f.textures.size() || !f.textures[size_t(q.image)]) continue;
            SDL_Texture* tex = f.textures[size_t(q.image)];
            // The texture matrix gives the GS's coordinates, which run over the texture's power-of-two size (TW, TH): a 320 x 240
            // picture (Photo Travel's previews) is 512 x 256 to them, its whole width u = 0.625.
            auto pow2 = [](int n) { int p = 1; while (p < n) p <<= 1; return p; };
            const float ku = float(pow2(tex->w)) / float(tex->w), kv = float(pow2(tex->h)) / float(tex->h);
            const SDL_FPoint uv[4] = {{q.u0 * ku, q.v0 * kv}, {q.u1 * ku, q.v0 * kv}, {q.u1 * ku, q.v1 * kv}, {q.u0 * ku, q.v1 * kv}};
            const SDL_FColor col{std::min(q.r, 1.0f), std::min(q.g, 1.0f), std::min(q.b, 1.0f), std::clamp(q.a * opacity, 0.0f, 1.0f)};
            const SDL_FColor cols[4] = {col, col, col, col};
            SDL_SetTextureColorMod(tex, 255, 255, 255), SDL_SetTextureAlphaMod(tex, 255);
            quad(tex, {ox + q.x0 * k, oy + q.y0 * k, (q.x1 - q.x0) * k, (q.y1 - q.y0) * k}, uv, cols, SDL_BLENDMODE_BLEND);
        }
    }

    // A graph (mGraphFace, 0x2E88F8): its points as fractions of the rectangle, through the
    // transforms, each segment a band of the line's width across it (0x218430).
    void graph(const LiveWidget& live, const Rect& at, float opacity) {
        const Widget& w = live.data;
        const menu::GraphFaceSettings g = menu::graph_face_settings(w);
        const float half = g.line_width * 0.5f * scale_;
        const SDL_FColor c{g.color.r / 255.0f, g.color.g / 255.0f, g.color.b / 255.0f, g.color.a / 255.0f * opacity};
        std::vector<SDL_Vertex> v;
        std::vector<int> index;
        for (const auto& [p, q] : menu::graph_segments(g)) {
            const SDL_FPoint a = to_screen(at.x + p.x * at.w, at.y + p.y * at.h), b = to_screen(at.x + q.x * at.w, at.y + q.y * at.h);
            const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
            if (len <= 0) continue;
            const float ox = half * dy / len, oy = half * dx / len;
            const int base = int(v.size());
            v.push_back({{a.x + ox, a.y - oy}, c, {0, 0}});
            v.push_back({{a.x - ox, a.y + oy}, c, {0, 0}});
            v.push_back({{b.x + ox, b.y - oy}, c, {0, 0}});
            v.push_back({{b.x - ox, b.y + oy}, c, {0, 0}});
            index.insert(index.end(), {base, base + 1, base + 2, base + 1, base + 3, base + 2});
        }
        if (v.empty()) return;
        SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(r_, nullptr, v.data(), int(v.size()), index.data(), int(index.size()));
        if (app_->overlays.active(gt3r::overlay::Hook::EngineCurve)) draw_curve_overlay(live, g, at, opacity);
    }

    // The popup and the little chart behind it share the same face type. Only the
    // popup has both labelled axes. Give the script a local, upright drawing area.
    void draw_curve_overlay(const LiveWidget& live, const menu::GraphFaceSettings& g, const Rect& at, float opacity) {
        namespace overlay = gt3r::overlay;
        if (live.name != "power_gf" && live.name != "torque_gf") return;
        auto* pane = live.parent_widget();
        const auto* page = pane ? pane->page() : nullptr;
        if (!page || page->name != "EngineCurbePopup") return;
        while (pane && !pane->child("minRPM")) pane = pane->parent_widget();
        if (!pane) return;
        const auto lo = pane->child("minRPM"), hi = pane->child("maxRPM");
        if (!lo || !hi) return;
        const auto rpm = menu::graph_rpm_range(lo->data.text("text"), hi->data.text("text"));
        if (!rpm) return;
        const Rect box = bounds(at);
        if (!(box.w > 0 && box.h > 0)) return;
        std::vector<overlay::Graph::Point> points;
        points.reserve(g.points.size());
        for (const auto& p : g.points) points.push_back({p.x, p.y});
        const auto& c = g.color;
        const u32 rgba = (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a;
        const overlay::Graph curve{points, box.w, box.h, rpm->first, rpm->second, live.name == "power_gf", rgba};
        const auto dst = to_screen(box);
        overlay::render(app_->ui(), app_->overlays.draw(curve), {dst.x, dst.y, scale_, opacity});
    }

    // A frame (mFrameImageFace, 0x298288): nine parts about its frame_width x frame_height (menu::frame_parts), each its
    // picture stretched over it in the face's colour; with four, each part's corners have the face's own colours there
    // (0x2979A8). A part without a picture is filled with the colour.
    void frame(const Widget& w, const Rect& at, const std::vector<Rgba>& colors, float opacity, bool add) {
        std::vector<menu::FramePart> parts;
        if (online_test_) parts = menu::pictured_frame_parts(w, at.w, at.h);
        if (parts.empty()) {
            const auto nine = menu::frame_parts(w, at.w, at.h);
            parts.assign(nine.begin(), nine.end());
        }
        for (const menu::FramePart& part : parts) {
            const Rect r{at.x + part.at.x, at.y + part.at.y, part.at.w, part.at.h};
            const std::vector<Rgba> c = menu::frame_part_colors(colors, part.at, at.w, at.h);
            const std::string path = w.text(part.picture);
            // A 9-slice frame's parts join edge-to-edge (and mix pictures with plain fills), so keep each part's own outline.
            if (const gt3r::Tex1::Image* picture = path.empty() ? nullptr : project_->image(page_, path, true)) image(path, r, c, opacity, add, nullptr, false, picture, -1.0f, false);
            else fill(r, c.empty() ? std::vector<Rgba>{Rgba{}} : c, opacity, add);
        }
    }

    // "hm_16", or with a palette "hm_16#1"; none: `hn_14`, the text style's default
    // (0x246F58); ❓ a name the files do not have (`sw_20`): the menus' body font, `hm_16`.
    const gt3r::text::LatinFont* font_of(const Widget& w, gt3r::text::FontVariant* variant = nullptr, std::string* found = nullptr) const {
        // The text style's default font: `hn_14` (0x246F58); Prologue's `sw_16` (0x2F75D0).
        std::string name = w.text("font", fonts_.count("hn_14") ? "hn_14" : "sw_16");
        if (const size_t hash = name.find('#'); hash != std::string::npos) {
            if (variant) *variant = name.compare(hash, 2, "#0") == 0 ? gt3r::text::FontVariant::Outlined : gt3r::text::FontVariant::Plain;
            name.resize(hash);
        } else if (variant && name.rfind("FC_", 0) == 0)
            *variant = gt3r::text::FontVariant::Outlined; // (Prologue's race.fnt; ✔ the lesson page's times)
        auto it = fonts_.find(name);
        if (it == fonts_.end()) it = fonts_.find("hm_16");
        if (it == fonts_.end()) it = fonts_.find("sw_16");
        if (found && it != fonts_.end()) *found = it->first;
        return it == fonts_.end() ? nullptr : it->second;
    }
    // A face's text style: its font and scales; the alignment and colour are set by the caller.
    menu::TextStyle style_of(const Widget& w, gt3r::text::FontVariant* variant = nullptr) const {
        menu::TextStyle st;
        std::string name;
        st.font = font_of(w, variant, &name);
        if (const auto sp = spacing_.find(name); sp != spacing_.end()) st.spacing = sp->second;
        if (const auto g = fonts_.find("Gaiji"); g != fonts_.end()) st.gaiji = g->second;
        st.button_colors = button_colors_;
        st.scale_x = w.number("scale_x", 1), st.scale_y = w.number("scale_y", 1);
        st.last_by_width = !st.spacing.gt3; // (❓ Prologue's renderer is not read for it)
        // ❓ The double-byte face nearest the font's cell (unicode.kf has one).
        if (kanji_ && st.font) st.kanji = kanji_->face_for_height(st.font->kanji_height);
        return st;
    }
    // The project whose pages are drawn, and its language's double-byte font (read once).
    void use(menu::Project& project) {
        project_ = &project;
        auto [it, fresh] = kanji_fonts_.try_emplace(project.language());
        if (fresh && vfs_)
            for (const std::string& path : menu::kanji_font_paths(project.language(), online_test_)) {
                const std::optional<Bytes> file = vfs_->read(path);
                if (!file || !menu::KanjiFont::is_font(*file)) continue;
                try {
                    menu::KanjiFont parsed = menu::KanjiFont::parse(*file);
                    if (!it->second) it->second = std::move(parsed);
                    else it->second->merge_fallback(parsed);
                } catch (const std::exception& e) {
                    LOG_WARN("%s: %s", path.c_str(), e.what());
                }
            }
        kanji_ = it->second ? &*it->second : nullptr;
    }
    // A double-byte cell in a palette: its place in the face's atlas, filled on first use.
    SDL_Texture* kanji_cell(const menu::KanjiFace& face, size_t palette, u32 code, SDL_FRect& src) {
        return kanji_ ? kanji_cells_.cell(*kanji_, face, palette, code, src) : nullptr;
    }
    float width_of(const std::string& line, menu::TextStyle st) const {
        st.align = gt3r::text::HAlign::Left, st.valign = gt3r::text::VAlign::Top;
        return menu::layout_menu_text(line, st, 0, 0).width;
    }
    // abbreviate() (0x48F790): a text not narrower than `w` keeps as many letters as stay narrower with three dots, at most its
    // share w / width of them. It measures as a text of several lines does, half a space less than the pen's way.
    std::string abbreviated(std::string s, menu::TextStyle st, float w) const {
        st.one_line = false;
        const float width = width_of(s, st);
        if (width < w || s.empty()) return s;
        std::vector<size_t> ends{0}; // where each letter ends
        for (size_t i = 1; i <= s.size(); ++i)
            if (i == s.size() || (u8(s[i]) & 0xC0) != 0x80) ends.push_back(i);
        for (size_t n = size_t(float(ends.size() - 1) * (w / width)); n > 0; --n)
            if (std::string cut = s.substr(0, ends[n]) + "..."; width_of(cut, st) < w) return cut;
        return "...";
    }
    // Whether the program's word wrapper spreads an `equalized` face's lines: not in Japanese,
    // Korean and Chinese (0x245568: language 0 and 9 to 11), nor in Prologue.
    bool word_wrapper() const {
        if (!fonts_.count("hn_14")) return false;
        const std::string lang = project_ ? project_->language() : std::string("US");
        return lang != "JP" && lang != "KR" && lang != "TW" && lang != "CN";
    }
    static bool has_cjk(const std::string& s) {
        for (size_t i = 0; i + 2 < s.size(); ++i)
            if (u8(s[i]) >= 0xE2 && u8(s[i]) <= 0xEF) return true;
        return false;
    }
    // A text of several lines, broken as its face's text style has it: `equalized` by the word
    // wrapper; else a face whose text is `aligned` (the default) only at its line ends; one whose
    // text is not, at the character that would pass its right edge.
    std::string wrapped(const std::string& s, const menu::TextStyle& st, float width, const Widget& face, bool drawn = true) const {
        const bool box = face.type == "TextBoxFace";
        if (drawn && face.number("equalized") != 0 && word_wrapper() && !has_cjk(s)) return wrapped_words(s, st, width);
        if (!box) return face.has("aligned") && face.number("aligned") == 0 ? broken_characters(s, st, width) : s;
        // ❓ A text box's own break (mTextBoxFace) is not read: at a space where the next word would
        // pass the width. Prologue's carry their line ends (its card dialog's first line passes
        // its face's width by 5 pixels in one line).
        if (!fonts_.count("hn_14")) return s;
        std::string out, line;
        auto flush = [&] { out += line, line.clear(); };
        size_t at = 0;
        while (at <= s.size()) {
            const size_t end = std::min(s.find_first_of(" \n", at), s.size());
            const std::string word = s.substr(at, end - at);
            const std::string tried = line.empty() ? word : line + " " + word;
            if (!line.empty() && width_of(tried, st) > width + 0.5f) flush(), out += '\v', line = word;
            else line = tried;
            if (end < s.size() && s[end] == '\n') flush(), out += '\n';
            at = end + 1;
        }
        flush();
        return out;
    }
    // The renderer's break (0x490660, 0x492748, 0x492E14): when the pen after a character reaches
    // the width less the font's double-byte step, the next character starts a line, unless it is
    // one that may not (. , ' and, after a double-byte character, the comma, the full stop, the
    // closing bracket, the small kana and the full-width dash).
    std::string broken_characters(const std::string& s, const menu::TextStyle& st, float width) const {
        const gt3r::text::FontGlyph* space_glyph = st.font ? st.font->glyph(' ') : nullptr;
        const int advance = space_glyph ? int(space_glyph->advance) : st.font ? int(st.font->size / 2) : 8;
        const float pen_extra = float(advance / 2) * st.scale_x; // (a line's width is its pen less that)
        const float limit = width - float(st.spacing.wide_advance) * st.scale_x;
        std::string out, line;
        // The widths of the line's beginnings, from one walk of the line (to its line end) where it starts.
        size_t start = 0;
        std::vector<std::pair<size_t, float>> widths;
        auto line_width = [&] {
            if (widths.empty()) {
                const size_t end = s.find('\n', start);
                widths = menu::menu_text_widths(std::string_view(s).substr(start, end == std::string::npos ? std::string::npos : end - start), st);
            }
            const auto it = std::lower_bound(widths.begin(), widths.end(), line.size(), [](const auto& w, size_t at) { return w.first < at; });
            return it != widths.end() && it->first == line.size() ? it->second : width_of(line, st); // (inside a mark: laid out by itself)
        };
        auto new_line = [&](size_t at) { line.clear(), widths.clear(), start = at; };
        for (size_t at = 0; at < s.size();) {
            const u8 c = u8(s[at]);
            size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (c == '%' && at + 1 < s.size()) n = s[at + 1] == 'C' ? 5 : s[at + 1] == 'B' ? 3 : 2;
            n = std::min(n, s.size() - at);
            const std::string ch = s.substr(at, n);
            at += n;
            if (c == '\n') {
                out += line, out += '\n', new_line(at);
                continue;
            }
            line += ch;
            if (at >= s.size() || s[at] == '\n' || line_width() + pen_extra < limit) continue;
            const std::string rest = s.substr(at, 3);
            bool stays = rest[0] == '.' || rest[0] == ',' || rest[0] == '\'';
            if (c >= 0xE0)
                for (const char* k : {"\u3001", "\u3002", "\u300C", "\u3083", "\u3085", "\u3087", "\u3063", "\uFF0D"}) stays |= rest == k;
            if (stays) continue;
            out += line, out += '\n', new_line(at);
        }
        return out + line;
    }
    // The program's word wrapper (0x245C90, the online public test's 0x3BA5D0): each word measured by itself, its last letter
    // by its own width, then a space. The word that reaches the face's width starts the next line; one with hyphens leaves there
    // the part up to the last hyphen that fits, judged by the word's mean letter (0x245B48). Spaces before a word are skipped.
    std::string wrapped_words(const std::string& s, menu::TextStyle st, float width) const {
        const gt3r::text::FontGlyph* space_glyph = st.font ? st.font->glyph(' ') : nullptr;
        const float space = float(space_glyph ? int(space_glyph->advance) : st.font ? int(st.font->size / 2) : 8) * st.scale_x;
        st.one_line = true, st.last_by_width = true, st.justify_width = 0; // (a word's width is its pen's)
        std::string out, line;
        float cur = 0;
        auto flush = [&](const char* end) { out += line, out += end, line.clear(), cur = 0; };
        for (size_t at = 0; at < s.size();) {
            at = std::min(s.find_first_not_of(' ', at), s.size());
            const size_t end = std::min(s.find_first_of(" \n", at), s.size());
            std::string word = s.substr(at, end - at);
            float w = word.empty() ? 0.0f : width_of(word, st);
            if (!line.empty() && cur + w >= width) {
                size_t hyphen = std::string::npos;
                if (w > 0 && word.size() < 64) {
                    const int letters = int((width - cur) / (w / float(word.size())));
                    for (int k = 0; k < letters && size_t(k) + 1 < word.size(); ++k)
                        if (word[size_t(k)] == '-') hyphen = size_t(k);
                }
                if (hyphen == std::string::npos) flush("\v");
                else {
                    line += " " + word.substr(0, hyphen + 1), flush("\x0e");
                    word.erase(0, hyphen + 1), w = width_of(word, st);
                }
            }
            if (!word.empty()) line = line.empty() ? word : line + " " + word;
            cur += w + space;
            if (end < s.size() && s[end] == '\n') flush("\n");
            at = end + 1;
        }
        return out + line;
    }

    SDL_Texture* atlas_of(const gt3r::text::LatinFont& font, gt3r::text::FontVariant variant) {
        SDL_Texture*& atlas = atlases_[{&font, int(variant)}];
        if (!atlas) {
            const gt3r::Tex1::Image& img = menu::shown_atlas(font, int(variant));
            if (!img.width || !img.height) return nullptr;
            atlas = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(img.width), int(img.height));
            if (!atlas) return nullptr;
            SDL_UpdateTexture(atlas, nullptr, img.rgba.data(), int(img.width * 4));
            shape::mark(atlas, img);
            SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(atlas, SDL_SCALEMODE_LINEAR);
        }
        return atlas;
    }

    // An input's caret (0x2A8170): 4 wide and as high as a line where the next letter goes, in half the text's color, while the face
    // has the focus state, 15 pictures of 30 (0x2A8480).
    // `anchor`, `widen`: the line's widening about where it is aligned (a font drawn narrow for a 16:9 TV: picture_shape.h).
    void caret(const Widget& w, const std::string& s, float x, float y, float line, menu::TextStyle st, const Rgba& color, float opacity,
               float anchor, float widen) {
        if (menu_frame % 30 >= 15) return;
        const size_t after = size_t(std::max(w.number("input_after"), 0.0f));
        size_t cut = s.size();
        for (size_t k = 0; k < after && cut > 0; ++k) cut = menu::utf8_before(s, cut);
        // Where the next letter's pen is.
        st.align = gt3r::text::HAlign::Left, st.valign = gt3r::text::VAlign::Top;
        const menu::TextLayout next = menu::layout_menu_text(s.substr(0, cut) + "M", st, 0, 0), alone = menu::layout_menu_text("M", st, 0, 0);
        const float pen = next.glyphs.empty() || alone.glyphs.empty() ? 0.0f : next.glyphs.back().x - alone.glyphs[0].x;
        fill({anchor + (x + pen - anchor) * widen, y, 4, line}, {Rgba{color.r, color.g, color.b, u8(color.a / 2)}}, opacity, false);
    }

    // `id`: the live face (a tool tip's motion is kept by it).
    void text(const Widget& w, const Rect& at, float opacity, const Rect& clip, const void* id = nullptr, bool typing = false) {
        std::string s = w.text("text");
        if (s.empty()) s = w.text("value"); // a tool tip's, an input's
        if (s.empty() && w.has("key")) {
            const std::string page = w.has("key_page") ? w.text("key_page") : page_;
            // A tool tip's key names its page's "TOOLTIP|<key>" (0x249B70); ❓ the key's own text
            // when there is none, and nothing when the key has no text either (the category
            // pages' "Real": the original's strip is empty).
            if (w.type == "ToolTipFace") s = project_->translate(page, "TOOLTIP|" + w.text("key"));
            if (s.empty() || s == "TOOLTIP|" + w.text("key")) {
                s = project_->translate(page, w.text("key"));
                if (w.type == "ToolTipFace" && s == w.text("key")) s.clear();
            }
        }
        const bool empty = s.empty();
        if (empty && typing) s = " ";
        if (s.empty()) return;
        gt3r::text::FontVariant variant = gt3r::text::FontVariant::Plain;
        menu::TextStyle st = style_of(w, &variant);
        if (!st.font) return;
        // (A text face's or tool tip's line ends do nothing without `multiline`, 0x490760: the cars' descriptions run on one line.)
        st.one_line = (w.type == "TextFace" || w.type == "ToolTipFace") && w.number("multiline") == 0;
        // adjustScale(): drawn narrower when it would pass the face's width; abbreviate(): cut
        // there and ended in dots.
        if (at.w > 0) {
            if (const int adjust = int(w.number("adjust_scale")); adjust != 0) {
                // (0x2455C0: each axis by itself, where the text passes the face; the width is the widest line's.)
                menu::TextStyle plain = st;
                plain.align = gt3r::text::HAlign::Left, plain.valign = gt3r::text::VAlign::Top;
                const menu::TextLayout size = menu::layout_menu_text(s, plain, 0, 0);
                if ((adjust & 1) && size.width > at.w) st.scale_x *= at.w / size.width;
                if ((adjust & 2) && size.height > at.h && at.h > 0) st.scale_y *= at.h / size.height;
            } else if (w.number("abbreviate") != 0 && s.find('\n') == std::string::npos) s = abbreviated(std::move(s), st, at.w);
        }
        if ((w.number("multiline") != 0 || w.type == "TextBoxFace") && w.number("packing") == 0 && at.w > 0) s = wrapped(s, st, at.w, w);
        // Where in its rectangle: 0..8, rows from the top, columns from the left; the middle (4)
        // when not given (the text style's default).
        // The program's word wrapper (`equalized`, 0x245C90) draws word by word from the pen at the
        // rectangle's top left (0x490A08, 0x490660, 0x490760), and so does the renderer a text that
        // is not `aligned` (0x491490): `align` is not used there, and a text taller than its
        // rectangle runs on below it (the Driving Missions' texts).
        const bool spread = w.number("equalized") != 0 && at.w > 0 && word_wrapper();
        const bool unaligned = w.type == "TextFace" && w.has("aligned") && w.number("aligned") == 0;
        const int align = spread || unaligned ? 0 : w.has("align") ? int(w.number("align")) : 4;
        // (An input's letters start at the left whatever `align` says, 0x411028; its row is kept.)
        const bool input = w.type == "InputTextFace";
        const int col = input ? 0 : align % 3, row = align / 3;
        st.align = col == 0 ? gt3r::text::HAlign::Left : col == 1 ? gt3r::text::HAlign::Center : gt3r::text::HAlign::Right;
        st.valign = row == 0 ? gt3r::text::VAlign::Top : row == 1 ? gt3r::text::VAlign::Middle : gt3r::text::VAlign::Bottom;
        float x = col == 0 ? at.x : col == 1 ? at.x + at.w / 2 : at.x + at.w;
        float y = row == 0 ? at.y : row == 1 ? at.y + at.h / 2 : at.y + at.h;
        std::optional<Rect> tip_clip;
        if (w.type == "ToolTipFace") {
            // A tool tip is not aligned (its style's `aligned` off, 0x248DD0): a new text rises
            // into the face, in the middle across when it fits 95 % of it, else from 5 % in and
            // scrolling (menu/faces_tooltip.*); cut to the face.
            const float tw = width_of(s, st);
            st.align = gt3r::text::HAlign::Left, st.valign = gt3r::text::VAlign::Top;
            Tip& tip = tips_[id ? id : &w];
            if (tip.text != s || tip.w != at.w) {
                tip.text = s, tip.w = at.w;
                tip.scroll.start(tw, at.w, at.h);
                tip.stepped = menu_frame;
            }
            for (int n = 0; tip.stepped < menu_frame && n < 600; ++n, ++tip.stepped) tip.scroll.step(tip_hold);
            tip.stepped = menu_frame;
            tip.seen = menu_frame;
            x = at.x + tip.scroll.x(), y = at.y + tip.scroll.y();
            tip_clip = menu::cut(clip, bounds(at));
        }
        const Rgba base = w.color("text_color").value_or(Rgba{212, 212, 212, 255}); // the text style's default
        st.color = {base.r, base.g, base.b, base.a};
        if (spread) st.justify_width = at.w;
        // An input's line longer than the face runs on to the left, with 16 kept for the caret after it.
        if (input && at.w > 0)
            if (const float over = width_of(s, st) + 16 - at.w; over > 0) x -= over, tip_clip = menu::cut(clip, bounds(at));
        const menu::TextLayout lay = menu::layout_menu_text(s, st, x, y);

        // A pass of the glyphs; `shadow`: all in one colour, offset. A font drawn narrow for a 16:9 TV widens the line about where
        // its alignment holds it (picture_shape.h).
        auto pass = [&](const Rgba* shadow, float dx, float dy) {
            const shape::Anchor anchor(to_screen(x + dx, y + dy).x);
            for (const menu::PlacedGlyph& g : lay.glyphs) {
                if (!g.sw || !g.sh) continue;
                SDL_Texture* atlas = nullptr;
                SDL_FRect src{float(g.sx), float(g.sy), float(g.sw), float(g.sh)};
                if (g.font) {
                    const gt3r::text::FontVariant v = g.font == st.font ? variant : gt3r::text::FontVariant::Plain;
                    atlas = atlas_of(*g.font, v);
                    const auto k = menu::atlas_scale(*g.font, int(v));
                    src = {src.x * k[0], src.y * k[1], src.w * k[0], src.h * k[1]};
                } else if (st.kanji) {
                    // A double-byte cell: the face's pair of palettes, the font's variant of it.
                    const size_t face_index = size_t(st.kanji - kanji_->faces.data());
                    atlas = kanji_cell(*st.kanji, face_index * 2 + size_t(variant), g.code, src);
                }
                if (!atlas) continue;
                const Rgba c = shadow ? *shadow : Rgba{g.color.r, g.color.g, g.color.b, g.color.a};
                SDL_SetTextureColorMod(atlas, c.r, c.g, c.b);
                SDL_SetTextureAlphaMod(atlas, u8(std::clamp(c.a * opacity, 0.0f, 255.0f)));
                if (m_.identity()) {
                    const SDL_FRect dst = to_screen({g.x + dx, g.y + dy, g.w, g.h});
                    shape::render_texture(r_, atlas, &src, &dst);
                    continue;
                }
                float aw = 1, ah = 1;
                SDL_GetTextureSize(atlas, &aw, &ah);
                const float u0 = src.x / aw, v0 = src.y / ah, u1 = (src.x + src.w) / aw, v1 = (src.y + src.h) / ah;
                const SDL_FPoint uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
                const SDL_FColor fc{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, std::clamp(c.a * opacity / 255.0f, 0.0f, 1.0f)};
                const SDL_FColor fcs[4] = {fc, fc, fc, fc};
                SDL_SetTextureColorMod(atlas, 255, 255, 255);
                SDL_SetTextureAlphaMod(atlas, 255);
                quad(atlas, {g.x + dx, g.y + dy, g.w, g.h}, uv, fcs, SDL_BLENDMODE_BLEND);
            }
        };
        if (tip_clip) set_clip(*tip_clip);
        if (const float shadow = w.number("shadow"); shadow > 0) {
            const Rgba sc = w.color("shadow_color").value_or(Rgba{0, 0, 0, 255});
            pass(&sc, shadow, shadow);
        }
        pass(nullptr, 0, 0);
        if (typing) {
            SDL_Texture* atlas = st.font ? atlas_of(*st.font, variant) : nullptr;
            caret(w, empty ? std::string() : s, lay.x, lay.y, lay.height, st, base, opacity, x, atlas ? shape::factor(atlas, 0) : 1.0f);
        }
        if (tip_clip) set_clip(clip);
    }

    // A face is drawn in its parent's state, any other widget in its own (0x231508), shown by its condition (0x265DC8).
    void widget(const LiveWidget& live, const Rect& parent, float opacity, const Rect& clip, int parent_state, bool on_plate = false, bool wide_map = false) {
        const Widget& w = live.data;
        const int state = menu::drawn_state(live, parent_state) | forced_;
        // (The present page hides its car face while its roulette runs in the face's place.)
        if (w.has("visible") && w.number("visible") == 0 && !(w.type == "CarFace" && menu::prize_roulette_of(live))) return;
        if (!menu::state_shows(state, int(w.number("visible_condition")), int(w.number("visible_compare")))) return;
        Rect at = parent;
        if (const std::optional<Rect> g = w.rect("geometry")) at = {parent.x + g->x, parent.y + g->y, g->w, g->h};
        const Rect base_at = at;
        opacity *= std::clamp(w.number("opacity", 1), 0.0f, 1.0f);
        if (opacity <= 0) return;
        // A widget made larger (a move actor's, a list's chosen row) grows about its middle.
        if (const float sx = w.number("sx", 1), sy = w.number("sy", 1); sx != 1 || sy != 1)
            at = {at.x - at.w * (sx - 1) / 2, at.y - at.h * (sy - 1) / 2, at.w * sx, at.h * sy};
        // The face's own alpha, not its children's (mWidget's slots 56 to 59): the alpha of its colors, whatever the layout gave
        // them (mColorFace 0x2862F8).
        const std::string& t = w.type;
        const bool colored = t == "ColorFace" || t == "ImageFace" || t == "ProgressFace" || t == "FrameImageFace";
        const float own_alpha = std::clamp(w.number("alpha", 1), 0.0f, 1.0f);
        const float face = colored ? opacity : opacity * own_alpha;
        ++widgets_drawn;
        // Its own transform carries to its children.
        const Affine outer = m_;
        if (const Affine own = widget_transform(w, at); !own.identity()) m_ = m_.after(own);
        struct Restore {
            Affine& m;
            Affine was;
            ~Restore() { m = was; }
        } restore{m_, outer};
        if (boxes) boxes->push_back({&live, menu::cut(clip, bounds(at)), live.weak_from_this()});
        std::vector<Rgba> colors = w.colors("color");
        if (colored && w.has("alpha")) {
            if (colors.empty()) colors.push_back(Rgba{});
            for (Rgba& c : colors) c.a = u8(std::lround(own_alpha * 255));
        }
        const bool add = w.number("blend") != 0;
        if (t == "ColorFace") {
            const bool can_wide_col = beside > 0 && axis_aligned_full() && w.number("round") == 0;
            const bool full_span = can_wide_col && at.x <= 1.5f && at.x + at.w >= 638.5f && clip.x <= 1.5f && clip.x + clip.w >= 638.5f;
            const bool side_left = !full_span && wide_on() && can_wide_col && at.x <= 1.5f && clip.x <= 1.5f &&
                                   (at.h >= 200.0f || (live.name == "bg" && at.y < 80.0f && at.w >= 200.0f));
            const bool side_right = !full_span && wide_on() && can_wide_col && at.x + at.w >= 638.5f && clip.x + clip.w >= 638.5f && at.h >= 200.0f;
            if (full_span) {
                // (Over a picture wider than the page: on to the screen's edges in the colors it has at its own.)
                set_clip({-beside, clip.y, 640 + 2 * beside, clip.h});
                if (colors.size() < 4) fill({-beside, at.y, 640 + 2 * beside, at.h}, colors, face, add);
                else {
                    fill(at, colors, face, add);
                    const float lw = std::max(0.0f, at.x + beside), rw = std::max(0.0f, 640 + beside - at.x - at.w);
                    if (lw > 0.1f) fill({-beside, at.y, lw, at.h}, {colors[0], colors[0], colors[3], colors[3]}, face, add);
                    if (rw > 0.1f) fill({at.x + at.w, at.y, rw, at.h}, {colors[1], colors[1], colors[2], colors[2]}, face, add);
                }
                set_clip(clip);
            } else if (side_left || side_right) {
                set_clip({side_left ? -beside : clip.x, clip.y, (side_right ? 640 + beside : clip.x + clip.w) - (side_left ? -beside : clip.x), clip.h});
                fill(at, colors, face, add);
                if (side_left) {
                    const float lw = std::max(0.0f, at.x + beside);
                    if (lw > 0.1f) fill({-beside, at.y, lw, at.h}, colors.size() >= 4 ? std::vector<Rgba>{colors[0], colors[0], colors[3], colors[3]} : colors, face, add);
                }
                if (side_right) {
                    const float rw = std::max(0.0f, 640 + beside - at.x - at.w);
                    if (rw > 0.1f) fill({at.x + at.w, at.y, rw, at.h}, colors.size() >= 4 ? std::vector<Rgba>{colors[1], colors[1], colors[2], colors[2]} : colors, face, add);
                }
                set_clip(clip);
            } else fill(at, colors, face, add, w.number("round"));
        }
        else if (t == "ImageFace" || t == "ProgressFace") {
            // `texcoord`: the picture's corners clockwise from the top left.
            SDL_FPoint uv[4];
            const menu::Property* tc = w.find("texcoord");
            const bool has_uv = tc && tc->items.size() >= 4;
            if (has_uv)
                for (size_t i = 0; i < 4; ++i)
                    uv[i] = {tc->items[i].values.size() > 0 ? std::strtof(tc->items[i].values[0].c_str(), nullptr) : 0,
                             tc->items[i].values.size() > 1 ? std::strtof(tc->items[i].values[1].c_str(), nullptr) : 0};
            // A picture the script holds (`image_chunk`), else the one the layout names.
            const gt3r::Tex1::Image* chunk = nullptr;
            if (live.runtime && w.has("image_chunk")) {
                const auto& held = live.runtime->game().chunk_pictures;
                if (const auto it = held.find(w.text("image_chunk")); it != held.end()) chunk = &it->second;
            }
            const bool is_bg_name = live.name == "bg" || live.name == "bg0" || live.name == "bg1" || live.name == "bg2";
            const bool full_img = wide_on() && t == "ImageFace" && axis_aligned_full() && at.x <= 1.5f && at.x + at.w >= 638.5f && clip.x <= 1.5f && clip.x + clip.w >= 638.5f;
            const bool edge_img_l = !full_img && wide_on() && t == "ImageFace" && axis_aligned_full() && is_bg_name && at.h >= 200.0f && at.x <= 1.5f && clip.x <= 1.5f;
            const bool edge_img_r = !full_img && wide_on() && t == "ImageFace" && axis_aligned_full() && is_bg_name && at.h >= 200.0f && at.x + at.w >= 638.5f && clip.x + clip.w >= 638.5f;
            if (full_img || edge_img_l || edge_img_r) {
                const bool ex_l = full_img || edge_img_l, ex_r = full_img || edge_img_r;
                const float cx0 = ex_l ? -beside : clip.x;
                const float cx1 = ex_r ? 640.0f + beside : clip.x + clip.w;
                set_clip({cx0, clip.y, cx1 - cx0, clip.h});
                wide_image(w.text("image_path"), at, colors, face, add, has_uv ? uv : nullptr, w.number("from_disk") != 0, chunk, base_at.w, !on_plate, ex_l, ex_r);
                set_clip(clip);
            } else {
                if (beside > 0 && !wide_backdrop && t == "ImageFace" && m_.identity() && !add && at.x <= 0.5f && at.x + at.w >= 639.5f && at.y <= 0.5f && at.y + at.h >= 447.5f &&
                    clip.x <= 0 && clip.x + clip.w >= 640) {
                    // (A picture over the whole page, a whole-screen page's (the prize page's `bg`): over a picture wider than the
                    // page the sides are black, as beside the menus' own pages, not what is under the page.)
                    set_clip({-beside, clip.y, 640 + 2 * beside, clip.h});
                    const std::vector<Rgba> black{Rgba{0, 0, 0, 255}};
                    fill({-beside, at.y, beside, at.h}, black, face, false);
                    fill({640, at.y, beside, at.h}, black, face, false);
                    set_clip(clip);
                }
                image(w.text("image_path"), at, colors, face, add, has_uv ? uv : nullptr, w.number("from_disk") != 0, chunk, base_at.w, !on_plate);
            }
        }
        else if (t == "FrameImageFace") frame(w, at, colors, face, add);
        else if (t == "ToolTipFace" && w.number("detached") == 0 && w.number("told") == 0 && w.text("value").empty() && w.text("text").empty() && w.text("key").empty()) {
            // An attached tip: the focused widget's own tool tip (0x235CF8 on focus entry: the root's focus
            // +0xC8, its `tooltip` flag +0x98 bit 25 and `tooltip_key` +0x8C; no parent's), none without.
            Widget tip = w;
            auto put = [&tip](const char* name, const std::string& value) {
                for (menu::Property& p : tip.properties)
                    if (p.name == name) return void(p.values = {value});
                menu::Property p;
                p.name = name, p.type = "string", p.values = {value};
                tip.properties.push_back(p);
            };
            LiveWidget* page = const_cast<LiveWidget&>(live).page();
            std::shared_ptr<LiveWidget> focus = page ? page->focus.lock() : nullptr;
            if (LiveWidget* f = focus.get(); f && f->data.number("tooltip") != 0) {
                // Added wheel makers supply the name directly, without a translation key on the disc.
                if (f->data.has("tooltip_text")) put("text", f->data.text("tooltip_text"));
                else if (!f->data.text("tooltip_key").empty()) {
                    put("key", f->data.text("tooltip_key"));
                    if (LiveWidget* fp = f->page()) put("key_page", fp->name);
                }
            }
            text(tip, at, face, clip, &live);
        } else if (t == "TextFace" || t == "InputTextFace" || t == "InputNumberFace" || t == "ToolTipFace" || t == "TextBoxFace")
            text(w, at, face, clip, &live, t == "InputTextFace" && (state & menu::kFocus));
        else if (t == "ColorChipFace") {
            chip(w, at, face, colors);
        } else if (t == "GraphFace") graph(live, at, face);
        else if (t == "FlashFace") {
            // (Cut to the face's rectangle: 0x272C60's clip.)
            const Rect own = menu::cut(clip, bounds(at));
            if (own.w > 0 && own.h > 0) {
                set_clip(own);
                flash(live, at, face);
                set_clip(clip);
            }
        }
        else if (draw_live) {
            const bool wide_3d = wide_on() && (live.is("CarFace") || live.is("ModelFace")) && clip.x <= 1.5f && clip.x + clip.w >= 638.5f;
            const bool wide_movie = wide_on() && live.is("MovieFace") && axis_aligned_full() &&
                                    at.x <= 1.5f && at.x + at.w >= 638.5f && at.y <= 1.5f && at.y + at.h >= 380.0f &&
                                    w.number("repeat", 1) != 0 && clip.x <= 1.5f && clip.x + clip.w >= 638.5f;
            if (wide_3d || wide_movie) set_clip({-beside, clip.y, 640 + 2 * beside, clip.h});
            draw_live(live, project_, page_, at, to_screen(bounds(at)), face);
            if (wide_3d || wide_movie) set_clip(clip);
        }

        Rect inner = clip;
        const bool clips = w.has("clip") ? w.number("clip") != 0 : menu::clips_by_default(t);
        const Rect b = bounds(at);
        const bool start_wide_map = wide_on() && axis_aligned_full() && (t == "ScrollWindow" || t == "PhotoMapWindow") &&
                                    b.x <= 0.5f && b.x + b.w >= 639.5f && b.y <= 0.5f && b.y + b.h >= 380.0f &&
                                    clip.x <= 0.5f && clip.x + clip.w >= 639.5f;
        const bool keep_wide_map = wide_map && wide_on() && live.name == "clip" && b.x <= 0.5f && b.x + b.w >= 639.5f;
        bool clip_changed = false;
        if (start_wide_map || keep_wide_map) {
            const float y0 = std::max(clip.y, b.y);
            const float y1 = std::min(clip.y + clip.h, b.y + b.h);
            inner = {-beside, y0, 640 + 2 * beside, std::max(y1 - y0, 0.0f)};
            if (inner.w <= 0 || inner.h <= 0) return;
            set_clip(inner);
            clip_changed = true;
        } else if (clips) {
            inner = menu::cut(clip, b);
            if (inner.w <= 0 || inner.h <= 0) return;
            set_clip(inner);
            clip_changed = true;
        }
        const bool child_wide_map = start_wide_map;
        const bool open_menu = t == "OptionMenu" && w.number("is_popuped") != 0;
        // A texture pack's plate (a picture that fills its box, not drawn wider): the pictures over it are drawn to match it, the
        // A-spec and B-spec over an event ticket's. Not the whole page's background.
        std::optional<Rect> plate;
        for (const auto& c : live.children) {
            if (open_menu && c->name == "popup") {
                over_.push_back({c.get(), at, opacity, state, m_});
                continue;
            }
            bool over = false;
            if (shape::g_widen && c->data.type == "ImageFace") {
                Rect r = at;
                if (const std::optional<Rect> g = c->data.rect("geometry")) r = {at.x + g->x, at.y + g->y, g->w, g->h};
                over = plate && r.x >= plate->x - 1 && r.y >= plate->y - 1 && r.x + r.w <= plate->x + plate->w + 1 && r.y + r.h <= plate->y + plate->h + 1;
                if (const std::string path = c->data.text("image_path"); !path.empty() && c->data.number("from_disk") == 0 && r.w < 640)
                    if (const menu::PicturePlace* place = project_->place(project_->image(page_, path)); place && !place->narrow) plate = r;
            }
            widget(*c, at, opacity, inner, state, over, child_wide_map);
        }
        if (clip_changed) set_clip(clip);
    }

    struct Over {
        const LiveWidget* live;
        Rect parent;
        float opacity;
        int state;
        Affine m;
    };
    std::vector<Over> over_;
    int forced_ = 0; // the bits every widget is drawn in (the viewer's)
    struct Tip {
        std::string text;
        float w = 0;
        menu::ToolTipScroll scroll;
        u64 stepped = 0, seen = 0;
    };
    std::map<const void*, Tip> tips_; // by the live tool tip face
    struct Measured {
        std::string key; // what the size was measured from
        float w = 0, h = 0;
        u64 seen = 0;
    };
    std::unordered_map<const LiveWidget*, Measured> measured_; // by the live text face
    menu::Project* project_ = nullptr;
    SDL_Renderer* r_;
    KanjiCells kanji_cells_; // the double-byte fonts' cells
    std::vector<gt3r::text::FontFile> files_;
    std::map<std::string, const gt3r::text::LatinFont*> fonts_;
    std::map<std::string, menu::FontSpacing> spacing_;
    std::array<menu::TextColor, 4> button_colors_{};
    struct Cached {
        SDL_Texture* texture = nullptr;
        u64 used = 0; // the menus' picture it was last drawn in
    };
    std::map<u64, Cached> textures_; // by image_key; one not drawn for ten seconds is let go
    std::map<u64, WideWings> wide_wings_; // cached widescreen wing analysis / ambient blur textures
    std::map<std::pair<const gt3r::text::LatinFont*, int>, SDL_Texture*> atlases_;
    std::map<std::string, std::optional<menu::KanjiFont>> kanji_fonts_; // by language
    const menu::KanjiFont* kanji_ = nullptr;                           // the drawn project's
    float ox_ = 0, oy_ = 0, scale_ = 1;
    Affine m_; // the transforms of the widgets being drawn
    gt3r::Vfs* vfs_ = nullptr;
    App* app_ = nullptr;
    bool online_test_ = false; // the online public test: its frames (menu::pictured_frame_parts) and double-byte font
    std::map<std::string, std::unique_ptr<gt3r::Tex1::Image>> mod_pack_images_; // (pack_image: by page and path)
    struct Flash {
        bool tried = false, ok = false;
        menu::FlashMovie movie;
        std::vector<SDL_Texture*> textures;
    };
    std::map<std::string, Flash> flashes_;
    struct Clock {
        std::string path;
        int restarts = 0;
        u64 start = 0;
        float from = 0;
    };
    std::map<const LiveWidget*, Clock> clocks_;
    std::map<std::string, std::unique_ptr<gt3r::Tex1::Image>> disk_images_;
    std::unordered_map<const gt3r::Tex1::Image*, menu::PicturePlace> disk_places_; // of the texture packs' among them
    std::string page_;
};

} // namespace gt4r
