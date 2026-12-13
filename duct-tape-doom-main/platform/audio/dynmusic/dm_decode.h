/* Dynamic music: WEM decoding into stereo float PCM at the media's own rate
   (48 kHz for all three games). Replaces DoomMusic's wem-decoder crate, which
   used libvgmstream; here the codecs the DOOM games use are decoded natively:
   - DOOM (2016): Wwise IMA ADPCM (mono-interleaved XBOX-IMA blocks), 2.1 -> stereo.
   - DOOM Eternal: Wwise Vorbis, rebuilt into a standard Ogg Vorbis stream
     (port of vgmstream's ww2ogg code + aoTuV codebooks) and decoded by stb_vorbis.
     Optional fast path: DoomMusic's decoded WAV cache (%LOCALAPPDATA%\DoomMusic\cache\wem).
   - The Dark Ages: Wwise Opus - no Opus decoder in this tree, so not playable. */
#ifndef DM_DECODE_H
#define DM_DECODE_H
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dm {

struct GameMusic;

class PcmStream {
public:
    virtual ~PcmStream() {}
    uint64_t totalFrames = 0;
    uint32_t sampleRate = 48000;
    /* Seek to an absolute frame; false on failure. */
    virtual bool seek(uint64_t frame) = 0;
    virtual uint64_t position() const = 0;
    /* Reads up to `frames` stereo frames into `out` (interleaved L R); 0 = end. */
    virtual size_t read(float *out, size_t frames) = 0;
};

/* (left, right) gains for every source channel from a WAVE channel mask. */
void downmixCoefficients(int channels, uint32_t layout, float (*coef)[2]);

class Decoder {
public:
    Decoder(std::shared_ptr<const GameMusic> game, bool useCache);
    /* Opens a media id; nullptr + err on failure. Thread-safe (no shared state but counters). */
    std::unique_ptr<PcmStream> open(uint32_t wem, std::string &err);
    std::atomic<int> opened{0}, fromCache{0}, failed{0};

private:
    std::shared_ptr<const GameMusic> game_;
    std::string cacheDir_;
};

/* Builds an Ogg Vorbis stream from a Wwise Vorbis WEM (in memory). */
bool wwiseVorbisToOgg(const uint8_t *wem, size_t size, size_t fmtOff, size_t dataOff, size_t dataSize, int channels, uint32_t rate,
                      std::vector<uint8_t> &ogg, uint64_t &numSamples, bool aotuv, std::string &err);

} // namespace dm
#endif
