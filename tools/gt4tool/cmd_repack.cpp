// gt4tool repack-discs / pack-texmod: unpacks PS2 GT4 / Prologue / Spec II ISOs, deduplicates
// identical stored volume entries across all discs by SHA-256 into <1.9 GB pool shards (`pool.00`,
// `pool.01`, ...), and writes per-disc `.gt4d` manifests + single-file `.gt4tpk` texture mod packs
// for all-in-one Switch RomFS packaging.

#include "base/file.h"
#include "base/log.h"
#include "base/sha256.h"
#include "formats/pcsx2_textures.h"
#include "gt4r/disc/disc.h"

#include <SDL3/SDL_iostream.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace gt4r::tool {

namespace {

constexpr u64 kMaxShardBytes = 1900000000ull; // ~1.77 GiB per shard (safe < 2 GiB signed 32-bit)

void put16(Bytes& b, u16 v) {
    b.push_back(u8(v));
    b.push_back(u8(v >> 8));
}
void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(u8(v >> (8 * i)));
}
void put64(Bytes& b, u64 v) {
    for (int i = 0; i < 8; ++i) b.push_back(u8(v >> (8 * i)));
}
void put_str(Bytes& b, const std::string& s) {
    put32(b, u32(s.size()));
    b.insert(b.end(), reinterpret_cast<const u8*>(s.data()), reinterpret_cast<const u8*>(s.data()) + s.size());
}

struct HashKey {
    u8 packed = 0;
    u32 stored_size = 0;
    std::array<u8, 32> sha{};
    bool operator==(const HashKey& o) const {
        return packed == o.packed && stored_size == o.stored_size && sha == o.sha;
    }
};

struct HashKeyHasher {
    size_t operator()(const HashKey& k) const noexcept {
        u64 h = 0;
        std::memcpy(&h, k.sha.data(), sizeof(h));
        return static_cast<size_t>(h ^ (u64(k.stored_size) << 1) ^ k.packed);
    }
};

class ShardWriter {
public:
    explicit ShardWriter(std::string dir, std::string prefix) : dir_(std::move(dir)), prefix_(std::move(prefix)) {
        if (!dir_.empty() && dir_.back() != '/' && dir_.back() != '\\') dir_ += '/';
    }
    ~ShardWriter() { close_current(); }

    u64 append(ByteSpan data) {
        if (data.empty()) return total_written_;
        // Align to 16 bytes inside the current shard; roll over before writing if it wouldn't fit.
        const u64 pad = (16 - (shard_pos_ & 15)) & 15;
        if (!io_ || shard_pos_ + pad + data.size() > kMaxShardBytes) {
            open_next_shard();
        } else if (pad) {
            u8 zeros[16]{};
            write_all(zeros, size_t(pad));
        }
        const u64 off = shard_base_ + shard_pos_;
        write_all(data.data(), data.size());
        return off;
    }

    int shard_count() const { return shard_index_ + 1; }
    u64 total_bytes() const { return total_written_; }

    bool finish() {
        if (!io_) {
            // Ensure at least one non-empty shard exists.
            open_next_shard();
            u8 zero[16]{};
            write_all(zero, sizeof(zero));
        }
        close_current();
        return ok_;
    }

private:
    void open_next_shard() {
        close_current();
        ++shard_index_;
        shard_base_ = total_written_;
        shard_pos_ = 0;
        char suf[16];
        std::snprintf(suf, sizeof suf, ".%02d", shard_index_);
        const std::string p = dir_ + prefix_ + suf;
        io_ = SDL_IOFromFile(p.c_str(), "wb");
        if (!io_) {
            std::fprintf(stderr, "error: cannot create shard %s\n", p.c_str());
            ok_ = false;
        }
    }

    void close_current() {
        if (io_) {
            SDL_CloseIO(io_);
            io_ = nullptr;
        }
    }

    void write_all(const void* ptr, size_t len) {
        if (!io_ || !ok_) return;
        const auto* p = static_cast<const u8*>(ptr);
        size_t done = 0;
        while (done < len) {
            const size_t n = SDL_WriteIO(io_, p + done, len - done);
            if (n == 0) {
                std::fprintf(stderr, "error: write failed on shard %d\n", shard_index_);
                ok_ = false;
                return;
            }
            done += n;
        }
        shard_pos_ += len;
        total_written_ += len;
    }

    std::string dir_, prefix_;
    SDL_IOStream* io_ = nullptr;
    int shard_index_ = -1;
    u64 shard_base_ = 0;
    u64 shard_pos_ = 0;
    u64 total_written_ = 0;
    bool ok_ = true;
};

int cmd_repack_discs(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::fprintf(stderr, "usage: gt4tool repack-discs <out_dir> <out_name>=<iso_path>[|<description>] ...\n");
        return 2;
    }
    const std::string out_dir = args[0];
    std::error_code ec;
    fs::create_directories(out_dir, ec);

    ShardWriter pool(out_dir, "pool");
    std::unordered_map<HashKey, u64, HashKeyHasher> dedup;
    u64 total_logical_stored = 0;
    u64 total_unique_bytes = 0;
    size_t total_files = 0;
    size_t dedup_hits = 0;

    for (size_t si = 1; si < args.size(); ++si) {
        const std::string& spec = args[si];
        const size_t eq = spec.find('=');
        if (eq == std::string::npos || eq == 0 || eq + 1 >= spec.size()) {
            std::fprintf(stderr, "error: invalid disc spec '%s' (expected name=path[|desc])\n", spec.c_str());
            return 2;
        }
        const std::string out_name = spec.substr(0, eq);
        std::string rest = spec.substr(eq + 1);
        std::string custom_desc;
        if (const size_t bar = rest.find('|'); bar != std::string::npos) {
            custom_desc = rest.substr(bar + 1);
            rest.resize(bar);
        }

        std::printf("Opening %s -> %s.gt4d ...\n", rest.c_str(), out_name.c_str());
        std::fflush(stdout);
        std::unique_ptr<Disc> disc = Disc::open(rest);
        const DiscInfo& info = disc->info();
        const Bytes prog = disc->read_program();
        const auto& src_files = disc->files();

        std::vector<ImageFile> out_files;
        out_files.reserve(src_files.size());
        u64 disc_stored = 0, disc_new = 0;
        size_t disc_dedup = 0;

        for (size_t fi = 0; fi < src_files.size(); ++fi) {
            const ImageFile& f = src_files[fi];
            Bytes stored;
            if (f.stored_size > 0) stored = disc->read_stored(f);

            gt3r::Sha256 h;
            h.update(stored);
            HashKey key{u8(f.packed ? 1 : 0), f.stored_size, h.finish()};

            u64 pool_off = 0;
            if (f.stored_size > 0) {
                auto it = dedup.find(key);
                if (it != dedup.end()) {
                    pool_off = it->second;
                    ++disc_dedup;
                    ++dedup_hits;
                } else {
                    pool_off = pool.append(stored);
                    dedup.emplace(key, pool_off);
                    disc_new += f.stored_size;
                    total_unique_bytes += f.stored_size;
                }
            }
            disc_stored += f.stored_size;
            total_logical_stored += f.stored_size;
            ++total_files;

            ImageFile of = f;
            of.disc_offset = pool_off;
            out_files.push_back(std::move(of));

            if ((fi + 1) % 5000 == 0) {
                std::printf("  %s: %zu / %zu files processed (unique %.1f MB, dedup %zu)\n", out_name.c_str(),
                            fi + 1, src_files.size(), double(disc_new) / 1e6, disc_dedup);
                std::fflush(stdout);
            }
        }

        Bytes manifest;
        manifest.reserve(prog.size() + out_files.size() * 64 + 4096);
        manifest.insert(manifest.end(), {'G', 'T', '4', 'D'});
        put32(manifest, 1); // version
        put32(manifest, 0); // flags
        put_str(manifest, info.serial);
        put_str(manifest, info.version);
        put_str(manifest, info.video);
        put_str(manifest, info.volume_id);
        put_str(manifest, info.digest);
        put_str(manifest, custom_desc.empty() ? info.description : custom_desc);
        put32(manifest, u32(prog.size()));
        manifest.insert(manifest.end(), prog.begin(), prog.end());
        put_str(manifest, "pool");
        put32(manifest, u32(disc->volumes().size()));
        for (const VolumeInfo& v : disc->volumes()) {
            put_str(manifest, v.name);
            put64(manifest, v.offset);
            put64(manifest, v.size);
            manifest.push_back(v.paged ? 1 : 0);
            put32(manifest, u32(v.files));
            put32(manifest, u32(v.unused_entries));
        }
        put32(manifest, u32(out_files.size()));
        for (const ImageFile& f : out_files) {
            put_str(manifest, f.path);
            put64(manifest, f.disc_offset);
            put32(manifest, f.size);
            put32(manifest, f.stored_size);
            manifest.push_back(f.packed ? 1 : 0);
            manifest.push_back(f.volume);
        }

        std::string mpath = out_dir;
        if (!mpath.empty() && mpath.back() != '/' && mpath.back() != '\\') mpath += '/';
        mpath += out_name + ".gt4d";
        if (!gt3r::write_host_file(mpath, manifest)) {
            std::fprintf(stderr, "error: failed to write %s\n", mpath.c_str());
            return 1;
        }
        std::printf("  DONE %s.gt4d: %zu files, %.2f GB stored -> %.2f GB new in pool (%zu dedup hits, manifest %.2f MB)\n",
                    out_name.c_str(), out_files.size(), double(disc_stored) / 1e9, double(disc_new) / 1e9,
                    disc_dedup, double(manifest.size()) / 1e6);
        std::fflush(stdout);
    }

    if (!pool.finish()) return 1;
    std::printf("\n=== REPACK COMPLETE ===\n");
    std::printf("  Total files across discs : %zu (%zu deduplicated hits)\n", total_files, dedup_hits);
    std::printf("  Total stored bytes       : %.2f GB\n", double(total_logical_stored) / 1e9);
    std::printf("  Deduplicated unique data : %.2f GB (saved %.2f GB!)\n",
                double(total_unique_bytes) / 1e9, double(total_logical_stored - total_unique_bytes) / 1e9);
    std::printf("  Pool shards written      : %d shards, %.2f GB total\n", pool.shard_count(), double(pool.total_bytes()) / 1e9);
    return 0;
}

int cmd_pack_texmod(const std::vector<std::string>& args) {
    if (args.size() != 2) {
        std::fprintf(stderr, "usage: gt4tool pack-texmod <src_mod_dir> <dst_mod_dir>\n");
        return 2;
    }
    const std::string src_dir = args[0], dst_dir = args[1];
    std::error_code ec;
    fs::create_directories(dst_dir, ec);

    // Copy mod.ini if present.
    const std::string ini_src = src_dir + "/mod.ini";
    if (auto ini = gt3r::read_host_file(ini_src)) {
        if (!gt3r::write_host_file(dst_dir + "/mod.ini", *ini)) {
            std::fprintf(stderr, "error: failed to write %s/mod.ini\n", dst_dir.c_str());
            return 1;
        }
    }

    std::printf("Scanning PCSX2 replacements in %s/replacements ...\n", src_dir.c_str());
    std::fflush(stdout);
    const auto pics = gt3r::texture_pack::pcsx2_pictures_in(src_dir + "/replacements");
    if (pics.empty()) {
        std::fprintf(stderr, "error: no PNG pictures found in %s/replacements\n", src_dir.c_str());
        return 1;
    }

    // First pass: measure file sizes & compute index table size.
    struct Entry {
        std::string name, path;
        u64 offset = 0;
        u32 size = 0;
    };
    std::vector<Entry> entries;
    entries.reserve(pics.size());
    size_t idx_bytes = 0;
    for (const auto& [name, path] : pics) {
        if (name.size() > 0xFFFF) continue;
        std::error_code sec;
        const u64 fsz = fs::file_size(fs::path(path), sec);
        if (sec || fsz == 0 || fsz > 0xFFFFFFFFull) continue;
        entries.push_back({name, path, 0, u32(fsz)});
        idx_bytes += 2 + name.size() + 8 + 4;
    }

    // Data starts right after 16-byte header + idx_bytes, 16-byte aligned.
    u64 cur = (16ull + idx_bytes + 15ull) & ~15ull;
    const u64 data_start = cur;
    for (Entry& e : entries) {
        e.offset = cur;
        cur = (cur + e.size + 15ull) & ~15ull;
    }

    Bytes header_and_idx;
    header_and_idx.reserve(size_t(data_start));
    header_and_idx.insert(header_and_idx.end(), {'G', 'T', '4', 'T'});
    put32(header_and_idx, 1);
    put32(header_and_idx, u32(entries.size()));
    put32(header_and_idx, u32(idx_bytes));
    for (const Entry& e : entries) {
        put16(header_and_idx, u16(e.name.size()));
        header_and_idx.insert(header_and_idx.end(), e.name.begin(), e.name.end());
        put64(header_and_idx, e.offset);
        put32(header_and_idx, e.size);
    }
    while (header_and_idx.size() < data_start) header_and_idx.push_back(0);

    const std::string out_path = dst_dir + "/replacements.gt4tpk";
    SDL_IOStream* out = SDL_IOFromFile(out_path.c_str(), "wb");
    if (!out) {
        std::fprintf(stderr, "error: cannot create %s\n", out_path.c_str());
        return 1;
    }
    auto write_all = [&](const void* ptr, size_t len) -> bool {
        const auto* p = static_cast<const u8*>(ptr);
        size_t done = 0;
        while (done < len) {
            const size_t n = SDL_WriteIO(out, p + done, len - done);
            if (n == 0) return false;
            done += n;
        }
        return true;
    };
    if (!write_all(header_and_idx.data(), header_and_idx.size())) {
        SDL_CloseIO(out);
        std::fprintf(stderr, "error: write failed on header\n");
        return 1;
    }

    u8 pad[16]{};
    u64 written = data_start;
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& e = entries[i];
        const auto bytes = gt3r::read_host_file(e.path);
        if (!bytes || bytes->size() != e.size) {
            SDL_CloseIO(out);
            std::fprintf(stderr, "error: failed to read %s\n", e.path.c_str());
            return 1;
        }
        if (!write_all(bytes->data(), bytes->size())) {
            SDL_CloseIO(out);
            std::fprintf(stderr, "error: write failed at entry %zu\n", i);
            return 1;
        }
        written += e.size;
        const size_t rem = size_t((16 - (written & 15)) & 15);
        if (rem) {
            if (!write_all(pad, rem)) {
                SDL_CloseIO(out);
                return 1;
            }
            written += rem;
        }
        if ((i + 1) % 3000 == 0) {
            std::printf("  packed %zu / %zu PNGs (%.1f MB)\n", i + 1, entries.size(), double(written) / 1e6);
            std::fflush(stdout);
        }
    }
    SDL_CloseIO(out);
    std::printf("DONE %s: %zu PNGs packed into %.2f MB (index %.2f MB)\n", out_path.c_str(), entries.size(),
                double(written) / 1e6, double(idx_bytes) / 1e6);
    return 0;
}

} // namespace

int repack_main(int argc, char** argv) {
    if (argc < 2) return -1;
    if (std::strcmp(argv[1], "repack-discs") == 0) {
        try {
            gt3r::log_set_level(gt3r::LogLevel::Warn);
            return cmd_repack_discs(std::vector<std::string>(argv + 2, argv + argc));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "error: %s\n", e.what());
            return 1;
        }
    }
    if (std::strcmp(argv[1], "pack-texmod") == 0) {
        try {
            gt3r::log_set_level(gt3r::LogLevel::Warn);
            return cmd_pack_texmod(std::vector<std::string>(argv + 2, argv + argc));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "error: %s\n", e.what());
            return 1;
        }
    }
    return -1;
}

} // namespace gt4r::tool
