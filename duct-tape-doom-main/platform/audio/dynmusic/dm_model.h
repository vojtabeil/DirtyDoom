/* Dynamic music: the interactive music graph (Wwise switch containers,
   playlists, segments, tracks, events). Port of DoomMusic's
   music-engine/src/model.rs and curve.rs. Times are milliseconds as in Wwise. */
#ifndef DM_MODEL_H
#define DM_MODEL_H
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dm {

typedef uint32_t NodeId;
const uint32_t ENTRY_MARKER_ID = 43573010u;
const uint32_t EXIT_MARKER_ID = 1539036744u;

/* AkCurveInterpolation, approximated. */
enum class Curve { Log3, Sine, Log1, InvSCurve, Linear, SCurve, Exp1, SineRecip, Exp3, Constant };
inline Curve curveFromWwise(int64_t v) {
    switch (v) {
    case 0: return Curve::Log3; case 1: return Curve::Sine; case 2: return Curve::Log1;
    case 3: return Curve::InvSCurve; case 5: return Curve::SCurve; case 6: return Curve::Exp1;
    case 7: return Curve::SineRecip; case 8: return Curve::Exp3; case 9: return Curve::Constant;
    default: return Curve::Linear;
    }
}
inline double curveEval(Curve c, double t) {
    const double PI = 3.14159265358979323846;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    switch (c) {
    case Curve::Linear: return t;
    case Curve::Constant: return 0;
    case Curve::Log3: return 1 - std::pow(1 - t, 3);
    case Curve::Log1: return 1 - std::pow(1 - t, 1.41);
    case Curve::Sine: return std::sin(t * PI / 2);
    case Curve::SineRecip: return 1 - std::cos(t * PI / 2);
    case Curve::SCurve: return 0.5 - 0.5 * std::cos(t * PI);
    case Curve::InvSCurve: return std::asin(2 * t - 1) / PI + 0.5;
    case Curve::Exp1: return std::pow(t, 1.41);
    case Curve::Exp3: return t * t * t;
    }
    return t;
}
inline double curveInterp(Curve c, double a, double b, double t) { return a + (b - a) * curveEval(c, t); }
inline double curveFadeIn(Curve c, double t) {
    if (c == Curve::Constant) return t >= 1 ? 1 : 0;
    return curveEval(c, t);
}
inline double curveFadeOut(Curve c, double t) {
    if (c == Curve::Constant) return t >= 1 ? 0 : 1;
    return curveEval(c, 1 - t);
}

struct Meter {
    double tempo = 120;
    uint32_t beatsPerBar = 4, beatValue = 4;
    double gridPeriodMs = 1000, gridOffsetMs = 0;
    double beatMs() const { return 60000.0 / (tempo < 1 ? 1 : tempo); }
    double barMs() const { return beatMs() * (beatsPerBar < 1 ? 1 : beatsPerBar); }
};

enum class Sync { Immediate, NextGrid, NextBar, NextBeat, NextMarker, NextUserMarker, EntryMarker, ExitMarker, ExitNever, LastExitPosition };
inline Sync syncFromWwise(int64_t v) {
    switch (v) {
    case 1: return Sync::NextGrid; case 2: return Sync::NextBar; case 3: return Sync::NextBeat;
    case 4: return Sync::NextMarker; case 5: return Sync::NextUserMarker; case 6: return Sync::EntryMarker;
    case 7: return Sync::ExitMarker; case 8: return Sync::ExitNever; case 9: return Sync::LastExitPosition;
    default: return Sync::Immediate;
    }
}
const char *syncName(Sync s);

struct Fade {
    double ms = 0, offsetMs = 0;
    Curve curve = Curve::Linear;
    bool active() const { return ms > 0; }
};

struct TransitionObject {
    NodeId segment = 0;
    Fade fadeIn, fadeOut;
    bool playPreEntry = true, playPostExit = true;
};

struct Rule {
    size_t index = (size_t)-1;
    std::vector<int64_t> src{-1}, dst{-1};
    Sync sync = Sync::ExitMarker;
    Fade srcFade;
    bool playPostExit = true;
    Fade dstFade;
    int64_t dstEntry = 0;
    bool playPreEntry = true;
    NodeId jumpTo = 0;
    bool hasTransition = false;
    TransitionObject transition;
    /* The default rule between playlist items: at the exit cue, full pre-entry / post-exit. */
    static Rule defaultSequence() { return Rule(); }
};

struct SwitchArg {
    uint32_t group = 0;
    bool isState = false;
};

struct SwitchNode {
    NodeId id = 0, parent = 0;
    std::vector<SwitchArg> args;
    std::vector<std::pair<std::vector<uint32_t>, NodeId>> paths;
    std::vector<Rule> rules;
    bool continuePlayback = false;
    Meter meter;
    double volumeDb = 0;
};

enum class PlKind { ContinuousSequence, StepSequence, ContinuousRandom, StepRandom, Leaf };

struct PlItem {
    NodeId segment = 0; /* 0 = group */
    PlKind kind = PlKind::ContinuousSequence;
    uint32_t loopCount = 1; /* 0 = infinite */
    uint64_t weight = 50000;
    uint32_t avoidRepeat = 0;
    bool shuffle = false;
    std::vector<PlItem> children;
};

struct PlaylistNode {
    NodeId id = 0, parent = 0;
    PlItem root;
    std::vector<Rule> rules;
    Meter meter;
    double volumeDb = 0;
};

struct SegmentNode {
    NodeId id = 0, parent = 0;
    double durationMs = 0, entryMs = 0, exitMs = 0;
    std::vector<double> markersMs;
    std::vector<NodeId> tracks;
    Meter meter;
    double volumeDb = 0;
};

enum class TrackKind { Normal, Random, Sequence, Switch };
enum class AutoKind { Volume, FadeIn, FadeOut };

struct Automation {
    AutoKind kind = AutoKind::Volume;
    struct Point { double t, v; Curve c; };
    std::vector<Point> points;
};

struct Clip {
    uint32_t wem = 0, subtrack = 0;
    double playAtMs = 0, beginTrimMs = 0, endTrimMs = 0, srcDurationMs = 0;
    std::vector<Automation> automations;
    double windowStart() const { return playAtMs + beginTrimMs; }
    double windowEnd() const { return playAtMs + srcDurationMs + endTrimMs; }
};

struct TrackNode {
    NodeId id = 0;
    TrackKind kind = TrackKind::Normal;
    uint32_t subtracks = 1;
    std::vector<Clip> clips;
    bool hasSwitch = false;
    uint32_t switchGroup = 0, switchDefault = 0;
    std::vector<uint32_t> switchAssoc;
    double volumeDb = 0;
};

enum class ActionKind { Play, Stop, SetState, SetSwitch, Trigger, Other };
struct EventAction {
    ActionKind kind = ActionKind::Other;
    uint32_t target = 0, group = 0, value = 0;
};
struct EventDef {
    uint32_t id = 0;
    std::vector<EventAction> actions;
};

enum class NodeKind { None, Switch, Playlist, Segment };

struct MusicGraph {
    std::unordered_map<NodeId, SwitchNode> switches;
    std::unordered_map<NodeId, PlaylistNode> playlists;
    std::unordered_map<NodeId, SegmentNode> segments;
    std::unordered_map<NodeId, TrackNode> tracks;
    std::unordered_map<uint32_t, EventDef> events;

    NodeKind kind(NodeId id) const {
        if (segments.count(id)) return NodeKind::Segment;
        if (playlists.count(id)) return NodeKind::Playlist;
        if (switches.count(id)) return NodeKind::Switch;
        return NodeKind::None;
    }
    const SwitchNode *sw(NodeId id) const { auto i = switches.find(id); return i == switches.end() ? nullptr : &i->second; }
    const PlaylistNode *pl(NodeId id) const { auto i = playlists.find(id); return i == playlists.end() ? nullptr : &i->second; }
    const SegmentNode *seg(NodeId id) const { auto i = segments.find(id); return i == segments.end() ? nullptr : &i->second; }
    const EventDef *event(uint32_t id) const { auto i = events.find(id); return i == events.end() ? nullptr : &i->second; }
    NodeId parent(NodeId id) const;
    double volumeDb(NodeId id) const;
    std::vector<NodeId> ancestors(NodeId id) const;
    bool isSelfOrAncestor(NodeId anc, NodeId id) const;
    /* Media ids reachable from a node (switch paths, playlists, transition segments). */
    std::vector<uint32_t> reachableMedia(NodeId root) const;
};

} // namespace dm
#endif
