// Every size and offset below comes out of a file we do not control. One unchecked size is an out-of-bounds read on the render thread,
// so nextBox()/readDesc() check everything and this was fuzzed with ASan. Do not "simplify" the checks away, you will regret it.
// Read-only MP4 inspector for the render log: tracks, codec, duration, sample count and whether the AAC track carries its
// AudioSpecificConfig (Android players refuse AAC without it). Only reads moov; never throws; hostile input is tolerated.
#include "mp4_describe.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace mp4 {
namespace {
using Buf = std::vector<uint8_t>;

uint32_t rd32(const Buf& b, size_t p) { return (uint32_t(b[p]) << 24) | (b[p + 1] << 16) | (b[p + 2] << 8) | b[p + 3]; }

struct Box { size_t pos, size; char type[5]; };

// Next child box in [pos, end); false at end or on garbage. 64-bit sizes are not expected inside moov.
bool nextBox(const Buf& b, size_t pos, size_t end, Box& out) {
    if (pos + 8 > end) return false;
    uint32_t sz = rd32(b, pos);
    if (sz < 8 || pos + sz > end) return false;
    out.pos = pos; out.size = sz; std::memcpy(out.type, &b[pos + 4], 4); out.type[4] = 0;
    return true;
}

// MPEG-4 descriptor header: tag, then a 1-4 byte length (7 bits each, high bit = continues).
struct Desc { size_t tagPos, lenPos, lenBytes, payload, len; };
bool readDesc(const Buf& b, size_t pos, size_t end, Desc& d) {
    if (pos + 2 > end) return false;
    d.tagPos = pos; d.lenPos = pos + 1; d.len = 0; d.lenBytes = 0;
    for (int i = 0; i < 4; ++i) {
        if (d.lenPos + d.lenBytes >= end) return false;
        uint8_t c = b[d.lenPos + d.lenBytes++];
        d.len = (d.len << 7) | (c & 0x7f);
        if (!(c & 0x80)) break;
    }
    d.payload = d.lenPos + d.lenBytes;
    return d.payload + d.len <= end;
}
std::string printable(std::string s) { for (char& c : s) if (c < 32 || c > 126) c = '?'; return s; }

bool findChild(const Buf& m, size_t lo, size_t hi, const char* name, Box& out) {
    for (size_t p = lo; nextBox(m, p, hi, out); p += out.size)
        if (!std::memcmp(out.type, name, 4)) return true;
    return false;
}

// Top-level scan (headers only, mdat is skipped) then loads the moov box. Returns "" on success.
std::string loadMoov(std::fstream& f, Buf& m, uint64_t& moovPos, uint64_t& fileSize) {
    f.seekg(0, std::ios::end);
    fileSize = static_cast<uint64_t>(f.tellg());
    uint64_t pos = 0, moovSize = 0; moovPos = 0;
    while (pos + 8 <= fileSize) {
        uint8_t h[16];
        f.seekg(static_cast<std::streamoff>(pos));
        f.read(reinterpret_cast<char*>(h), 8);
        uint64_t sz = (uint64_t(h[0]) << 24) | (h[1] << 16) | (h[2] << 8) | h[3];
        if (sz == 1) { f.read(reinterpret_cast<char*>(h + 8), 8); sz = 0; for (int i = 8; i < 16; ++i) sz = (sz << 8) | h[i]; }
        else if (sz == 0) sz = fileSize - pos;
        if (sz < 8 || pos + sz > fileSize) return "damaged box structure";
        if (!std::memcmp(h + 4, "moov", 4)) { moovPos = pos; moovSize = sz; }
        pos += sz;
    }
    if (!moovSize) return "no moov box";
    if (moovSize > (64u << 20)) return "moov too large";
    m.resize(static_cast<size_t>(moovSize));
    f.clear();
    f.seekg(static_cast<std::streamoff>(moovPos));
    if (!f.read(reinterpret_cast<char*>(m.data()), m.size())) return "cannot read moov";
    return "";
}

} // namespace

std::string describe(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return "  (file does not exist)\n";
    std::fstream f(file, std::ios::in | std::ios::binary);
    if (!f) return "  (cannot open)\n";
    Buf m; uint64_t moovPos = 0, fileSize = 0;
    std::string out = "  size=" + std::to_string(std::filesystem::file_size(file, ec)) + " bytes\n";
    if (auto err = loadMoov(f, m, moovPos, fileSize); !err.empty()) return out + "  unreadable: " + err + "\n";
    out += std::string("  moov at offset ") + std::to_string(moovPos) + (moovPos + m.size() == fileSize ? " (last)" : " (not last)") + "\n";
    int n = 0;
    Box trak{};
    for (size_t p = 8; nextBox(m, p, m.size(), trak); p += trak.size) {
        if (std::memcmp(trak.type, "trak", 4)) continue;
        ++n;
        Box mdia{}, mdhd{}, hdlr{}, minf{}, stbl{}, stsd{}, stsz{};
        std::string kind = "?", fourcc = "?", extra;
        double dur = 0; uint32_t samples = 0;
        if (!findChild(m, trak.pos + 8, trak.pos + trak.size, "mdia", mdia)) { out += "  track " + std::to_string(n) + ": no mdia\n"; continue; }
        size_t mlo = mdia.pos + 8, mhi = mdia.pos + mdia.size;
        if (findChild(m, mlo, mhi, "hdlr", hdlr) && hdlr.size >= 20) {
            std::string h = printable(std::string(reinterpret_cast<const char*>(&m[hdlr.pos + 16]), 4));
            kind = h == "vide" ? "video" : h == "soun" ? "audio" : h;
        }
        if (findChild(m, mlo, mhi, "mdhd", mdhd) && mdhd.size >= 32) {
            bool v1 = m[mdhd.pos + 8] == 1;
            uint32_t ts = rd32(m, mdhd.pos + (v1 ? 28 : 20));
            uint64_t d = v1 ? (uint64_t(rd32(m, mdhd.pos + 32)) << 32) | rd32(m, mdhd.pos + 36) : rd32(m, mdhd.pos + 24);
            if (ts) dur = double(d) / ts;
        }
        if (findChild(m, mlo, mhi, "minf", minf) && findChild(m, minf.pos + 8, minf.pos + minf.size, "stbl", stbl)) {
            size_t slo = stbl.pos + 8, shi = stbl.pos + stbl.size;
            if (findChild(m, slo, shi, "stsz", stsz) && stsz.size >= 20) samples = rd32(m, stsz.pos + 16);
            Box entry{};
            if (findChild(m, slo, shi, "stsd", stsd) && nextBox(m, stsd.pos + 16, stsd.pos + stsd.size, entry)) {
                fourcc = printable(entry.type);
                if (fourcc == "mp4a" && entry.size >= 44) {
                    extra = " " + std::to_string((m[entry.pos + 32] << 8) | m[entry.pos + 33]) + "Hz " +
                            std::to_string((m[entry.pos + 24] << 8) | m[entry.pos + 25]) + "ch";
                    Box esds{};
                    std::string cfg = "MISSING";
                    Desc es{}, dc{}, di{};
                    if (findChild(m, entry.pos + 36, entry.pos + entry.size, "esds", esds) &&
                        readDesc(m, esds.pos + 12, esds.pos + esds.size, es) && es.len >= 3 &&
                        readDesc(m, es.payload + 3, es.payload + es.len, dc) && dc.len > 13 &&
                        readDesc(m, dc.payload + 13, dc.payload + dc.len, di) && m[di.tagPos] == 0x05) {
                        static const char* hex = "0123456789abcdef";
                        cfg.clear();
                        for (size_t i = 0; i < di.len; ++i) { cfg += hex[m[di.payload + i] >> 4]; cfg += hex[m[di.payload + i] & 15]; }
                    }
                    extra += " AudioSpecificConfig=" + cfg;
                }
            }
        }
        char dbuf[32]; std::snprintf(dbuf, sizeof dbuf, "%.3f", dur);
        out += "  track " + std::to_string(n) + ": " + kind + " " + fourcc + extra + " duration=" + dbuf + "s samples=" + std::to_string(samples) + "\n";
    }
    if (!n) out += "  no tracks\n";
    return out;
}
} // namespace mp4
