/* Dynamic music: WEM decoders (Wwise IMA ADPCM, Wwise Vorbis via stb_vorbis,
   DoomMusic WAV cache). Every stream is delivered as stereo; multichannel
   media are folded down in one place (downmixCoefficients), with the same
   coefficients as DoomMusic's wem-decoder/src/downmix.rs. */
#include "dm_decode.h"
#include "dm_assets.h"
#include "dm_util.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#define STB_VORBIS_HEADER_ONLY
#include "../../../third_party/stb/stb_vorbis.c"

namespace dm {

void downmixCoefficients(int ch, uint32_t layout, float (*coef)[2]) {
    const uint32_t FL = 0x1, FR = 0x2, FC = 0x4, LFE = 0x8, BL = 0x10, BR = 0x20, FLC = 0x40, FRC = 0x80, BC = 0x100, SL = 0x200, SR = 0x400;
    const float K = 0.70710678f;
    if (ch == 1) { coef[0][0] = coef[0][1] = 1; return; }
    auto def = [&](int c) -> uint32_t {
        switch (c) {
        case 2: return FL | FR; case 3: return FL | FR | FC; case 4: return FL | FR | BL | BR; case 5: return FL | FR | FC | BL | BR;
        case 6: return FL | FR | FC | LFE | BL | BR; case 7: return FL | FR | FC | LFE | BC | SL | SR; case 8: return FL | FR | FC | LFE | BL | BR | SL | SR;
        default: return 0;
        }
    };
    int bitsSet = 0;
    for (uint32_t m = layout; m; m &= m - 1) ++bitsSet;
    uint32_t mask = (layout && bitsSet == ch) ? layout : def(ch);
    for (int i = 0; i < ch; ++i) {
        uint32_t bit = 0;
        if (mask) { bit = mask & (~mask + 1); mask &= ~bit; }
        float l, r;
        if (bit == FL || bit == FLC) { l = 1; r = 0; }
        else if (bit == FR || bit == FRC) { l = 0; r = 1; }
        else if (bit == FC) { l = r = K; }
        else if (bit == LFE) { l = r = 0.5f; }
        else if (bit == BL || bit == SL) { l = K; r = 0; }
        else if (bit == BR || bit == SR) { l = 0; r = K; }
        else if (bit == BC) { l = r = 0.5f; }
        else if (bit == 0) { if (i % 2 == 0) { l = K; r = 0; } else { l = 0; r = K; } }
        else { l = r = 0.5f; }
        coef[i][0] = l;
        coef[i][1] = r;
    }
}

namespace {

struct WemInfo {
    uint16_t format = 0, channels = 0, blockAlign = 0, bits = 0, extraSize = 0;
    uint32_t rate = 0, layout = 0;
    size_t fmtOff = 0, fmtSize = 0, dataOff = 0, dataSize = 0;
};

bool parseWem(const std::vector<uint8_t> &d, WemInfo &w, std::string &err) {
    if (d.size() < 20 || memcmp(d.data(), "RIFF", 4) || memcmp(d.data() + 8, "WAVE", 4)) { err = "not a RIFF WEM"; return false; }
    size_t p = 12;
    while (p + 8 <= d.size()) {
        size_t sz = rd32(&d[p + 4]);
        if (!memcmp(&d[p], "fmt ", 4)) { w.fmtOff = p + 8; w.fmtSize = sz; }
        else if (!memcmp(&d[p], "data", 4)) { w.dataOff = p + 8; w.dataSize = sz; break; }
        p += 8 + sz; /* Wwise chunks are not padded */
    }
    if (!w.fmtOff || !w.dataOff || w.fmtSize < 0x10 || w.fmtOff + 0x10 > d.size()) { err = "WEM without fmt/data"; return false; }
    const uint8_t *f = &d[w.fmtOff];
    w.format = rd16(f);
    w.channels = rd16(f + 2);
    w.rate = rd32(f + 4);
    w.blockAlign = rd16(f + 12);
    w.bits = rd16(f + 14);
    if (w.fmtSize > 0x10 && w.fmtOff + 0x12 <= d.size()) w.extraSize = rd16(f + 16);
    if (w.extraSize >= 6 && w.fmtOff + 0x18 <= d.size()) {
        w.layout = rd32(f + 0x14);
        if ((w.layout & 0xFF) == w.channels) w.layout >>= 12;
    }
    if (w.channels < 1 || w.channels > 8 || w.rate < 8000 || w.rate > 192000) { err = "bad WEM format"; return false; }
    return true;
}

/* ---- Wwise IMA ADPCM: per-channel 0x24-byte blocks of 64 samples ---- */
const int imaStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767};
const int imaIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

class ImaStream : public PcmStream {
public:
    ImaStream(std::vector<uint8_t> &&bytes, const WemInfo &w) : d_(std::move(bytes)), w_(w) {
        ch_ = w.channels;
        frameBytes_ = (size_t)0x24 * ch_;
        size_t avail = std::min(w.dataSize, d_.size() - w.dataOff);
        blocks_ = avail / frameBytes_;
        totalFrames = (uint64_t)blocks_ * 64;
        sampleRate = w.rate;
        downmixCoefficients(ch_, w.layout, coef_);
    }
    bool seek(uint64_t frame) override { pos_ = frame; return true; }
    uint64_t position() const override { return pos_; }
    size_t read(float *out, size_t frames) override {
        size_t done = 0;
        while (done < frames && pos_ < totalFrames) {
            size_t block = (size_t)(pos_ / 64);
            if (block != cached_) decodeBlock(block);
            size_t in = (size_t)(pos_ % 64);
            size_t n = std::min<size_t>(64 - in, frames - done);
            for (size_t i = 0; i < n; ++i) {
                float l = 0, r = 0;
                for (int c = 0; c < ch_; ++c) { float s = buf_[c][in + i]; l += s * coef_[c][0]; r += s * coef_[c][1]; }
                out[2 * (done + i)] = l;
                out[2 * (done + i) + 1] = r;
            }
            done += n;
            pos_ += n;
        }
        return done;
    }

private:
    void decodeBlock(size_t block) {
        const uint8_t *base = &d_[w_.dataOff + block * frameBytes_];
        for (int c = 0; c < ch_; ++c) {
            const uint8_t *b = base + (size_t)c * 0x24;
            int hist = (int16_t)rd16(b);
            int step = (int8_t)b[2];
            step = step < 0 ? 0 : step > 88 ? 88 : step;
            buf_[c][0] = hist / 32768.0f;
            for (int i = 1; i < 64; ++i) {
                int nib = (b[4 + (i - 1) / 2] >> (((i - 1) & 1) ? 4 : 0)) & 0xF;
                int st = imaStep[step];
                int delta = (((nib & 7) * 2 + 1) * st) >> 3;
                if (nib & 8) delta = -delta;
                hist += delta;
                hist = hist < -32768 ? -32768 : hist > 32767 ? 32767 : hist;
                step += imaIndex[nib];
                step = step < 0 ? 0 : step > 88 ? 88 : step;
                buf_[c][i] = hist / 32768.0f;
            }
        }
        cached_ = block;
    }
    std::vector<uint8_t> d_;
    WemInfo w_;
    int ch_ = 1;
    size_t frameBytes_ = 0x24, blocks_ = 0, cached_ = (size_t)-1;
    uint64_t pos_ = 0;
    float buf_[8][64];
    float coef_[8][2];
};

/* ---- Wwise Vorbis rebuilt to Ogg, decoded by stb_vorbis ---- */
class VorbisStream : public PcmStream {
public:
    ~VorbisStream() override { if (v_) stb_vorbis_close(v_); }
    bool init(std::vector<uint8_t> &&ogg, const WemInfo &w, uint64_t samples, std::string &err) {
        ogg_ = std::move(ogg);
        int e = 0;
        v_ = stb_vorbis_open_memory(ogg_.data(), (int)ogg_.size(), &e, nullptr);
        if (!v_) { err = "stb_vorbis rejected the rebuilt stream (" + std::to_string(e) + ")"; return false; }
        stb_vorbis_info info = stb_vorbis_get_info(v_);
        ch_ = info.channels;
        sampleRate = info.sample_rate;
        totalFrames = samples;
        downmixCoefficients(ch_, w.layout, coef_);
        /* decode the first frames now: a wrong codebook list fails here */
        float probe[64 * 8];
        int got = stb_vorbis_get_samples_float_interleaved(v_, ch_, probe, 64 * ch_);
        if (got <= 0 && samples > 64) { err = "stb_vorbis decoded nothing"; return false; }
        stb_vorbis_seek_start(v_);
        return true;
    }
    bool seek(uint64_t frame) override {
        if (frame == pos_) return true;
        if (frame == 0) { stb_vorbis_seek_start(v_); pos_ = 0; return true; }
        if (!stb_vorbis_seek(v_, (unsigned)frame)) return false;
        pos_ = frame;
        return true;
    }
    uint64_t position() const override { return pos_; }
    size_t read(float *out, size_t frames) override {
        size_t done = 0;
        while (done < frames) {
            size_t want = std::min<size_t>(frames - done, 1024);
            int got = stb_vorbis_get_samples_float_interleaved(v_, ch_, tmp_, (int)(want * ch_));
            if (got <= 0) break;
            for (int i = 0; i < got; ++i) {
                float l = 0, r = 0;
                for (int c = 0; c < ch_; ++c) { float s = tmp_[i * ch_ + c]; l += s * coef_[c][0]; r += s * coef_[c][1]; }
                out[2 * (done + i)] = l;
                out[2 * (done + i) + 1] = r;
            }
            done += (size_t)got;
            pos_ += (uint64_t)got;
        }
        return done;
    }

private:
    std::vector<uint8_t> ogg_;
    stb_vorbis *v_ = nullptr;
    int ch_ = 2;
    uint64_t pos_ = 0;
    float tmp_[1024 * 8];
    float coef_[8][2];
};

/* ---- DoomMusic's decoded WAV cache (PCM16 / float32 RIFF) ---- */
class WavStream : public PcmStream {
public:
    ~WavStream() override { if (f_) fclose(f_); }
    bool init(const std::string &path, uint32_t layout) {
#if defined(_WIN32)
        std::wstring w(path.begin(), path.end());
        f_ = _wfopen(w.c_str(), L"rb");
#else
        f_ = fopen(path.c_str(), "rb");
#endif
        if (!f_) return false;
        uint8_t h[12];
        if (fread(h, 1, 12, f_) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
        uint16_t fmt = 0, bits = 0;
        uint32_t wavLayout = 0;
        for (;;) {
            uint8_t c[8];
            if (fread(c, 1, 8, f_) != 8) return false;
            uint32_t sz = rd32(c + 4);
            if (!memcmp(c, "fmt ", 4)) {
                uint8_t fb[40] = {};
                size_t n = std::min<uint32_t>(sz, 40);
                if (fread(fb, 1, n, f_) != n) return false;
                fseek(f_, (long)(sz - n + (sz & 1)), SEEK_CUR);
                fmt = rd16(fb);
                ch_ = rd16(fb + 2);
                sampleRate = rd32(fb + 4);
                bits = rd16(fb + 14);
                if (fmt == 0xFFFE && sz >= 40) { wavLayout = rd32(fb + 20); fmt = rd16(fb + 24); }
            } else if (!memcmp(c, "data", 4)) {
                dataStart_ = ftell(f_);
                if (ch_ < 1 || ch_ > 8) return false;
                if (fmt == 1 && bits == 16) float_ = false;
                else if (fmt == 3 && bits == 32) float_ = true;
                else return false;
                frameBytes_ = (size_t)ch_ * (float_ ? 4 : 2);
                totalFrames = sz / frameBytes_;
                break;
            } else {
                if (fseek(f_, (long)(sz + (sz & 1)), SEEK_CUR)) return false;
            }
        }
        downmixCoefficients(ch_, wavLayout ? wavLayout : layout, coef_);
        return true;
    }
    bool seek(uint64_t frame) override {
        if (fseek(f_, (long)(dataStart_ + frame * frameBytes_), SEEK_SET)) return false;
        pos_ = frame;
        return true;
    }
    uint64_t position() const override { return pos_; }
    size_t read(float *out, size_t frames) override {
        size_t done = 0;
        while (done < frames && pos_ < totalFrames) {
            size_t want = std::min<size_t>({frames - done, (size_t)1024, (size_t)(totalFrames - pos_)});
            size_t got = fread(raw_, frameBytes_, want, f_);
            if (!got) break;
            for (size_t i = 0; i < got; ++i) {
                float l = 0, r = 0;
                for (int c = 0; c < ch_; ++c) {
                    float s;
                    if (float_) memcpy(&s, raw_ + (i * ch_ + c) * 4, 4);
                    else s = (int16_t)rd16(raw_ + (i * ch_ + c) * 2) / 32768.0f;
                    l += s * coef_[c][0];
                    r += s * coef_[c][1];
                }
                out[2 * (done + i)] = l;
                out[2 * (done + i) + 1] = r;
            }
            done += got;
            pos_ += got;
        }
        return done;
    }

private:
    FILE *f_ = nullptr;
    int ch_ = 2;
    bool float_ = false;
    long dataStart_ = 0;
    size_t frameBytes_ = 4;
    uint64_t pos_ = 0;
    uint8_t raw_[1024 * 8 * 4];
    float coef_[8][2];
};

} // namespace

Decoder::Decoder(std::shared_ptr<const GameMusic> game, bool useCache) : game_(std::move(game)) {
    if (useCache && game_ && game_->game == GAME_ETERNAL) {
        const char *local = getenv("LOCALAPPDATA");
        if (local) {
            std::string dir = std::string(local) + "/DoomMusic/cache/wem";
            if (dirExists(dir)) cacheDir_ = dir;
        }
    }
}

std::unique_ptr<PcmStream> Decoder::open(uint32_t wem, std::string &err) {
    const WemLocation *loc = game_ ? game_->wems.get(wem) : nullptr;
    if (!loc) { err = "media not in the game's archives"; failed++; return nullptr; }
    const std::string &file = game_->wems.files[loc->file];
    if (!cacheDir_.empty()) {
        std::string path = cacheDir_ + "/" + std::to_string(wem) + ".wav";
        if (fileExists(path)) {
            auto s = std::make_unique<WavStream>();
            if (s->init(path, 0)) { opened++; fromCache++; return s; }
        }
    }
    std::vector<uint8_t> bytes;
    if (!readFileRange(file, loc->offset, loc->size, bytes)) { err = "read failed: " + file; failed++; return nullptr; }
    WemInfo w;
    if (!parseWem(bytes, w, err)) { failed++; return nullptr; }
    if (w.format == 0x0002 || w.format == 0x0069) {
        if (w.blockAlign != 0x24 * w.channels || w.bits != 4) { err = "unsupported IMA layout"; failed++; return nullptr; }
        opened++;
        return std::make_unique<ImaStream>(std::move(bytes), w);
    }
    if (w.format == 0xFFFF) {
        std::vector<uint8_t> ogg;
        uint64_t samples = 0;
        for (int pass = 0; pass < 2; ++pass) {
            bool aotuv = pass == 0;
            if (!wwiseVorbisToOgg(bytes.data(), bytes.size(), w.fmtOff, w.dataOff, w.dataSize, w.channels, w.rate, ogg, samples, aotuv, err)) continue;
            auto s = std::make_unique<VorbisStream>();
            if (s->init(std::move(ogg), w, samples, err)) { opened++; return s; }
        }
        failed++;
        return nullptr;
    }
    char buf[64];
    snprintf(buf, sizeof buf, "codec 0x%04x not supported", w.format);
    err = buf;
    failed++;
    return nullptr;
}

} // namespace dm
