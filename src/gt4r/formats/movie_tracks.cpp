#include "gt4r/formats/movie_tracks.h"

#include "formats/pss.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace gt4r {

namespace {

constexpr u8 kPadding = 0xBE;

struct TrackFilter {
    gt3r::video::Movie::ReadFn read;
    u64 size = 0;
    bool has_track = false;
    u32 chosen_sub = 0; // full 4-byte private stream 1 sub-header kept (e.g. 0xFFA10000)

    // The packet whose start code is at `pos`: its 4-byte private sub-header (`FF A1 00 <track>`,
    // `FF 90 00 00` DAPX, etc.), from `buf` (holding the file from `buf_pos`) or read past its end.
    // False when it is not an MPEG-2 PES packet with a 4-byte sub-header.
    bool sub_header(u64 pos, const u8* buf, u64 buf_pos, size_t buf_len, u8 (&sub_out)[4]) {
        auto byte_at = [&](u64 at, u8& out) {
            if (at >= size) return false;
            if (at >= buf_pos && at < buf_pos + buf_len) out = buf[at - buf_pos];
            else read(at, &out, 1);
            return true;
        };
        u8 len_hi = 0, len_lo = 0, flags = 0, header_len = 0;
        if (!byte_at(pos + 4, len_hi) || !byte_at(pos + 5, len_lo) || !byte_at(pos + 6, flags) || (flags & 0xC0) != 0x80 ||
            !byte_at(pos + 8, header_len))
            return false;
        const size_t packet_len = size_t(len_hi) << 8 | len_lo; // after the length's two bytes
        if (3 + size_t(header_len) + gt3r::PssDemuxer::kAudioSubHeader > packet_len) return false;
        const u64 sub = pos + 9 + header_len;
        return byte_at(sub, sub_out[0]) && byte_at(sub + 1, sub_out[1]) &&
               byte_at(sub + 2, sub_out[2]) && byte_at(sub + 3, sub_out[3]);
    }

    void filter(u64 offset, u8* buf, size_t len) {
        for (size_t i = 0; i + 4 <= len; ++i) {
            if (buf[i] != 0 || buf[i + 1] != 0 || buf[i + 2] != 1 || buf[i + 3] != gt3r::PssDemuxer::kPrivateStream1) continue;
            u8 sub[4]{};
            if (!sub_header(offset + i, buf, offset, len, sub) || sub[0] != 0xFF) continue;
            // PS2 PSS SPU2 audio tracks use FF A0..AF xx <track> (typically FF A1 00 <track> for ADS).
            // Non-audio / auxiliary private sub-streams such as Tourist Trophy's FF 90 00 00 ("DAPX"
            // Dolby/Surround stream) share sub[0]==0xFF and sub[3]==0x00 and MUST be padded out so
            // their binary payload is never interleaved into the PS-ADPCM stream.
            const bool is_spu_audio = (sub[1] & 0xF0) == 0xA0;
            if (!is_spu_audio) {
                buf[i + 3] = kPadding;
                continue;
            }
            const u32 sub_id = (u32(sub[0]) << 24) | (u32(sub[1]) << 16) | (u32(sub[2]) << 8) | u32(sub[3]);
            if (!has_track) {
                has_track = true;
                chosen_sub = sub_id;
            } else if (sub_id != chosen_sub) {
                buf[i + 3] = kPadding;
            }
        }
    }
};

} // namespace

gt3r::video::Movie::ReadFn first_sound_track_only(gt3r::video::Movie::ReadFn read, u64 size) {
    auto f = std::make_shared<TrackFilter>();
    f->read = std::move(read);
    f->size = size;
    return [f](u64 offset, void* out, size_t len) {
        f->read(offset, out, len);
        f->filter(offset, static_cast<u8*>(out), len);
    };
}

std::unique_ptr<gt3r::video::Movie> open_movie(gt3r::Vfs& vfs, const std::string& path) {
    auto stream = vfs.open_stream(path);
    if (!stream) throw gt3r::FormatError("movie not found: " + path);
    return std::make_unique<gt3r::video::Movie>(first_sound_track_only(std::move(stream->read), stream->size), stream->size);
}

} // namespace gt4r
