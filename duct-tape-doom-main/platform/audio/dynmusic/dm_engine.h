/* Dynamic music: the interactive music scheduler imitating Wwise Interactive
   Music (switch containers, playlists, segments with entry/exit cues,
   transition rules with sync points, fades and transition segments).
   C++ port of DoomMusic's music-engine (engine.rs, mixer.rs, playlist.rs,
   rng.rs) without its game extensions (stingers, RTPC layers).

   Time is an absolute sample counter at 48 kHz. A block render first commits
   playlist continuations and pending transitions whose first audible sample
   falls inside now + block + lookahead, so segment boundaries and transitions
   are sample-accurate regardless of the block size. Runs on the music thread
   only (never in the audio callback). */
#ifndef DM_ENGINE_H
#define DM_ENGINE_H
#include "dm_decode.h"
#include "dm_model.h"
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dm {

const int ENGINE_RATE = 48000;

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed = 0) : s(seed ^ 0x9E3779B97F4A7C15ull) {}
    uint64_t next() {
        s += 0x9E3779B97F4A7C15ull;
        uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    uint64_t below(uint64_t n);
    size_t weighted(const std::vector<uint64_t> &w);
};

/* Playlist (Music Random/Sequence container) iteration; copyable so the
   scheduler can peek the next decision and commit it later. */
class PlaylistIter {
public:
    PlaylistIter() {}
    explicit PlaylistIter(std::shared_ptr<const PlItem> root);
    static PlaylistIter single(NodeId seg);
    NodeId next(Rng &rng); /* 0 when finished */

private:
    struct State {
        uint32_t loops = 0;
        std::deque<size_t> queue;
        long current = -1;
        size_t step = 0;
        std::deque<size_t> history;
        std::vector<State> children;
        void reset() { loops = 0; queue.clear(); current = -1; }
    };
    static State make(const PlItem &it);
    static NodeId nextIn(const PlItem &it, State &st, Rng &rng, int depth);
    static void buildLoop(const PlItem &it, State &st, Rng &rng);
    static size_t pickRandom(const PlItem &it, const State &st, Rng &rng);
    std::shared_ptr<const PlItem> root_;
    State state_;
    bool finished_ = false;
};

struct EngineConfig {
    double lookaheadMs = 250, minLatencyMs = 10, stopFadeMs = 1000, startLatencyMs = 40;
    uint64_t seed = 0x00D00D00;
};

enum class ForceSync { NextBar, NextBeat, Now };

class Engine {
public:
    Engine(std::shared_ptr<const MusicGraph> graph, std::shared_ptr<Decoder> decoder, EngineConfig cfg);
    ~Engine();
    void setStates(const std::vector<std::pair<uint32_t, uint32_t>> &pairs);
    void setState(uint32_t group, uint32_t value) { setStates({{group, value}}); }
    bool postEvent(uint32_t event);
    void switchRoot(NodeId root, double fadeMs);
    void stop(double fadeMs);
    bool forcePending(ForceSync mode);
    void render(float *out, size_t frames);

    NodeId root() const { return root_; }
    int64_t now() const { return now_; }
    bool pending() const { return pending_ != nullptr; }
    double pendingInSeconds() const;
    NodeId leaf() const;
    bool playing() const;
    int errors() const { return errors_; }
    int segmentsStarted() const { return segmentsStarted_; }
    const std::string &lastError() const { return lastError_; }
    uint32_t state(uint32_t group) const { auto i = states_.find(group); return i == states_.end() ? 0 : i->second; }

private:
    struct Ramp {
        int64_t start, len;
        bool rising;
        Curve curve;
        float gain(int64_t t) const;
    };
    struct AutoEnv {
        bool volume;
        struct P { int64_t t; double v; Curve c; };
        std::vector<P> points;
        float gain(int64_t t) const;
    };
    struct Voice {
        uint32_t wem = 0;
        int64_t clipStart = 0, clipEnd = 0, srcOrigin = 0, srcLen = 0;
        std::vector<AutoEnv> autos;
        float gain = 1;
        std::unique_ptr<PcmStream> stream;
        bool failed = false;
        uint64_t firstSrcFrame(int64_t instStart) const;
    };
    struct Instance {
        uint64_t uid = 0;
        NodeId seg = 0;
        uint64_t ctx = 0;
        bool chain = true;
        int64_t t0 = 0, start = 0, end = 0, entry = 0, exit = 0, naturalEnd = 0;
        std::vector<Ramp> ramps;
        float gain = 1;
        std::vector<std::unique_ptr<Voice>> voices;
        Meter meter;
        std::vector<int64_t> userMarkers;
        int64_t soundingEnd() const;
    };
    struct Peek { NodeId seg; PlaylistIter iter; Rng rng; };
    struct Context {
        uint64_t id = 0;
        NodeId leaf = 0;
        NodeId rulesOwner = 0;
        PlaylistIter iter;
        Rng rng;
        uint64_t last = 0; /* uid, 0 = none */
        bool hasPeek = false;
        Peek peek;
        bool endedLogged = false;
    };
    struct Pending {
        int64_t sync = 0, commitAt = 0;
        Rule rule;
        std::vector<NodeId> toPath;
        NodeId leaf = 0, rulesOwner = 0, first = 0;
        PlaylistIter iter;
        Rng rng;
    };

    std::vector<NodeId> resolvePath(NodeId root) const;
    void reevaluate();
    bool findRule(NodeId owner, NodeId src, NodeId dst, Rule &out) const;
    std::vector<Instance *> chainInstances();
    int64_t findSyncPoint(Sync sync, int64_t lead, uint64_t *gridUid);
    int64_t firstDstPreentry(const Rule &rule, NodeId first) const;
    void planTransition(std::vector<NodeId> newPath, NodeId leaf);
    Instance *currentMain();
    Instance *byUid(uint64_t uid);
    void applySourceExit(uint64_t uid, int64_t s, const Fade &fade, bool postExit);
    uint64_t spawn(NodeId seg, int64_t entryAt, bool playPreEntry, uint64_t ctx, bool chain, const char *reason);
    uint64_t spawnDestination(int64_t s, const Rule &rule, NodeId seg, uint64_t ctx, const char *reason);
    void commitPending();
    void update(int64_t horizon);
    void fadeOutAll(double fadeMs);
    void mixInstance(Instance &inst, float *out, size_t n);

    std::shared_ptr<const MusicGraph> g_;
    std::shared_ptr<Decoder> dec_;
    EngineConfig cfg_;
    int64_t now_ = 0;
    std::unordered_map<uint32_t, uint32_t> states_;
    NodeId root_ = 0;
    std::vector<NodeId> path_;
    std::unique_ptr<Context> ctx_;
    std::vector<std::unique_ptr<Instance>> instances_;
    std::unique_ptr<Pending> pending_;
    uint64_t nextUid_ = 1;
    Rng rng_;
    std::unordered_map<NodeId, uint32_t> trackSeq_;
    std::vector<float> scratch_;
    int errors_ = 0, segmentsStarted_ = 0;
    std::string lastError_;
};

inline int64_t msToSamples(double ms) { return (int64_t)std::llround(ms * ENGINE_RATE / 1000.0); }
inline double samplesToS(int64_t s) { return (double)s / ENGINE_RATE; }
inline float dbToGain(double db) { return (float)std::pow(10.0, db / 20.0); }

} // namespace dm
#endif
