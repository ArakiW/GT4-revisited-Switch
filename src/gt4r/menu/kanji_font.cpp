#include "gt4r/menu/kanji_font.h"

#include <algorithm>
#include <cstdlib>

namespace gt4r::menu {

namespace {

BuiltinKanjiFallback& builtin_fallback() {
    static BuiltinKanjiFallback fb;
    return fb;
}

// Standard GT4 CJK KNJI palettes (identical across cn_menu.kf, tw_menu.kf, unicode.kf, big5.kf):
// [0] outlined (light fill + index 15 opaque black outline), [1] plain (white alpha ramp, index 15 transparent).
constexpr std::array<u32, 16> kBuiltinPalettes[2] = {
    {0x00000000u, 0xFF484848u, 0xFF9A9A9Au, 0xFFA1A1A1u, 0xFFA8A8A8u, 0xFFAFAFAFu, 0xFFB6B6B6u, 0xFFBDBDBDu,
     0xFFC4C4C4u, 0xFFCBCBCBu, 0xFFD2D2D2u, 0xFFD9D9D9u, 0xFFE0E0E0u, 0xFFE7E7E7u, 0xFFFFFFFFu, 0xFF000000u},
    {0x00FFFFFFu, 0x97FFFFFFu, 0x9FFFFFFFu, 0xA7FFFFFFu, 0xAFFFFFFFu, 0xB7FFFFFFu, 0xBFFFFFFFu, 0xC7FFFFFFu,
     0xCFFFFFFFu, 0xD7FFFFFFu, 0xDFFFFFFFu, 0xE7FFFFFFu, 0xEFFFFFFFu, 0xF7FFFFFFu, 0xFFFFFFFFu, 0x00FFFFFFu},
};

std::string text_at(ByteSpan d, size_t o) {
    size_t end = o;
    while (end < d.size() && d[end]) ++end;
    return o < d.size() ? std::string(reinterpret_cast<const char*>(d.data()) + o, end - o) : std::string();
}

} // namespace

void set_builtin_kanji_fallback(BuiltinKanjiFallback fallback) {
    builtin_fallback() = std::move(fallback);
}

size_t KanjiFace::total_cells() const {
    size_t n = cells;
    for (const Fallback& fb : fallbacks) n += fb.face ? fb.face->cells : 0;
    return n;
}

int KanjiFace::cell(u32 code) const {
    if (code >= first && code <= last) {
        const u16 c = index[code - first];
        if (c != none && c < cells) return int(c);
    }
    for (const Fallback& fb : fallbacks) {
        if (!fb.face) continue;
        // Only check the fallback face's own native cells (avoid re-triggering builtin fallback per chained face).
        if (code >= fb.face->first && code <= fb.face->last) {
            const u16 c = fb.face->index[code - fb.face->first];
            if (c != fb.face->none && c < fb.face->cells) return fb.cell_base + int(c);
        }
    }
    const BuiltinKanjiFallback& b = builtin_fallback();
    if (b.has_glyph && code <= kBuiltinCodeMask && b.has_glyph(code)) return kBuiltinCellFlag | int(code);
    return -1;
}

u8 KanjiFace::pixel(int cell, int x, int y) const {
    if (cell < 0 || x < 0 || y < 0 || x >= cell_width || y >= cell_height) return 0;
    if (size_t(cell) < cells) {
        const size_t row = size_t(cell_width + 1) / 2;
        const u8 b = (*data)[cells_offset + size_t(cell) * stride + size_t(y) * row + size_t(x) / 2];
        return x & 1 ? b >> 4 : b & 0x0F;
    }
    for (const Fallback& fb : fallbacks) {
        if (!fb.face) continue;
        if (cell >= fb.cell_base && size_t(cell - fb.cell_base) < fb.face->cells) {
            const int fc = cell - fb.cell_base;
            if (fb.face->cell_width == cell_width && fb.face->cell_height == cell_height)
                return fb.face->pixel(fc, x, y);
            const int sx = (x * fb.face->cell_width) / std::max(1, cell_width);
            const int sy = (y * fb.face->cell_height) / std::max(1, cell_height);
            return fb.face->pixel(fc, sx, sy);
        }
    }
    return 0;
}

KanjiFont KanjiFont::parse(ByteSpan d) {
    if (!is_font(d)) throw FormatError("KNJI: wrong magic");
    const u16 faces = rd16(d, 0x10), palettes = rd16(d, 0x12);
    const u32 face_table = rd32(d, 0x14), palette_offset = rd32(d, 0x18);
    if (faces > 16 || face_table > d.size() || d.size() - face_table < size_t(faces) * 4) throw FormatError("KNJI: bad face table");
    if (palettes > 16 || palette_offset > d.size() || d.size() - palette_offset < size_t(palettes) * 64) throw FormatError("KNJI: bad palettes");
    KanjiFont font;
    const auto data = std::make_shared<const Bytes>(d.begin(), d.end());
    // The files with two faces mark a code point without a cell with cell 0 (a blank), the
    // others with 0xFFFF: the header's word at 0x0C tells them apart.
    const bool blank_is_none = rd32(d, 0x0C) != 0;
    for (u16 i = 0; i < faces; ++i) {
        const u32 o = rd32(d, face_table + i * 4);
        if (o > d.size() || d.size() - o < 0x18) throw FormatError("KNJI: a face starts past the end");
        KanjiFace f;
        f.first = rd16(d, o);
        f.last = rd16(d, o + 2);
        f.cells_offset = rd32(d, o + 4);
        f.stride = rd32(d, o + 8);
        f.cell_width = rd16(d, o + 12);
        f.cell_height = rd16(d, o + 14);
        const u32 index = rd32(d, o + 16);
        f.name = text_at(d, rd32(d, o + 20));
        f.none = blank_is_none ? 0 : 0xFFFF;
        f.data = data;
        if (f.last < f.first) throw FormatError("KNJI: a face's codes run backwards");
        const size_t codes = size_t(f.last - f.first) + 1;
        if (index > d.size() || d.size() - index < codes * 2) throw FormatError("KNJI: an index runs past the end");
        const size_t row = size_t(f.cell_width + 1) / 2;
        if (!f.cell_width || !f.cell_height || f.stride < row * size_t(f.cell_height)) throw FormatError("KNJI: bad cell size");
        f.index.resize(codes);
        u16 top = 0;
        bool any = false;
        for (size_t c = 0; c < codes; ++c) {
            f.index[c] = rd16(d, index + c * 2);
            if (f.index[c] != 0xFFFF) {
                top = std::max(top, f.index[c]);
                any = true;
            }
        }
        f.cells = any ? size_t(top) + 1 : 0;
        if (f.cells_offset > d.size() || (d.size() - f.cells_offset) / f.stride < f.cells) throw FormatError("KNJI: the cells run past the end");
        font.faces.push_back(std::move(f));
    }
    for (u16 p = 0; p < palettes; ++p) {
        std::array<u32, 16> colors{};
        for (size_t i = 0; i < 16; ++i) {
            const size_t o = palette_offset + p * 64 + i * 4;
            const u32 alpha = std::min<u32>(u32(d[o + 3]) * 255 / 0x80, 255); // the GS's 0x80 is opaque
            colors[i] = u32(d[o]) | u32(d[o + 1]) << 8 | u32(d[o + 2]) << 16 | alpha << 24;
        }
        font.palettes.push_back(colors);
    }
    return font;
}

void KanjiFont::merge_fallback(const KanjiFont& fallback) {
    for (KanjiFace& dst : faces) {
        const KanjiFace* src = fallback.face_for_height(dst.cell_height);
        if (!src || src->cells == 0) continue;
        auto copy = std::make_shared<KanjiFace>(*src);
        copy->fallbacks.clear();
        dst.fallbacks.push_back({std::move(copy), fallback.palettes, int(dst.total_cells())});
    }
}

const KanjiFace* KanjiFont::face(std::string_view name) const {
    for (const KanjiFace& f : faces)
        if (f.name == name) return &f;
    return nullptr;
}

const KanjiFace* KanjiFont::face_for_height(int height) const {
    const KanjiFace* best = nullptr;
    for (const KanjiFace& f : faces)
        if (!best || std::abs(f.cell_height - height) < std::abs(best->cell_height - height)) best = &f;
    return best;
}

std::vector<std::string> kanji_font_paths(std::string_view language, bool online_test) {
    // Ordered primary + per-glyph fallback fonts:
    // Retail GT4 CN (SCCS-60002) cn_menu.kf holds only 1,942 glyphs and misses 261 characters in rtext/CN.rt2;
    // chaining cn_race.kf, tw_menu.kf, tw_race.kf, unicode.kf and big5.kf (all identical 22x22 Unicode KNJI)
    // eliminates every missing glyph while preserving cn_menu.kf's exact look for primary glyphs.
    if (language == "JP") return {"font/jp_menu.kf", "font/unicode.kf", "font/tw_menu.kf", "font/big5.kf"};
    if (language == "TW") return {"font/tw_menu.kf", "font/tw_race.kf", "font/cn_menu.kf", "font/cn_race.kf", "font/big5.kf", "font/unicode.kf"};
    if (language == "KR") return {"font/kr_menu.kf", "font/hangul.kf", "font/unicode.kf"};
    if (language == "CN") return {"font/cn_menu.kf", "font/cn_race.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/unicode.kf", "font/big5.kf"};
    // Chinese-translated GT4 Spec II (SCUS-97436) puts Simplified Chinese in FR and Traditional Chinese in US;
    // KanjiFont only renders codepoints >= 0x300, so Latin text in retail US/FR discs is unaffected.
    if (language == "FR") {
        if (online_test) return {"font/cn_menu.kf", "font/tw_menu.kf", "font/jp_menu.kf", "font/cn_race.kf", "font/tw_race.kf", "font/unicode.kf", "font/big5.kf"};
        return {"font/cn_menu.kf", "font/tw_menu.kf", "font/cn_race.kf", "font/tw_race.kf", "font/unicode.kf", "font/big5.kf"};
    }
    if (language == "US") {
        if (online_test) return {"font/jp_menu.kf", "font/tw_menu.kf", "font/cn_menu.kf", "font/tw_race.kf", "font/cn_race.kf", "font/big5.kf", "font/unicode.kf"};
        return {"font/tw_menu.kf", "font/cn_menu.kf", "font/tw_race.kf", "font/cn_race.kf", "font/big5.kf", "font/unicode.kf"};
    }
    if (online_test) return {"font/jp_menu.kf"};
    return {};
}

std::string race_kanji_font_path(std::string_view region, bool online_test) {
    if (region == "jp" || region == "kr" || region == "tw" || region == "cn") return "font/" + std::string(region) + "_race.kf";
    if (online_test) return "font/jp_race.kf";
    return {};
}

std::vector<std::string> race_kanji_font_paths(std::string_view region, std::string_view language, bool online_test) {
    if (language == "FR") {
        if (online_test) return {"font/cn_menu.kf", "font/cn_race.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/jp_race.kf", "font/unicode.kf", "font/big5.kf"};
        return {"font/cn_menu.kf", "font/cn_race.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/unicode.kf", "font/big5.kf"};
    }
    if (language == "US") {
        if (online_test) return {"font/tw_menu.kf", "font/tw_race.kf", "font/cn_menu.kf", "font/cn_race.kf", "font/jp_race.kf", "font/big5.kf", "font/unicode.kf"};
        return {"font/tw_menu.kf", "font/tw_race.kf", "font/cn_menu.kf", "font/cn_race.kf", "font/big5.kf", "font/unicode.kf"};
    }
    if (region == "cn" || language == "CN") return {"font/cn_race.kf", "font/cn_menu.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/unicode.kf", "font/big5.kf"};
    if (region == "tw" || language == "TW") return {"font/tw_race.kf", "font/tw_menu.kf", "font/cn_menu.kf", "font/cn_race.kf", "font/big5.kf", "font/unicode.kf"};
    if (region == "jp" || language == "JP") return {"font/jp_race.kf", "font/jp_menu.kf", "font/unicode.kf"};
    if (region == "kr" || language == "KR") return {"font/kr_race.kf", "font/kr_menu.kf", "font/hangul.kf", "font/unicode.kf"};
    if (online_test) return {"font/jp_race.kf", "font/cn_menu.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/cn_race.kf", "font/unicode.kf", "font/big5.kf"};
    return {"font/cn_menu.kf", "font/tw_menu.kf", "font/tw_race.kf", "font/cn_race.kf", "font/unicode.kf", "font/big5.kf"};
}

std::string system_font_path(std::string_view region, bool prologue) {
    if (prologue) return "font/system.fnt";
    if (region == "kr" || region == "tw" || region == "cn") return "font/" + std::string(region) + "_system.fnt";
    return "font/system.fnt";
}

std::vector<u32> cell_rgba(const KanjiFont& font, const KanjiFace& face, int cell, size_t palette) {
    std::vector<u32> out(size_t(face.cell_width) * size_t(face.cell_height), 0);
    if (cell < 0 || face.cell_width <= 0 || face.cell_height <= 0) return out;
    if ((cell & KanjiFace::kBuiltinCellFlag) != 0) {
        const BuiltinKanjiFallback& b = builtin_fallback();
        if (!b.rasterize) return out;
        const std::vector<u8> idx = b.rasterize(u32(cell) & KanjiFace::kBuiltinCodeMask, face.cell_width, face.cell_height);
        if (idx.size() != out.size()) return out;
        const std::array<u32, 16>& colors = kBuiltinPalettes[palette & 1u];
        for (size_t i = 0; i < out.size(); ++i) out[i] = colors[idx[i] & 0x0Fu];
        return out;
    }
    if (size_t(cell) < face.cells) {
        if (palette >= font.palettes.size()) return out;
        const std::array<u32, 16>& colors = font.palettes[palette];
        for (int y = 0; y < face.cell_height; ++y)
            for (int x = 0; x < face.cell_width; ++x) out[size_t(y) * size_t(face.cell_width) + size_t(x)] = colors[face.pixel(cell, x, y)];
        return out;
    }
    for (const KanjiFace::Fallback& fb : face.fallbacks) {
        if (!fb.face) continue;
        if (cell >= fb.cell_base && size_t(cell - fb.cell_base) < fb.face->cells) {
            const std::array<u32, 16>* colors = nullptr;
            if (!fb.palettes.empty()) colors = &fb.palettes[palette % fb.palettes.size()];
            else if (palette < font.palettes.size()) colors = &font.palettes[palette];
            if (!colors) return out;
            for (int y = 0; y < face.cell_height; ++y)
                for (int x = 0; x < face.cell_width; ++x) out[size_t(y) * size_t(face.cell_width) + size_t(x)] = (*colors)[face.pixel(cell, x, y)];
            return out;
        }
    }
    return out;
}

std::optional<std::vector<u8>> letter_coverage(const KanjiFace& face, u32 code) {
    int cell = face.cell(code);
    if (cell < 0 && code == 0xFF65) cell = face.cell(0x30FB);
    if (cell < 0 && code != 0x3000) return std::nullopt;
    std::vector<u8> out(size_t(face.cell_width) * size_t(face.cell_height), 0);
    if (cell >= 0 && (cell & KanjiFace::kBuiltinCellFlag) != 0) {
        const BuiltinKanjiFallback& b = builtin_fallback();
        if (b.rasterize) {
            const std::vector<u8> idx = b.rasterize(u32(cell) & KanjiFace::kBuiltinCodeMask, face.cell_width, face.cell_height);
            for (size_t i = 0; i < out.size() && i < idx.size(); ++i) {
                const u8 v = idx[i] & 0x0Fu;
                out[i] = v < 15 ? u8(v * 255 / 14) : u8(0);
            }
        }
        return out;
    }
    for (size_t i = 0; cell >= 0 && i < out.size(); ++i) {
        const u8 v = face.pixel(cell, int(i % size_t(face.cell_width)), int(i / size_t(face.cell_width)));
        out[i] = v < 15 ? u8(v * 255 / 14) : u8(0);
    }
    return out;
}

std::u32string decode_utf8(std::string_view s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const u8 b = u8(s[i]);
        const int extra = b < 0x80 ? 0 : (b & 0xE0) == 0xC0 ? 1 : (b & 0xF0) == 0xE0 ? 2 : (b & 0xF8) == 0xF0 ? 3 : -1;
        if (extra < 0 || i + size_t(extra) >= s.size() + (extra == 0 ? 1 : 0)) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        char32_t c = extra == 0 ? b : b & (0x3F >> extra);
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            const u8 t = u8(s[i + size_t(k)]);
            if ((t & 0xC0) != 0x80) ok = false;
            c = c << 6 | (t & 0x3F);
        }
        out.push_back(ok ? c : char32_t(0xFFFD));
        i += ok ? size_t(extra) + 1 : 1;
    }
    return out;
}

KanjiPicture draw_text(const KanjiFont& font, const KanjiFace& face, std::string_view utf8, size_t palette, u32 background) {
    const std::u32string text = decode_utf8(utf8);
    // Measure: the widest line, the lines.
    int width = 0, lines = 1, x = 0;
    for (char32_t c : text) {
        if (c == U'\n') {
            ++lines;
            x = 0;
            continue;
        }
        x += face.cell(c) >= 0 ? face.cell_width : face.cell_width / 2;
        width = std::max(width, x);
    }
    KanjiPicture pic;
    pic.width = std::max(width, 1);
    pic.height = lines * face.cell_height;
    pic.rgba.assign(size_t(pic.width) * size_t(pic.height), background);
    static const std::array<u32, 16> kGray = [] {
        std::array<u32, 16> g{};
        for (u32 i = 0; i < 16; ++i) g[i] = (i ? 0xFF000000u : 0u) | (i * 17) * 0x010101u;
        return g;
    }();
    const std::array<u32, 16>& colors = palette < font.palettes.size() ? font.palettes[palette] : kGray;
    int px = 0, py = 0;
    for (char32_t c : text) {
        if (c == U'\n') {
            px = 0;
            py += face.cell_height;
            continue;
        }
        const int cell = face.cell(c);
        if (cell < 0) {
            px += face.cell_width / 2;
            continue;
        }
        const std::vector<u32> rgba = (palette < font.palettes.size() || (cell & KanjiFace::kBuiltinCellFlag) != 0)
                                          ? cell_rgba(font, face, cell, palette)
                                          : std::vector<u32>{};
        for (int y = 0; y < face.cell_height; ++y)
            for (int cx = 0; cx < face.cell_width; ++cx) {
                const u32 color = !rgba.empty() ? rgba[size_t(y) * size_t(face.cell_width) + size_t(cx)] : colors[face.pixel(cell, cx, y)];
                const u32 a = color >> 24;
                if (!a) continue;
                u32& dst = pic.rgba[size_t(py + y) * size_t(pic.width) + size_t(px + cx)];
                u32 out = 0xFF000000;
                for (int ch = 0; ch < 3; ++ch) {
                    const u32 s = color >> (ch * 8) & 0xFF, d0 = dst >> (ch * 8) & 0xFF;
                    out |= ((s * a + d0 * (255 - a)) / 255) << (ch * 8);
                }
                dst = out;
            }
        px += face.cell_width;
    }
    return pic;
}

} // namespace gt4r::menu
