/* Dynamic music: Wwise Vorbis -> Ogg Vorbis. A C++ port of the parts of
   vgmstream's vorbis_custom_utils_wwise.c (itself converted from hcs's
   ww2ogg) that DOOM Eternal's media need: fmt-extradata layout (Wwise >= v56,
   extra size 0x30), 2-byte packet headers, "modified" packets (no packet type
   and window flags) and external codebooks (aoTuV 6.03 or standard list).
   The rebuilt packets are wrapped into Ogg pages with correct granule
   positions so stb_vorbis can decode and seek them. */
#include "dm_decode.h"
#include "dm_util.h"
#include <cstring>

namespace dm {
namespace {
#include "dm_codebooks_wwise.h"

struct BitReader {
    const uint8_t *b;
    size_t nbits, pos = 0;
    BitReader(const uint8_t *d, size_t bytes) : b(d), nbits(bytes * 8) {}
    uint32_t get(int bits) {
        if (bits == 0) return 0;
        if (pos + (size_t)bits > nbits) throw ParseError("vorbis setup read past end");
        uint32_t v = 0;
        for (int i = 0; i < bits;) {
            size_t byte = pos >> 3;
            int shift = (int)(pos & 7);
            int take = 8 - shift;
            if (take > bits - i) take = bits - i;
            uint32_t chunk = (b[byte] >> shift) & ((1u << take) - 1);
            v |= chunk << i;
            i += take;
            pos += (size_t)take;
        }
        return v;
    }
};

struct BitWriter {
    std::vector<uint8_t> buf;
    uint64_t acc = 0;
    int accBits = 0;
    void put(uint32_t v, int bits) {
        if (bits == 0) return;
        if (bits < 32) v &= (1u << bits) - 1;
        acc |= (uint64_t)v << accBits;
        accBits += bits;
        while (accBits >= 8) { buf.push_back((uint8_t)acc); acc >>= 8; accBits -= 8; }
    }
    void pad() { if (accBits) { buf.push_back((uint8_t)acc); acc = 0; accBits = 0; } }
};

int ilog(unsigned v) { int r = 0; while (v) { ++r; v >>= 1; } return r; }

unsigned quantvals(unsigned entries, unsigned dims) {
    int bits = ilog(entries);
    int vals = (int)(entries >> ((bits - 1) * (dims - 1) / dims));
    for (int guard = 0; guard < 100000; ++guard) {
        unsigned long acc = 1, acc1 = 1;
        for (unsigned i = 0; i < dims; ++i) { acc *= (unsigned long)vals; acc1 *= (unsigned long)(vals + 1); }
        if (acc <= entries && acc1 > entries) return (unsigned)vals;
        if (acc > entries) vals--; else vals++;
    }
    throw ParseError("quantvals");
}

/* Rebuilds a Wwise "simplified" codebook into a Vorbis codebook. */
void rebuildCodebook(BitWriter &ow, BitReader &iw, size_t cbSize) {
    ow.put(0x564342, 24);
    uint32_t dims = iw.get(4);
    ow.put(dims, 16);
    uint32_t entries = iw.get(14);
    ow.put(entries, 24);
    uint32_t ordered = iw.get(1);
    ow.put(ordered, 1);
    if (ordered) {
        ow.put(iw.get(5), 5);
        uint32_t cur = 0;
        while (cur < entries) {
            int nb = ilog(entries - cur);
            uint32_t number = iw.get(nb);
            ow.put(number, nb);
            cur += number;
        }
        if (cur > entries) throw ParseError("codebook entries");
    } else {
        uint32_t cwll = iw.get(3);
        uint32_t sparse = iw.get(1);
        ow.put(sparse, 1);
        if (cwll == 0 || cwll > 5) throw ParseError("codeword length");
        for (uint32_t i = 0; i < entries; ++i) {
            bool present = true;
            if (sparse) { uint32_t p = iw.get(1); ow.put(p, 1); present = p != 0; }
            if (present) ow.put(iw.get((int)cwll), 5);
        }
    }
    uint32_t lookup = iw.get(1);
    ow.put(lookup, 4);
    if (lookup == 1) {
        ow.put(iw.get(32), 32);
        ow.put(iw.get(32), 32);
        uint32_t valueLength = iw.get(4);
        ow.put(valueLength, 4);
        ow.put(iw.get(1), 1);
        if (dims == 0) throw ParseError("codebook dims");
        unsigned q = quantvals(entries, dims);
        for (unsigned i = 0; i < q; ++i) ow.put(iw.get((int)valueLength + 1), (int)valueLength + 1);
    } else if (lookup != 0) {
        throw ParseError("lookup type");
    }
    if (cbSize && iw.pos / 8 + 1 != cbSize) throw ParseError("codebook size mismatch");
}

struct SetupResult {
    std::vector<uint8_t> packet;
    int modeBits = 0;
    uint8_t blockflag[65] = {};
    int modeCount = 0;
};

void rebuildSetup(const uint8_t *in, size_t inSize, int channels, bool aotuv, SetupResult &res) {
    BitReader iw(in, inSize);
    BitWriter ow;
    ow.put(5, 8);
    for (const char *c = "vorbis"; *c; ++c) ow.put((uint8_t)*c, 8);
    uint32_t cbCountLess1 = iw.get(8);
    ow.put(cbCountLess1, 8);
    uint32_t cbCount = cbCountLess1 + 1;
    const vcb_info_t *list = aotuv ? vcb_list_aotuv603 : vcb_list_standard;
    int listCount = aotuv ? vcb_list_count_aotuv603 : vcb_list_count_standard;
    for (uint32_t i = 0; i < cbCount; ++i) {
        uint32_t id = iw.get(10);
        const vcb_info_t *cb = nullptr;
        for (int k = 0; k < listCount; ++k) if (list[k].id == id) { cb = &list[k]; break; }
        if (!cb) throw ParseError("codebook id not found");
        BitReader cr(cb->codebooks, cb->size);
        rebuildCodebook(ow, cr, cb->size);
    }
    ow.put(0, 6);
    ow.put(0, 16);
    /* floors */
    uint32_t floorCount = iw.get(6) + 1;
    ow.put(floorCount - 1, 6);
    for (uint32_t i = 0; i < floorCount; ++i) {
        ow.put(1, 16);
        uint32_t partitions = iw.get(5);
        ow.put(partitions, 5);
        uint32_t classList[32] = {};
        uint32_t maxClass = 0;
        for (uint32_t j = 0; j < partitions; ++j) {
            uint32_t c = iw.get(4);
            ow.put(c, 4);
            classList[j] = c;
            if (c > maxClass) maxClass = c;
        }
        uint32_t dims[17] = {};
        for (uint32_t j = 0; j <= maxClass; ++j) {
            uint32_t d = iw.get(3);
            ow.put(d, 3);
            dims[j] = d + 1;
            uint32_t sub = iw.get(2);
            ow.put(sub, 2);
            if (sub) {
                uint32_t master = iw.get(8);
                ow.put(master, 8);
                if (master >= cbCount) throw ParseError("floor masterbook");
            }
            for (uint32_t k = 0; k < (1u << sub); ++k) {
                uint32_t b = iw.get(8);
                ow.put(b, 8);
                int book = (int)b - 1;
                if (book >= 0 && (uint32_t)book >= cbCount) throw ParseError("floor subclass book");
            }
        }
        ow.put(iw.get(2), 2);
        uint32_t rangebits = iw.get(4);
        ow.put(rangebits, 4);
        for (uint32_t j = 0; j < partitions; ++j)
            for (uint32_t k = 0; k < dims[classList[j]]; ++k) ow.put(iw.get((int)rangebits), (int)rangebits);
    }
    /* residues */
    uint32_t residueCount = iw.get(6) + 1;
    ow.put(residueCount - 1, 6);
    for (uint32_t i = 0; i < residueCount; ++i) {
        uint32_t type = iw.get(2);
        ow.put(type, 16);
        if (type > 2) throw ParseError("residue type");
        ow.put(iw.get(24), 24);
        ow.put(iw.get(24), 24);
        ow.put(iw.get(24), 24);
        uint32_t classifications = iw.get(6) + 1;
        ow.put(classifications - 1, 6);
        uint32_t classbook = iw.get(8);
        ow.put(classbook, 8);
        if (classbook >= cbCount) throw ParseError("residue classbook");
        uint32_t cascade[65] = {};
        for (uint32_t j = 0; j < classifications; ++j) {
            uint32_t high = 0;
            uint32_t low = iw.get(3);
            ow.put(low, 3);
            uint32_t flag = iw.get(1);
            ow.put(flag, 1);
            if (flag) { high = iw.get(5); ow.put(high, 5); }
            cascade[j] = high * 8 + low;
        }
        for (uint32_t j = 0; j < classifications; ++j)
            for (int k = 0; k < 8; ++k)
                if (cascade[j] & (1u << k)) {
                    uint32_t book = iw.get(8);
                    ow.put(book, 8);
                    if (book >= cbCount) throw ParseError("residue book");
                }
    }
    /* mappings */
    uint32_t mappingCount = iw.get(6) + 1;
    ow.put(mappingCount - 1, 6);
    for (uint32_t i = 0; i < mappingCount; ++i) {
        ow.put(0, 16);
        uint32_t submapsFlag = iw.get(1);
        ow.put(submapsFlag, 1);
        uint32_t submaps = 1;
        if (submapsFlag) { uint32_t s = iw.get(4); ow.put(s, 4); submaps = s + 1; }
        uint32_t square = iw.get(1);
        ow.put(square, 1);
        if (square) {
            uint32_t steps = iw.get(8) + 1;
            ow.put(steps - 1, 8);
            int bits = ilog((unsigned)channels - 1);
            for (uint32_t j = 0; j < steps; ++j) {
                uint32_t mag = iw.get(bits), ang = iw.get(bits);
                ow.put(mag, bits);
                ow.put(ang, bits);
                if (ang == mag || mag >= (uint32_t)channels || ang >= (uint32_t)channels) throw ParseError("coupling");
            }
        }
        uint32_t reserved = iw.get(2);
        ow.put(reserved, 2);
        if (reserved) throw ParseError("mapping reserved");
        if (submaps > 1)
            for (int j = 0; j < channels; ++j) {
                uint32_t mux = iw.get(4);
                ow.put(mux, 4);
                if (mux >= submaps) throw ParseError("mapping mux");
            }
        for (uint32_t j = 0; j < submaps; ++j) {
            ow.put(iw.get(8), 8);
            uint32_t floorNo = iw.get(8);
            ow.put(floorNo, 8);
            if (floorNo >= floorCount) throw ParseError("floor mapping");
            uint32_t resNo = iw.get(8);
            ow.put(resNo, 8);
            if (resNo >= residueCount) throw ParseError("residue mapping");
        }
    }
    /* modes */
    uint32_t modeCount = iw.get(6) + 1;
    ow.put(modeCount - 1, 6);
    res.modeCount = (int)modeCount;
    res.modeBits = ilog(modeCount - 1);
    for (uint32_t i = 0; i < modeCount; ++i) {
        uint32_t flag = iw.get(1);
        ow.put(flag, 1);
        res.blockflag[i] = flag != 0;
        ow.put(0, 16);
        ow.put(0, 16);
        uint32_t mapping = iw.get(8);
        ow.put(mapping, 8);
        if (mapping >= mappingCount) throw ParseError("mode mapping");
    }
    ow.put(1, 1);
    ow.pad();
    res.packet = std::move(ow.buf);
}

/* ---- Ogg pages ---- */
uint32_t crcTable[256];
void initCrc() {
    static bool done = false;
    if (done) return;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t r = i << 24;
        for (int k = 0; k < 8; ++k) r = (r & 0x80000000u) ? (r << 1) ^ 0x04c11db7u : (r << 1);
        crcTable[i] = r;
    }
    done = true;
}

struct OggWriter {
    std::vector<uint8_t> &out;
    uint32_t serial = 0x0D00D00Du, seq = 0;
    explicit OggWriter(std::vector<uint8_t> &o) : out(o) {}
    /* One packet, split over as many pages as needed; `granule` is set on the page where it ends. */
    void packet(const uint8_t *p, size_t n, int64_t granule, bool bos, bool eos) {
        size_t segsTotal = n / 255 + 1;
        size_t segDone = 0, byteDone = 0;
        bool first = true;
        while (segDone < segsTotal) {
            size_t segs = segsTotal - segDone;
            if (segs > 255) segs = 255;
            bool ends = segDone + segs == segsTotal;
            size_t start = out.size();
            uint8_t flags = 0;
            if (!first) flags |= 0x01;
            if (bos && first) flags |= 0x02;
            if (eos && ends) flags |= 0x04;
            int64_t g = ends ? granule : -1;
            uint8_t hdr[27] = {'O', 'g', 'g', 'S', 0, flags};
            for (int i = 0; i < 8; ++i) hdr[6 + i] = (uint8_t)((uint64_t)g >> (8 * i));
            for (int i = 0; i < 4; ++i) hdr[14 + i] = (uint8_t)(serial >> (8 * i));
            for (int i = 0; i < 4; ++i) hdr[18 + i] = (uint8_t)(seq >> (8 * i));
            hdr[26] = (uint8_t)segs;
            out.insert(out.end(), hdr, hdr + 27);
            size_t bytes = 0;
            for (size_t s = 0; s < segs; ++s) {
                size_t left = n - byteDone - bytes;
                uint8_t lace = left >= 255 ? 255 : (uint8_t)left;
                out.push_back(lace);
                bytes += lace;
            }
            out.insert(out.end(), p + byteDone, p + byteDone + bytes);
            byteDone += bytes;
            segDone += segs;
            uint32_t crc = 0;
            for (size_t i = start; i < out.size(); ++i) crc = (crc << 8) ^ crcTable[((crc >> 24) & 0xFF) ^ out[i]];
            for (int i = 0; i < 4; ++i) out[start + 22 + i] = (uint8_t)(crc >> (8 * i));
            ++seq;
            first = false;
        }
    }
};

} // namespace

bool wwiseVorbisToOgg(const uint8_t *wem, size_t size, size_t fmtOff, size_t dataOff, size_t dataSize, int channels, uint32_t rate,
                      std::vector<uint8_t> &ogg, uint64_t &numSamples, bool aotuv, std::string &err) {
    initCrc();
    ogg.clear();
    try {
        if (channels < 1 || channels > 8) throw ParseError("channels");
        if (fmtOff + 0x18 + 0x30 > size) throw ParseError("fmt too small");
        uint16_t extraSize = rd16(wem + fmtOff + 0x10);
        if (extraSize != 0x30) throw ParseError("unsupported Wwise Vorbis layout (extra size " + std::to_string(extraSize) + ")");
        const uint8_t *extra = wem + fmtOff + 0x18;
        numSamples = rd32(extra + 0x00);
        uint32_t seekSize = rd32(extra + 0x10);
        uint32_t audioOff = rd32(extra + 0x14);
        int blkShort = extra[0x28], blkLong = extra[0x29];
        if (blkShort < 6 || blkShort > 13 || blkLong < 6 || blkLong > 13) throw ParseError("block sizes");
        bool modified = blkShort != blkLong;
        size_t end = dataOff + dataSize;
        if (end > size) end = size; /* prefetch heads are truncated */
        size_t setupOff = dataOff + seekSize;
        if (setupOff + 2 > end) throw ParseError("setup offset");
        size_t setupSize = rd16(wem + setupOff);
        if (setupOff + 2 + setupSize > end) throw ParseError("setup size");
        SetupResult setup;
        rebuildSetup(wem + setupOff + 2, setupSize, channels, aotuv, setup);

        OggWriter ow(ogg);
        /* identification */
        uint8_t id[30] = {1, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, (uint8_t)channels};
        for (int i = 0; i < 4; ++i) id[12 + i] = (uint8_t)(rate >> (8 * i));
        id[28] = (uint8_t)((blkLong << 4) | blkShort);
        id[29] = 1;
        ow.packet(id, sizeof id, 0, true, false);
        static const char vendor[] = "dynmusic";
        std::vector<uint8_t> com{3, 'v', 'o', 'r', 'b', 'i', 's'};
        uint32_t vl = (uint32_t)strlen(vendor);
        for (int i = 0; i < 4; ++i) com.push_back((uint8_t)(vl >> (8 * i)));
        com.insert(com.end(), vendor, vendor + vl);
        for (int i = 0; i < 4; ++i) com.push_back(0);
        com.push_back(1);
        ow.packet(com.data(), com.size(), 0, false, false);
        ow.packet(setup.packet.data(), setup.packet.size(), 0, false, false);

        /* audio packets */
        size_t p = dataOff + audioOff;
        int64_t granule = 0;
        int prevBlock = -1;
        bool prevFlag = false;
        std::vector<uint8_t> pkt;
        int count = 0;
        while (p + 2 <= end) {
            size_t psize = rd16(wem + p);
            size_t body = p + 2;
            if (psize == 0 || body + psize > end) break;
            size_t next = body + psize;
            bool last = next + 2 > end || rd16(wem + next) == 0 || next + 2 + rd16(wem + next) > end;
            const uint8_t *in = wem + body;
            int mode;
            pkt.clear();
            if (modified) {
                BitWriter bw;
                bw.put(0, 1);
                uint32_t first = in[0];
                mode = (int)(first & ((1u << setup.modeBits) - 1));
                if (mode >= setup.modeCount) throw ParseError("bad mode number");
                bw.put((uint32_t)mode, setup.modeBits);
                uint32_t remainder = first >> setup.modeBits;
                if (setup.blockflag[mode]) {
                    bool nextFlag = false;
                    if (!last) {
                        uint32_t nfirst = wem[next + 2];
                        int nmode = (int)(nfirst & ((1u << setup.modeBits) - 1));
                        nextFlag = nmode < setup.modeCount && setup.blockflag[nmode];
                    }
                    bw.put(prevFlag ? 1 : 0, 1);
                    bw.put(nextFlag ? 1 : 0, 1);
                }
                prevFlag = setup.blockflag[mode] != 0;
                bw.put(remainder, 8 - setup.modeBits);
                for (size_t i = 1; i < psize; ++i) bw.put(in[i], 8);
                bw.pad();
                pkt.swap(bw.buf);
            } else {
                /* standard packets: copy, mode from the packet itself (after the type bit) */
                pkt.assign(in, in + psize);
                mode = (int)((in[0] >> 1) & ((1u << setup.modeBits) - 1));
                if (mode >= setup.modeCount) mode = 0;
            }
            int block = 1 << (setup.blockflag[mode] ? blkLong : blkShort);
            if (prevBlock > 0) granule += prevBlock / 4 + block / 4;
            prevBlock = block;
            int64_t g = granule;
            if (last && numSamples && (uint64_t)g > numSamples) g = (int64_t)numSamples;
            ow.packet(pkt.data(), pkt.size(), g, false, last);
            ++count;
            p = next;
            if (last) break;
        }
        if (!count) throw ParseError("no audio packets");
        if (!numSamples || (uint64_t)granule < numSamples) numSamples = (uint64_t)granule;
    } catch (const ParseError &e) {
        err = e.what();
        ogg.clear();
        return false;
    }
    return true;
}

} // namespace dm
