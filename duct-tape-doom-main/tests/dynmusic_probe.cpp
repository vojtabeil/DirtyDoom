/* Offline check of the dynamic-music pipeline (personal build): loads a newer
   DOOM's music from the Steam install, plays a level through the intensity
   ladder as fast as the music thread renders, and prints the loudness per
   second of music. No audio is written anywhere.
   doom-dynmusic-probe <mode 1-3> [episode map] [seconds per tier] */
#include "../platform/audio/dynmusic/dynmusic.h"
#include "../platform/audio/dynmusic/dm_assets.h"
#include "../platform/audio/dynmusic/dm_decode.h"
#include <chrono>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

/* the director is not linked here */
extern "C" void DynDirector_Update(void) {}
extern "C" void DynDirector_LevelStart(void) {}

/* compare <game> <n>: native decode vs DoomMusic's WAV cache for the first n cached media */
static int compare(int game, int n) {
    std::string err;
    auto libs = dm::steamLibraries();
    std::shared_ptr<dm::GameMusic> gm(dm::loadGame(game, dm::findInstall(game, libs), err));
    if (!gm) { printf("load failed: %s\n", err.c_str()); return 1; }
    dm::Decoder native(gm, false), cached(gm, true);
    int done = 0, bad = 0;
    for (auto &kv : gm->wems.wems) {
        if (done >= n) break;
        std::string e1, e2;
        auto c = cached.open(kv.first, e2);
        if (!c || cached.fromCache.load() == 0) { cached.fromCache = 0; continue; }
        cached.fromCache = 0;
        auto a = native.open(kv.first, e1);
        if (!a) { printf("%u: native failed: %s\n", kv.first, e1.c_str()); bad++; done++; continue; }
        std::vector<float> x(4096 * 2), y(4096 * 2);
        double se = 0, sx = 0; uint64_t frames = 0;
        for (;;) {
            size_t ka = a->read(x.data(), 4096), kb = c->read(y.data(), 4096);
            size_t k = ka < kb ? ka : kb;
            for (size_t i = 0; i < k * 2; ++i) { double d = x[i] - y[i]; se += d * d; sx += (double)y[i] * y[i]; }
            frames += k;
            if (k < 4096) break;
        }
        /* seek check: middle */
        double sse = 0; uint64_t mid = frames / 2;
        if (a->seek(mid) && c->seek(mid)) { size_t k = a->read(x.data(), 1024); c->read(y.data(), 1024); for (size_t i = 0; i < k * 2; ++i) { double d = x[i] - y[i]; sse += d * d; } }
        double snr = sx > 0 ? 10 * std::log10(sx / (se + 1e-20)) : 0;
        printf("%u: %llu frames (native total %llu, cache %llu) SNR vs cache %.1f dB, seek err %.2e\n", kv.first, (unsigned long long)frames,
               (unsigned long long)a->totalFrames, (unsigned long long)c->totalFrames, snr, sse);
        if (snr < 40) bad++;
        done++;
    }
    printf("compared %d, %d below 40 dB\n", done, bad);
    return bad ? 2 : 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && std::string(argv[1]) == "compare") return compare(argc > 2 ? atoi(argv[2]) : 2, argc > 3 ? atoi(argv[3]) : 8);
    int mode = argc > 1 ? atoi(argv[1]) : 2;
    int ep = argc > 3 ? atoi(argv[2]) : 1, map = argc > 3 ? atoi(argv[3]) : 1;
    double perTier = argc > 4 ? atof(argv[4]) : 20;
    const int rate = 44100;
    DynMusic_SetDebug(getenv("PROBE_DEBUG") != nullptr);
    DynMusic_Configure(mode, 1, 1);
    DynMusic_Init(rate);
    DynMusic_SetGameVolume(1);
    DynMusic_LevelStart(ep, map, 0);
    std::vector<float> buf(512 * 2), orig(512 * 2, 0.0f);
    double t = 0, sum = 0, peak = 0;
    long frames = 0, second = 0;
    int tier = 0, idle = 0;
    auto wall0 = std::chrono::steady_clock::now();
    const double total = perTier * 5;
    while (t < total) {
        int want = 512;
        std::fill(buf.begin(), buf.end(), 0.0f);
        DynMusic_Render(buf.data(), orig.data(), want);
        /* the render returns silence when the ring is empty: wait for the music thread then */
        double e = 0;
        for (float v : buf) e += v * v;
        if (e == 0 && !DynMusic_Active()) {
            if (++idle > 3000) { printf("no music after %.1f s of waiting\n", idle * 0.005); break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        if (e == 0) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
        for (float v : buf) { peak = std::max(peak, (double)std::fabs(v)); }
        sum += e;
        frames += want;
        t = frames / (double)rate;
        int want_tier = (int)(t / perTier);
        if (want_tier > 3) want_tier = 3 - (want_tier - 3); /* back down */
        if (want_tier != tier && want_tier >= 0) { tier = want_tier; DynMusic_SetTier(tier, "probe"); printf("-- tier %d at %.1f s\n", tier, t); }
        if (frames / rate > second) {
            double rms = std::sqrt(sum / (2.0 * rate));
            printf("t=%3lds rms=%6.1f dBFS peak=%5.2f active=%d\n", second, rms > 0 ? 20 * std::log10(rms) : -120.0, peak, DynMusic_Active());
            sum = 0; peak = 0;
            second++;
        }
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
    printf("rendered %.1f s of music in %.1f s wall\n", t, wall);
    DynMusic_LevelEnd();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    DynMusic_Shutdown();
    return 0;
}
