#include "gt4r/disc/disc.h"

#include "base/config.h"
#include "base/file.h"
#include "base/gzip.h"
#include "base/log.h"
#include "base/sha256.h"
#include "disc/chd_image.h"
#include "disc/disc.h"
#include "disc/timed_disc.h"
#include "gt4r/disc/archive_index.h"
#include "gt4r/disc/program_cipher.h"
#include "gt4r/disc/release_layout.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace gt4r {

namespace {

// A boot program that holds the whole game (an ELF whose loaded segments start at 0x100000 and reach past 1 MB), as the
// plain program CORE.GT4 holds (0x0101, its unpacked size, then deflated: 0x104 the segment count, 0x108 the entry,
// from 0x10C each segment's load address, size and bytes). Empty for a boot program that only starts the game.
Bytes whole_program_of(ByteSpan elf) {
    if (elf.size() < 0x34 || rd32(elf, 0) != 0x464C457F) return {};
    const u32 entry = rd32(elf, 0x18), phoff = rd32(elf, 0x1C);
    const u16 count = rd16(elf, 0x2C);
    Bytes raw(0x10C, 0);
    u32 lo = ~0u, hi = 0, segments = 0;
    for (u32 k = 0; k < count; ++k) {
        const size_t at = size_t(phoff) + 32 * k;
        if (at + 32 > elf.size()) return {};
        const u32 type = rd32(elf, at), off = rd32(elf, at + 4), load = rd32(elf, at + 8), size = rd32(elf, at + 16);
        if (type != 1 || size == 0) continue;
        if (size_t(off) + size > elf.size()) return {};
        lo = std::min(lo, load), hi = std::max(hi, load + size), ++segments;
        for (int b = 0; b < 4; ++b) raw.push_back(u8(load >> (8 * b)));
        for (int b = 0; b < 4; ++b) raw.push_back(u8(size >> (8 * b)));
        raw.insert(raw.end(), elf.begin() + off, elf.begin() + off + size);
    }
    if (segments == 0 || lo != 0x100000 || hi - lo < 0x100000) return {};
    for (int b = 0; b < 4; ++b) raw[0x104 + b] = u8(segments >> (8 * b)), raw[0x108 + b] = u8(entry >> (8 * b));
    const Bytes z = gt3r::deflate_zlib(raw, 1); // (a zlib stream: its 2-byte head and 4-byte check around the raw deflate)
    Bytes out{0x01, 0x01};
    for (int b = 0; b < 4; ++b) out.push_back(u8(raw.size() >> (8 * b)));
    out.insert(out.end(), z.begin() + 2, z.end() - 4);
    return out;
}

// Spec II's program module, by the script calls it adds (docs/formats/spec_ii.md).
bool holds_spec_ii(ByteSpan program) {
    static constexpr std::string_view kCall("\0toggleMultiCategoryAI\0", 23);
    static constexpr std::string_view kEarly("\0toggleBonnetCam\0", 17); // (the releases before 1.09 have no toggleMultiCategoryAI)
    const std::string_view text(reinterpret_cast<const char*>(program.data()), program.size());
    return text.find(kCall) != std::string_view::npos || text.find(kEarly) != std::string_view::npos;
}

struct KnownDisc {
    const char* serial;
    const char* version;
    Game game;
    const char* description;
    const char* digest; // DiscInfo::digest of the release's own files
    DiscMod mod = DiscMod::None;
};

// Discs this project has been tested against. Add entries as they are verified.
constexpr KnownDisc kKnownDiscs[] = {
    {"SCUS_973.28", "1.01", Game::GT4, "Gran Turismo 4 (NTSC-U/C)", "878407142121eb90"},
    {"SCUS_973.28", "2.00", Game::GT4, "Gran Turismo 4 (NTSC-U/C)", "fbbcf3700a4a78f2"}, // v1.01's program (docs/FORMATS.md)
    {"SCPS_150.55", "1.01", Game::Prologue, "Gran Turismo 4 Prologue (NTSC-J)", "5f9c96f1934fd29e"},
    {"SCAJ_200.66", "1.00", Game::Prologue, "Gran Turismo 4 Prologue (Asia, Traditional Chinese)", "6e8b6efd49a1aca8"},
    {"SCES_517.19", "1.00", Game::GT4, "Gran Turismo 4 (PAL)", "a8714c908d9e4490"},
    {"SCPS_170.01", "1.05", Game::GT4, "Gran Turismo 4 (NTSC-J)", "27122d15e9ba6dd7"},
    {"SCUS_974.36", "1.00", Game::GT4, "Gran Turismo 4 online public test (NTSC-U/C)", "6d08df955935b97e"}, // docs/FORMATS.md
    {"SCUS_974.36", "1.00", Game::GT4, "Gran Turismo 4 Spec II 1.10", "20cef37740c50897", DiscMod::SpecII}, // docs/formats/spec_ii.md
    {"SCKA_300.01", "1.00", Game::GT4, "Gran Turismo 4 (Korea)", "e399cfcfafd7431d"},
    {"SCCS_600.02", "1.00", Game::GT4, "Gran Turismo 4 (China, Simplified Chinese)", "facdb710614fab34"},
    {"SCAJ_300.07", "1.01", Game::GT4, "Gran Turismo 4 (Asia, Traditional Chinese)", "75a1eb8db010e435"},
    {"SCAJ_201.70", "1.02", Game::TouristTrophy, "Tourist Trophy (Asia, Traditional Chinese)", "2e15328c03546161"},
    {"SCUS_975.02", "1.00", Game::TouristTrophy, "Tourist Trophy (NTSC-U/C)", ""},
    {"SCES_533.72", "1.00", Game::TouristTrophy, "Tourist Trophy (PAL)", ""},
    {"SCPS_151.07", "1.00", Game::TouristTrophy, "Tourist Trophy (NTSC-J)", ""},
    {"SCPS_151.09", "1.00", Game::TouristTrophy, "Tourist Trophy (Asia)", ""},
};

} // namespace

std::string own_games_folder(const DiscInfo& info) { return info.mod == DiscMod::SpecII ? "spec-ii/" : ""; }

const char* game_name(Game g) {
    if (g == Game::TouristTrophy) return "Tourist Trophy";
    return g == Game::Prologue ? "Gran Turismo 4 Prologue" : "Gran Turismo 4";
}

namespace {

// The player's messages for a file that cannot be played: what it is and what to do.
struct DiscMessage : FormatError {
    using FormatError::FormatError;
};
std::string missing_file_message(const std::string& path) {
    return gt3r::disc_image_exists(path) ? "Cannot read " + path + ". Check the file permissions and try again."
                                         : "File not found. Check whether " + path + " was moved or renamed, or reconnect the drive.";
}
const char* const kNotADiscImage = "This file is not a disc image. Choose an .iso or .chd image made from your Gran Turismo 4 disc.";
const char* const kOtherGame = "This is not a Gran Turismo 4 disc image. Choose an image made from your Gran Turismo 4 or Gran Turismo 4 Prologue disc.";
const char* const kGt3Disc = "Open Gran Turismo 3 A-Spec or Gran Turismo Concept in GT3 Revisited. Here, choose a Gran Turismo 4 or Gran Turismo 4 Prologue image.";
const char* const kUnreadable = "Cannot read this Gran Turismo 4 image. It may be damaged. Create a new image from your disc.";

} // namespace

// An image whose files cannot be read because it is cut short says that; a file that is no disc
// image, or another game's, says so in the player's words (the reason itself goes to the log).
std::unique_ptr<Disc> Disc::open(const std::string& path) {
    std::string problem;
    try {
        return open_image(path, problem);
    } catch (const DiscMessage&) {
        throw;
    } catch (const std::exception& e) {
        LOG_WARN("%s: %s", path.c_str(), e.what());
        throw FormatError(problem.empty() ? kUnreadable : problem);
    }
}

namespace {

// Populate DiscInfo region/language/product/verified/description from serial/version/digest/volumes.
void finalize_disc_info(DiscInfo& info, const std::vector<VolumeInfo>& volumes, const std::string& custom_desc) {
    bool is_tt = info.game == Game::TouristTrophy || info.volume_id.find("TOURISTTROPHY") != std::string::npos;
    for (const VolumeInfo& v : volumes)
        if (gt3r::to_lower(v.name) == "tt.vol") is_tt = true;
    info.game = is_tt ? Game::TouristTrophy : (!volumes.empty() && volumes[0].paged ? Game::GT4 : Game::Prologue);
    info.description = std::string("Unverified ") + game_name(info.game) + " disc";
    for (const KnownDisc& k : kKnownDiscs)
        if (info.serial == k.serial && info.version == k.version && info.mod == k.mod) {
            info.game = k.game;
            info.description = k.description;
            info.modified = k.digest[0] != '\0' && info.digest != k.digest;
            info.verified = !info.modified;
        }
    if (info.modified && info.mod == DiscMod::SpecII) info.description = "Gran Turismo 4 Spec II (not 1.10)";
    if (!custom_desc.empty()) info.description = custom_desc;
    if (info.modified) LOG_WARN("Disc %s v%s: files differ from the release's (a modified copy)", info.serial.c_str(), info.version.c_str());
    else if (!info.verified) LOG_WARN("Disc %s v%s has not been verified; continuing", info.serial.c_str(), info.version.c_str());
    info.key = gt3r::short_serial(info.serial);
    if (info.key.empty()) info.key = "disc-" + info.digest.substr(0, 8);
    if (info.mod == DiscMod::SpecII) info.key += "-SPEC-II"; // (its serial is the online public test's)
    const std::string letters = info.serial.size() >= 4 ? info.serial.substr(0, 4) : std::string();
    const bool traditional_chinese = letters == "SCAJ";
    const bool europe = letters == "SCES" || letters == "SLES", japan = letters == "SCPS" || letters == "SLPS" || traditional_chinese;
    const bool korea = letters == "SCKA" || letters == "SLKA", simplified_chinese = letters == "SCCS";
    info.region = europe ? "uk" : traditional_chinese ? "tw" : japan ? "jp" : korea ? "kr" : simplified_chinese ? "cn" : "us";
    info.language = europe ? "GB" : traditional_chinese ? "TW" : japan ? "JP" : korea ? "KR" : simplified_chinese ? "CN" : "US";
    info.product = std::string(europe ? "BE" : japan ? "BI" : korea ? "BK" : simplified_chinese ? "BC" : "BA") +
                   (gt3r::short_serial(info.serial).empty() ? "SCUS-97328" : gt3r::short_serial(info.serial));
}

bool read_pack_str(ByteSpan b, size_t& pos, std::string& out) {
    if (pos + 4 > b.size()) return false;
    const u32 n = rd32(b, pos);
    pos += 4;
    if (pos + n > b.size()) return false;
    out.assign(reinterpret_cast<const char*>(b.data() + pos), n);
    pos += n;
    return true;
}

std::string parent_dir_of(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

} // namespace

std::optional<std::string> Disc::peek_packed_description(const std::string& path) {
    auto f = gt3r::File::open(path);
    if (!f || f->size() < 32) return std::nullopt;
    const size_t n = static_cast<size_t>(std::min<u64>(f->size(), 4096));
    const Bytes buf = f->read_at(0, n);
    if (buf.size() < 16 || std::memcmp(buf.data(), "GT4D", 4) != 0 || rd32(buf, 4) != 1) return std::nullopt;
    size_t pos = 12;
    std::string serial, ver, video, vol_id, digest, desc;
    if (!read_pack_str(buf, pos, serial) || !read_pack_str(buf, pos, ver) || !read_pack_str(buf, pos, video) ||
        !read_pack_str(buf, pos, vol_id) || !read_pack_str(buf, pos, digest) || !read_pack_str(buf, pos, desc))
        return std::nullopt;
    if (!desc.empty()) return desc;
    for (const KnownDisc& k : kKnownDiscs)
        if (serial == k.serial && ver == k.version) return std::string(k.description);
    return serial.empty() ? std::nullopt : std::optional<std::string>(serial);
}

std::unique_ptr<Disc> Disc::open_packed_disc(gt3r::Reader& hdr_file, const std::string& path) {
    if (hdr_file.size() < 16 || hdr_file.size() > (128ull << 20))
        throw DiscMessage(kUnreadable);
    const Bytes buf = hdr_file.read_at(0, static_cast<size_t>(hdr_file.size()));
    if (std::memcmp(buf.data(), "GT4D", 4) != 0 || rd32(buf, 4) != 1)
        throw DiscMessage(kNotADiscImage);

    std::unique_ptr<Disc> disc(new Disc());
    DiscInfo& info = disc->info_;
    size_t pos = 12;
    std::string custom_desc;
    if (!read_pack_str(buf, pos, info.serial) || !read_pack_str(buf, pos, info.version) ||
        !read_pack_str(buf, pos, info.video) || !read_pack_str(buf, pos, info.volume_id) ||
        !read_pack_str(buf, pos, info.digest) || !read_pack_str(buf, pos, custom_desc))
        throw FormatError("GT4D header truncated");

    if (pos + 4 > buf.size()) throw FormatError("GT4D program size missing");
    const u32 prog_sz = rd32(buf, pos);
    pos += 4;
    if (prog_sz == 0 || pos + prog_sz > buf.size()) throw FormatError("GT4D program truncated");
    disc->packed_program_.assign(buf.data() + pos, buf.data() + pos + prog_sz);
    pos += prog_sz;
    if (holds_spec_ii(disc->packed_program_)) {
        info.mod = DiscMod::SpecII;
    } else if (info.serial == "SCUS_974.36" && program_is_plain(disc->packed_program_)) {
        try {
            if (holds_spec_ii(gt3r::CoreImage::decode(disc->packed_program_).program)) info.mod = DiscMod::SpecII;
        } catch (const std::exception&) {
        }
    }

    std::string pool_prefix;
    if (!read_pack_str(buf, pos, pool_prefix) || pool_prefix.empty()) throw FormatError("GT4D pool prefix missing");

    if (pos + 4 > buf.size()) throw FormatError("GT4D volume count missing");
    const u32 vol_count = rd32(buf, pos);
    pos += 4;
    disc->volumes_.reserve(vol_count);
    for (u32 i = 0; i < vol_count; ++i) {
        VolumeInfo v;
        if (!read_pack_str(buf, pos, v.name) || pos + 25 > buf.size()) throw FormatError("GT4D volume table truncated");
        v.offset = gt3r::rd64(buf, pos); pos += 8;
        v.size = gt3r::rd64(buf, pos); pos += 8;
        v.paged = buf[pos++] != 0;
        v.files = rd32(buf, pos); pos += 4;
        v.unused_entries = rd32(buf, pos); pos += 4;
        disc->volumes_.push_back(std::move(v));
    }

    if (pos + 4 > buf.size()) throw FormatError("GT4D file count missing");
    const u32 file_count = rd32(buf, pos);
    pos += 4;
    std::vector<ImageFile> files;
    files.reserve(file_count);
    for (u32 i = 0; i < file_count; ++i) {
        ImageFile f;
        if (!read_pack_str(buf, pos, f.path) || pos + 18 > buf.size()) throw FormatError("GT4D file table truncated");
        f.disc_offset = gt3r::rd64(buf, pos); pos += 8;
        f.size = rd32(buf, pos); pos += 4;
        f.stored_size = rd32(buf, pos); pos += 4;
        f.packed = buf[pos++] != 0;
        f.volume = buf[pos++];
        files.push_back(std::move(f));
    }

    u64 required_pool_end = 0;
    for (const ImageFile& f : files) {
        const u64 f_len = f.packed ? f.stored_size : f.size;
        if (f_len > 0) required_pool_end = std::max(required_pool_end, f.disc_offset + f_len);
    }

    const std::string pool_path = parent_dir_of(path) + pool_prefix;
    auto pool = gt3r::File::open(pool_path);
    if (!pool) throw DiscMessage("Missing repacked asset pool beside " + path + " (" + pool_path + ".00)");
    if (pool->size() < required_pool_end) {
        LOG_WARN("Repacked pool %s is incomplete: have %llu bytes, need %llu bytes",
                 pool_path.c_str(), static_cast<unsigned long long>(pool->size()),
                 static_cast<unsigned long long>(required_pool_end));
#if defined(SDL_PLATFORM_SWITCH) || defined(__SWITCH__)
        if (path.rfind("romfs:/", 0) == 0) {
            throw DiscMessage(
                "Missing Switch DataPack DLC1! Please install 02_GT4R_v0.2.1_DataPack_DLC1.nsp.\n"
                "缺少 Switch 必装数据包 DLC1！请安装 02_GT4R_v0.2.1_DataPack_DLC1.nsp 后重启游戏。");
        }
#endif
        throw DiscMessage("Repacked asset pool is incomplete beside " + path + " (missing shard files).");
    }
    disc->file_ = std::move(pool);

    finalize_disc_info(info, disc->volumes_, custom_desc);

    disc->image_ = std::make_unique<ArchiveImage>(*disc->file_, std::move(files));
    for (size_t i = 0; i < disc->image_->files().size(); ++i) disc->by_path_[disc->image_->files()[i].path] = i;
    disc->volume_ = std::make_unique<gt3r::Volume>(*disc->image_, 0, disc->image_->size(), "The disc's volumes");
    Disc* d = disc.get();
    disc->volume_->set_program_reader([d] { return d->read_program(); });
    disc->volume_->set_identity(info.key, info.serial);
    LOG_INFO("Opened repacked %s (%s, %s v%s, %s, files %s, %zu entries)", path.c_str(), info.description.c_str(),
             info.serial.c_str(), info.version.c_str(), info.video.c_str(), info.digest.c_str(),
             disc->image_->files().size());
    return disc;
}

std::unique_ptr<Disc> Disc::open_image(const std::string& path, std::string& problem) {
    std::unique_ptr<Disc> disc(new Disc());
    auto file = gt3r::File::open(path);
    if (!file) throw DiscMessage(missing_file_message(path));
    if (file->size() >= 16) {
        const Bytes magic = file->read_at(0, 4);
        if (std::memcmp(magic.data(), "GT4D", 4) == 0) return open_packed_disc(*file, path);
    }
    try {
        // By content: a picked file's path often has no extension.
        if (gt3r::ChdImage::is_chd(*file)) disc->file_ = gt3r::ChdImage::open(std::move(file));
        else disc->file_ = std::move(file);
        disc->file_ = std::make_unique<gt3r::TimedDisc>(std::move(disc->file_));
        disc->layers_ = gt3r::iso_layers(*disc->file_); // one file system, or one per layer
    } catch (const std::exception& e) {
        LOG_WARN("%s: %s", path.c_str(), e.what());
        throw DiscMessage(kNotADiscImage);
    }
    gt3r::Reader& image = *disc->file_;

    DiscInfo& info = disc->info_;
    info.volume_id = disc->layers_[0]->volume_id();
    u64 volume_end = 0;
    for (const auto& l : disc->layers_) volume_end = std::max(volume_end, l->base_sector() * gt3r::kSectorSize + l->volume_bytes());
    problem = info.problem = gt3r::incomplete_image(image.size(), volume_end);
    if (!info.problem.empty()) LOG_WARN("%s (%s)", info.problem.c_str(), path.c_str());
    if (auto cnf = disc->find_file("SYSTEM.CNF")) {
        const Bytes b = cnf->first->read(cnf->second);
        const gt3r::IniDocument doc = gt3r::IniDocument::parse(std::string_view(reinterpret_cast<const char*>(b.data()), b.size()));
        std::string boot = doc.get("", "BOOT2").value_or(""); // "cdrom0:\SCUS_973.28;1"
        if (auto bs = boot.find_last_of("\\/:"); bs != std::string::npos) boot = boot.substr(bs + 1);
        if (auto semi = boot.find(';'); semi != std::string::npos) boot.resize(semi);
        info.serial = boot;
        info.version = doc.get("", "VER").value_or("");
        info.video = doc.get("", "VMODE").value_or("");
    }

    // The volumes: every *.VOL in the layers' roots with the volume magic, in layer order.
    auto core = disc->find_file("CORE.TT");
    if (core) info.game = Game::TouristTrophy;
    else core = disc->find_file("CORE.GT4");
    gt3r::Sha256 hash;
    if (core) {
        Bytes b = core->first->read(core->second);
        // Unpacked on a thread meanwhile: it says where the volumes' index is.
        disc->unpack_program(b);
        hash.update(b);
    }
    // (a disc whose boot program holds the whole game, with no CORE.GT4: that program read in its place)
    bool whole_boot = false;
    if (!core && !info.serial.empty())
        if (const auto boot = disc->find_file(info.serial)) {
            const Bytes b = boot->first->read(boot->second);
            if (Bytes whole = whole_program_of(b); !whole.empty()) {
                disc->unpack_program(std::move(whole));
                whole_boot = true, hash.update(b);
                if (holds_spec_ii(b)) info.mod = DiscMod::SpecII;
            }
        }
    const std::optional<u32> index_page = disc->index_page();
    std::vector<ImageFile> files;
    for (gt3r::Iso9660* fs : disc->file_systems())
        for (const gt3r::Iso9660::Entry& e : fs->list("")) {
            const std::string name = gt3r::to_lower(e.name);
            if (e.is_dir || name.size() < 4 || name.compare(name.size() - 4, 4, ".vol") != 0 || e.size < 0x14) continue;
            const u64 base = fs->offset(e);
            const u64 length = std::min<u64>(e.size, image.size() > base ? image.size() - base : 0);
            if (rd32(image.read_at(base, 4), 0) != ArchiveIndex::kMagic) continue;
            VolumeInfo v;
            v.name = e.name, v.offset = base, v.size = length;
            std::vector<ArchiveFile> listed;
            // (a program that reads the front table, over a volume that table fits, has no index to search for)
            const bool front = index_page == 0u && front_table_fits(image, base, length);
            if (auto index = front ? std::nullopt : ArchiveIndex::read_if_present(image, base, length, index_page.value_or(0))) {
                hash.update(image.read_at(base + index->offset, index->size));
                v.paged = true;
                if (front_table_size(image, base, length)) {
                    try {
                        v.unused_entries = read_front_table(image, base, length, false).size();
                    } catch (const FormatError&) { // a table the game never reads need not be whole
                    }
                }
                listed = std::move(index->files);
            } else {
                hash.update(image.read_at(base, front_table_size(image, base, length)));
                listed = read_front_table(image, base, length);
            }
            // Build the lookup as we go. The first volume to list a path owns it.
            disc->by_path_.reserve(files.size() + listed.size());
            for (ArchiveFile& f : listed) {
                if (!disc->by_path_.try_emplace(f.path, files.size()).second) continue;
                files.push_back({std::move(f.path), base + f.offset, f.size, f.stored_size, f.packed, u8(disc->volumes_.size())});
                ++v.files;
            }
            LOG_INFO("%s: %zu files (%s)", v.name.c_str(), v.files, v.paged ? "paged index" : "front table");
            disc->volumes_.push_back(std::move(v));
        }
    if ((!core && !whole_boot) || disc->volumes_.empty()) {
        LOG_WARN("%s: no CORE.GT4 and GT4.VOL (%s)", path.c_str(), info.serial.empty() ? "no SYSTEM.CNF" : info.serial.c_str());
        throw DiscMessage(disc->find_file("CORE.GT3") ? kGt3Disc : kOtherGame);
    }
    {
        const std::array<u8, 32> d = hash.finish();
        static constexpr char kHex[] = "0123456789abcdef";
        for (size_t i = 0; i < 8; ++i) info.digest += kHex[d[i] >> 4], info.digest += kHex[d[i] & 15];
    }

    finalize_disc_info(info, disc->volumes_, {});

    if (const size_t moved = present_retail_paths(files)) {
        LOG_INFO("%zu sound files presented at the retail paths", moved);
        disc->by_path_.clear();
        for (size_t i = 0; i < files.size(); ++i) disc->by_path_.emplace(files[i].path, i);
    }
    disc->image_ = std::make_unique<ArchiveImage>(image, std::move(files));
    disc->volume_ = std::make_unique<gt3r::Volume>(*disc->image_, 0, disc->image_->size(), "The disc's volumes"); // (its name in the engine's log lines and errors)
    Disc* d = disc.get();
    disc->volume_->set_program_reader([d] { return d->read_program(); });
    disc->volume_->set_identity(info.key, info.serial);
    LOG_INFO("Opened %s (%s, %s v%s, %s, files %s)", path.c_str(), info.description.c_str(), info.serial.c_str(),
             info.version.c_str(), info.video.c_str(), info.digest.c_str());
    return disc;
}

const ImageFile* Disc::file(const std::string& path) const {
    const auto it = by_path_.find(path);
    return it == by_path_.end() ? nullptr : &image_->files()[it->second];
}

Bytes Disc::read_program() {
    if (!packed_program_.empty()) {
        if (packed_program_.size() >= 4 && rd32(packed_program_, 0) == 0x464C457F) {
            Bytes whole = whole_program_of(packed_program_);
            if (!whole.empty()) return whole;
        }
        return packed_program_;
    }
    auto core = find_file("CORE.TT");
    if (!core) core = find_file("CORE.GT4");
    if (!core) {
        if (const auto boot = find_file(info_.serial)) {
            Bytes whole = whole_program_of(boot->first->read(boot->second));
            if (!whole.empty()) return whole;
        }
        throw FormatError("CORE.TT / CORE.GT4 missing");
    }
    return open_program(core->first->read(core->second));
}

Bytes Disc::open_program(Bytes bytes) {
    if (program_is_plain(bytes)) return bytes;
    // Enciphered (program_cipher.h): the key is a table of the boot program SYSTEM.CNF names, found once.
    std::lock_guard lock(key_mutex_);
    if (!program_key_) {
        if (const auto boot = find_file(info_.serial))
            program_key_ = find_program_key(boot->first->read(boot->second), bytes);
        if (!program_key_) {
            // Tourist Trophy standard Salsa20 key ("PolyphonyDigital").
            ProgramKey tt_key{};
            static constexpr char kTtKey[16] = {'P','o','l','y','p','h','o','n','y','D','i','g','i','t','a','l'};
            std::memcpy(tt_key.data(), kTtKey, 16);
            try {
                const Bytes plain = decipher_program(bytes, tt_key);
                if (program_is_plain(plain)) program_key_ = tt_key;
            } catch (const std::exception&) {
            }
        }
        if (!program_key_) throw FormatError("CORE is enciphered and no valid key was found");
    }
    return decipher_program(bytes, *program_key_);
}

namespace {

std::shared_ptr<const gt3r::CoreImage> unpack(const Bytes& core) { return std::make_shared<const gt3r::CoreImage>(gt3r::CoreImage::decode(core)); }

} // namespace

void Disc::prepare_program() {
    std::lock_guard lock(program_mutex_);
    if (program_.valid()) return;
    try {
        program_ = std::async(std::launch::async, [core = read_program()] { return unpack(core); }).share();
    } catch (const std::exception&) {
        // (no program, or no thread: program_image() says so, or does it)
    }
}

void Disc::unpack_program(Bytes core) {
    std::lock_guard lock(program_mutex_);
    try {
        program_ = std::async(std::launch::async, [core = open_program(std::move(core))] { return unpack(core); }).share();
    } catch (const std::exception&) { // (as in prepare_program)
    }
}

std::optional<u32> Disc::index_page() {
    try {
        if (program_.valid()) return program_index_page(program_.get()->program, gt3r::short_serial(info_.serial));
    } catch (const std::exception&) { // a damaged program: the volumes are searched
    }
    return std::nullopt;
}

std::shared_ptr<const gt3r::CoreImage> Disc::program_image() {
    std::shared_future<std::shared_ptr<const gt3r::CoreImage>> work;
    {
        std::lock_guard lock(program_mutex_);
        if (!program_.valid()) program_ = std::async(std::launch::deferred, [core = read_program()] { return unpack(core); }).share();
        work = program_;
    }
    return work.get();
}

std::vector<gt3r::Iso9660*> Disc::file_systems() const {
    std::vector<gt3r::Iso9660*> v;
    for (const auto& l : layers_) v.push_back(l.get());
    return v;
}

std::optional<std::pair<gt3r::Iso9660*, gt3r::Iso9660::Entry>> Disc::find_file(const std::string& path) const {
    for (gt3r::Iso9660* fs : file_systems())
        if (auto e = fs->find(path)) return std::make_pair(fs, *e);
    return std::nullopt;
}

} // namespace gt4r
