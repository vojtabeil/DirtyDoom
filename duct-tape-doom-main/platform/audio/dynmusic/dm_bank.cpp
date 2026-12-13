/* Dynamic music: Wwise bank parser. Layouts follow DoomMusic's hirc.rs
   (itself a port of wwiser's wparser.py). Every HIRC object is parsed inside
   its own section, so unknown or broken objects never desynchronise the stream. */
#include "dm_bank.h"
#include "dm_util.h"
#include <algorithm>
#include <functional>

namespace dm {
namespace {

enum : uint8_t { K_ACTION = 0x03, K_EVENT = 0x04, K_SEGMENT = 0x0a, K_TRACK = 0x0b, K_SWITCH = 0x0c, K_RANSEQ = 0x0d };

struct Ctx { uint32_t version; bool feedback; bool v150ext; };

/* wwiser's float/int guess for AkPropValue. */
double propNumber(uint32_t raw) {
    if (raw > 0x10000000u) { float f; memcpy(&f, &raw, 4); return f; }
    return (double)raw;
}

/* Returns the Volume (id 0) value of a prop bundle. */
double propBundle(Reader &r, double *volume) {
    size_t n = r.u8();
    const uint8_t *ids = r.bytes(n);
    double vol = 0;
    for (size_t i = 0; i < n; ++i) {
        uint32_t raw = r.u32();
        if (ids[i] == 0x00) vol = propNumber(raw);
    }
    if (volume) *volume = vol;
    return vol;
}
void rangedPropBundle(Reader &r) {
    size_t n = r.u8();
    r.skip(n);
    r.skip(n * 8);
}

void positioning(Reader &r, const Ctx &c) {
    uint32_t v = c.version;
    uint8_t bits = r.u8();
    bool hasPos = bits & 1;
    bool has3d = v <= 122 ? ((bits >> 3) & 1) : v <= 129 ? ((bits >> 4) & 1) : ((bits >> 1) & 1);
    if (!(hasPos && has3d)) return;
    uint8_t bits3d = r.u8();
    if (v <= 129) r.u32();
    bool automation;
    if (v <= 122) automation = (bits3d & 3) != 1;
    else if (v <= 126) automation = ((bits3d >> 4) & 1) != 1;
    else if (v <= 129) automation = ((bits3d >> 6) & 1) != 1;
    else automation = ((bits >> 5) & 3) != 0;
    if (automation) {
        r.u8();
        r.i32();
        size_t nv = r.u32();
        r.skip(nv * 16);
        size_t np = r.u32();
        r.skip(np * 8);
        r.skip(np * 12);
    }
}

void auxParams(Reader &r, const Ctx &c) {
    uint8_t bits = r.u8();
    if ((bits >> 3) & 1) r.skip(16);
    if (c.version > 134) r.u32();
    if (c.v150ext && ((bits >> 3) & 1)) r.skip(16);
}

void stateChunk(Reader &r, const Ctx &c) {
    uint32_t v = c.version;
    if (v <= 122) {
        uint32_t groups = r.u32();
        for (uint32_t i = 0; i < groups; ++i) {
            r.u32(); r.u8();
            size_t n = r.u16();
            r.skip(n * 8);
        }
    } else {
        uint32_t nprops = r.var();
        for (uint32_t i = 0; i < nprops; ++i) {
            r.var(); r.u8();
            if (v > 126) r.u8();
        }
        uint32_t groups = r.var();
        for (uint32_t i = 0; i < groups; ++i) {
            r.u32();
            if (v > 154) r.u32();
            r.u8();
            uint32_t n = r.var();
            for (uint32_t k = 0; k < n; ++k) {
                r.u32();
                if (v <= 145) r.u32();
                else { size_t cnt = r.u16(); r.skip(cnt * 6); }
            }
        }
    }
}

void initialRtpc(Reader &r, const Ctx &c) {
    uint32_t n = r.u16();
    for (uint32_t i = 0; i < n; ++i) {
        r.u32(); r.u8(); r.u8();
        if (c.version <= 113) r.u8(); else r.var();
        r.u32(); r.u8();
        size_t pts = r.u16();
        r.skip(pts * 12);
    }
}

struct NodeBase { NodeId parent = 0; double volumeDb = 0; };

NodeBase nodeBase(Reader &r, const Ctx &c) {
    uint32_t v = c.version;
    NodeBase nb;
    r.u8();
    size_t nfx = r.u8();
    if (nfx) {
        r.u8();
        for (size_t i = 0; i < nfx; ++i) { r.skip(5); r.skip(v <= 145 ? 2 : 1); }
    }
    if (v > 136) { r.u8(); size_t n = r.u8(); r.skip(n * 6); }
    if (v > 89 && v <= 145) r.u8();
    r.u32(); /* override bus */
    nb.parent = r.u32();
    r.u8();
    propBundle(r, &nb.volumeDb);
    rangedPropBundle(r);
    positioning(r, c);
    auxParams(r, c);
    const uint8_t *adv = r.bytes(6);
    if (c.v150ext && (adv[5] & 0x40)) r.u8();
    stateChunk(r, c);
    initialRtpc(r, c);
    if (v <= 126 && c.feedback) r.u32();
    return nb;
}

struct MusicNodeRaw { NodeBase base; std::vector<uint32_t> children; Meter meter; bool override_ = false; };

MusicNodeRaw musicNode(Reader &r, const Ctx &c) {
    MusicNodeRaw m;
    r.u8(); /* flags */
    m.base = nodeBase(r, c);
    size_t n = r.u32();
    m.children.reserve(r.cap(n));
    for (size_t i = 0; i < n; ++i) m.children.push_back(r.u32());
    m.meter.gridPeriodMs = r.f64();
    m.meter.gridOffsetMs = r.f64();
    m.meter.tempo = r.f32();
    m.meter.beatsPerBar = r.u8();
    m.meter.beatValue = r.u8();
    m.override_ = r.u8() != 0;
    size_t ns = r.u32();
    r.skip(ns * 24); /* stingers (not used for DOOM, see DoomMusic STATUS.md) */
    return m;
}

Fade fade(Reader &r) {
    Fade f;
    f.ms = r.i32();
    uint32_t curve = r.u32();
    f.offsetMs = r.i32();
    f.curve = curveFromWwise(curve == 0xFFFFFFFFu ? -1 : (int64_t)curve);
    return f;
}

int64_t wid(uint32_t v) { return v == 0xFFFFFFFFu ? -1 : (int64_t)v; }

std::vector<Rule> transRules(Reader &r, const Ctx &c) {
    size_t n = r.u32();
    std::vector<Rule> out;
    out.reserve(r.cap(n));
    for (size_t i = 0; i < n; ++i) {
        Rule rule;
        rule.index = i;
        rule.src.clear(); rule.dst.clear();
        size_t ns = r.u32();
        for (size_t k = 0; k < ns; ++k) rule.src.push_back(wid(r.u32()));
        size_t nd = r.u32();
        for (size_t k = 0; k < nd; ++k) rule.dst.push_back(wid(r.u32()));
        rule.srcFade = fade(r);
        rule.sync = syncFromWwise(wid(r.u32()));
        r.u32(); /* cue filter */
        rule.playPostExit = r.u8() != 0;
        rule.dstFade = fade(r);
        r.u32(); /* cue filter */
        rule.jumpTo = r.u32();
        if (c.version > 132) r.u16();
        rule.dstEntry = r.u16();
        rule.playPreEntry = r.u8() != 0;
        r.u8(); /* dest match source cue */
        if (r.u8()) {
            TransitionObject t;
            t.segment = r.u32();
            t.fadeIn = fade(r);
            t.fadeOut = fade(r);
            t.playPreEntry = r.u8() != 0;
            t.playPostExit = r.u8() != 0;
            if (t.segment != 0) { rule.hasTransition = true; rule.transition = t; }
        }
        out.push_back(rule);
    }
    return out;
}

struct DNode { uint32_t key; bool leaf; NodeId audio; std::vector<DNode> children; };

/* Port of wwiser parse_tree_node: siblings are stored together, then the
   children of each sibling in order; leaves by depth plus wwiser's heuristics. */
std::vector<DNode> treeNodes(Reader &r, uint32_t count, uint32_t countMax, uint32_t depth, uint32_t maxDepth, size_t omax) {
    std::vector<DNode> nodes;
    std::vector<uint32_t> childCounts;
    for (uint32_t i = 0; i < count; ++i) {
        size_t offset = r.pos();
        DNode n;
        n.key = r.u32();
        uint32_t peek = r.peek32();
        uint32_t uidx = peek & 0xFFFF, ucnt = peek >> 16;
        bool isId = uidx > countMax || ucnt > countMax;
        bool isOver = offset + (size_t)ucnt * 12 > omax;
        uint32_t nchild = 0;
        if (depth == maxDepth || isId || isOver) { n.leaf = true; n.audio = r.u32(); }
        else { n.leaf = false; n.audio = 0; r.u16(); nchild = r.u16(); }
        r.u16(); r.u16(); /* weight, probability */
        nodes.push_back(n);
        childCounts.push_back(nchild);
        if (nodes.size() > 100000) throw ParseError("decision tree too large");
    }
    for (size_t i = 0; i < nodes.size(); ++i)
        if (childCounts[i]) nodes[i].children = treeNodes(r, childCounts[i], countMax, depth + 1, maxDepth, omax);
    return nodes;
}

void treePaths(const DNode &node, std::vector<uint32_t> &prefix, std::vector<std::pair<std::vector<uint32_t>, NodeId>> &out) {
    for (const DNode &n : node.children) {
        prefix.push_back(n.key);
        if (n.leaf) out.push_back({prefix, n.audio});
        else treePaths(n, prefix, out);
        prefix.pop_back();
    }
}

PlItem playlistItem(Reader &r, int depth) {
    if (depth > 64) throw ParseError("playlist too deep");
    PlItem it;
    uint32_t segment = r.u32();
    r.u32(); /* item id */
    uint32_t nchild = r.u32();
    uint32_t rsType = r.u32();
    int16_t loop = r.i16();
    r.i16(); r.i16();
    uint32_t weight = r.u32();
    uint16_t avoid = r.u16();
    r.u8(); /* using weight */
    uint8_t shuffle = r.u8();
    for (uint32_t i = 0; i < nchild; ++i) it.children.push_back(playlistItem(r, depth + 1));
    it.segment = segment;
    switch (rsType) {
    case 0: it.kind = PlKind::ContinuousSequence; break;
    case 1: it.kind = PlKind::StepSequence; break;
    case 2: it.kind = PlKind::ContinuousRandom; break;
    case 3: it.kind = PlKind::StepRandom; break;
    default: it.kind = PlKind::Leaf; break;
    }
    if (segment != 0 && it.children.empty()) it.kind = PlKind::Leaf;
    it.loopCount = loop < 0 ? 0 : (uint32_t)loop;
    it.weight = weight == 0xFFFFFFFFu ? 0 : weight;
    it.avoidRepeat = avoid;
    it.shuffle = shuffle != 0;
    return it;
}

} // namespace

const char *syncName(Sync s) {
    switch (s) {
    case Sync::Immediate: return "Immediate"; case Sync::NextGrid: return "NextGrid"; case Sync::NextBar: return "NextBar";
    case Sync::NextBeat: return "NextBeat"; case Sync::NextMarker: return "NextMarker"; case Sync::NextUserMarker: return "NextUserMarker";
    case Sync::EntryMarker: return "EntryMarker"; case Sync::ExitMarker: return "ExitMarker"; case Sync::ExitNever: return "ExitNever";
    case Sync::LastExitPosition: return "LastExitPosition";
    }
    return "?";
}

BankInfo GraphBuilder::addBank(const uint8_t *data, size_t size) {
    BankInfo info;
    struct Chunk { uint32_t tag; size_t start, size; };
    std::vector<Chunk> chunks;
    size_t p = 0;
    while (p + 8 <= size) {
        uint32_t tag = rd32(data + p);
        size_t sz = rd32(data + p + 4);
        if (p + 8 + sz > size) throw ParseError("chunk overruns bank");
        chunks.push_back({tag, p + 8, sz});
        p += 8 + sz;
    }
    auto fourcc = [](const char *s) { return (uint32_t)(uint8_t)s[0] | (uint32_t)(uint8_t)s[1] << 8 | (uint32_t)(uint8_t)s[2] << 16 | (uint32_t)(uint8_t)s[3] << 24; };
    if (chunks.empty() || chunks[0].tag != fourcc("BKHD")) throw ParseError("not a Wwise bank (no BKHD)");
    Ctx ctx{};
    {
        Reader r(data + chunks[0].start, chunks[0].size);
        info.version = r.u32();
        if (info.version < 100 || (info.version & 0xFFFF0000u)) throw ParseError("unsupported bank version " + std::to_string(info.version));
        info.id = r.u32();
        r.u32();
        uint32_t alt = r.u32();
        ctx.version = info.version;
        ctx.feedback = info.version <= 126 && (alt & 1);
        ctx.v150ext = info.version == 150;
    }
    /* raw events/actions are resolved per bank (DOOM keeps each event with its actions) */
    std::unordered_map<uint32_t, EventAction> actions;
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> events;
    for (size_t ci = 1; ci < chunks.size(); ++ci) {
        const Chunk &c = chunks[ci];
        const uint8_t *payload = data + c.start;
        if (c.tag == fourcc("DIDX")) {
            for (size_t i = 0; i + 12 <= c.size; i += 12)
                info.media.push_back({rd32(payload + i), rd32(payload + i + 4), rd32(payload + i + 8)});
        } else if (c.tag == fourcc("DATA")) {
            info.hasData = true;
            info.dataStart = c.start;
        } else if (c.tag == fourcc("HIRC")) {
            Reader r(payload, c.size);
            uint32_t count = r.u32();
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t kind = r.u8();
                size_t sz = r.u32();
                Reader s = r.sub(sz);
                if (kind != K_EVENT && kind != K_ACTION && kind != K_SWITCH && kind != K_RANSEQ && kind != K_SEGMENT && kind != K_TRACK) continue;
                info.musicObjects++;
                try {
                    uint32_t id = s.u32();
                    if (kind == K_EVENT) {
                        uint32_t n = ctx.version <= 122 ? s.u32() : s.var();
                        std::vector<uint32_t> list;
                        for (uint32_t k = 0; k < n; ++k) list.push_back(s.u32());
                        events.push_back({id, list});
                    } else if (kind == K_ACTION) {
                        uint16_t type = s.u16();
                        uint16_t cls = type & 0xFF00;
                        EventAction a;
                        a.target = s.u32();
                        s.u8();
                        propBundle(s, nullptr);
                        rangedPropBundle(s);
                        if (cls == 0x0100) a.kind = ActionKind::Stop;
                        else if (cls == 0x0400 || cls == 0x0500 || cls == 0x2100 || cls == 0x2300) a.kind = ActionKind::Play;
                        else if (cls == 0x1200) a.kind = ActionKind::SetState;
                        else if (cls == 0x1900) a.kind = ActionKind::SetSwitch;
                        else if (cls == 0x1D00) a.kind = ActionKind::Trigger;
                        if (a.kind == ActionKind::SetState || a.kind == ActionKind::SetSwitch) { a.group = s.u32(); a.value = s.u32(); }
                        actions[id] = a;
                    } else if (kind == K_SWITCH) {
                        SwitchNode sw;
                        sw.id = id;
                        MusicNodeRaw m = musicNode(s, ctx);
                        sw.parent = m.base.parent;
                        sw.volumeDb = m.base.volumeDb;
                        sw.rules = transRules(s, ctx);
                        sw.continuePlayback = s.u8() != 0;
                        uint32_t depth = s.u32();
                        std::vector<uint32_t> groups;
                        for (uint32_t k = 0; k < depth; ++k) groups.push_back(s.u32());
                        for (uint32_t k = 0; k < depth; ++k) { SwitchArg a; a.group = groups[k]; a.isState = s.u8() == 1; sw.args.push_back(a); }
                        size_t treeSize = s.u32();
                        s.u8(); /* mode */
                        Reader t = s.sub(treeSize);
                        std::vector<DNode> roots = treeNodes(t, 1, (uint32_t)(treeSize / 12), 0, depth, treeSize);
                        if (!roots.empty()) { std::vector<uint32_t> pre; treePaths(roots.back(), pre, sw.paths); }
                        meters_[id] = {true, m.meter, m.override_, m.base.parent};
                        g_.switches[id] = std::move(sw);
                    } else if (kind == K_RANSEQ) {
                        PlaylistNode pl;
                        pl.id = id;
                        MusicNodeRaw m = musicNode(s, ctx);
                        pl.parent = m.base.parent;
                        pl.volumeDb = m.base.volumeDb;
                        pl.rules = transRules(s, ctx);
                        s.u32(); /* num items */
                        pl.root = playlistItem(s, 0);
                        meters_[id] = {true, m.meter, m.override_, m.base.parent};
                        g_.playlists[id] = std::move(pl);
                    } else if (kind == K_SEGMENT) {
                        SegmentNode sg;
                        sg.id = id;
                        MusicNodeRaw m = musicNode(s, ctx);
                        sg.parent = m.base.parent;
                        sg.volumeDb = m.base.volumeDb;
                        sg.tracks = m.children;
                        sg.durationMs = s.f64();
                        uint32_t n = s.u32();
                        bool hasEntry = false, hasExit = false;
                        std::vector<double> user;
                        for (uint32_t k = 0; k < n; ++k) {
                            uint32_t mid = s.u32();
                            double pos = s.f64();
                            if (ctx.version <= 136) { size_t len = s.u32(); if (len) s.skip(len); }
                            else s.stz();
                            if (mid == ENTRY_MARKER_ID) { sg.entryMs = pos; hasEntry = true; }
                            else if (mid == EXIT_MARKER_ID) { sg.exitMs = pos; hasExit = true; }
                            else user.push_back(pos);
                        }
                        if (!hasEntry && !user.empty()) { sg.entryMs = user.front(); user.erase(user.begin()); hasEntry = true; }
                        if (!hasExit && !user.empty()) { sg.exitMs = user.back(); user.pop_back(); hasExit = true; }
                        if (!hasEntry) sg.entryMs = 0;
                        if (!hasExit) sg.exitMs = sg.durationMs;
                        sg.markersMs = user;
                        meters_[id] = {true, m.meter, m.override_, m.base.parent};
                        g_.segments[id] = std::move(sg);
                    } else if (kind == K_TRACK) {
                        uint32_t v = ctx.version;
                        TrackNode tr;
                        tr.id = id;
                        if (v <= 152) s.u8();
                        uint32_t ns = s.u32();
                        for (uint32_t k = 0; k < ns; ++k) {
                            uint32_t plugin = s.u32();
                            s.u8();
                            uint32_t source = s.u32();
                            if (v <= 112) throw ParseError("old track layout");
                            if (v > 150) s.u32();
                            s.u32(); s.u8();
                            uint32_t ptype = plugin & 0x0F;
                            bool hasParam = v <= 126 ? (ptype == 2 || ptype == 5) : ptype == 2;
                            if (hasParam && plugin != 0 && plugin != 0xFFFFFFFFu) { size_t psz = s.u32(); s.skip(psz); }
                            info.trackMedia.push_back(source);
                        }
                        if (v > 152) s.u8();
                        uint32_t nclips = s.u32();
                        for (uint32_t k = 0; k < nclips; ++k) {
                            Clip cl;
                            cl.subtrack = s.u32();
                            cl.wem = s.u32();
                            if (v > 150) s.u32();
                            if (v > 132) s.u32();
                            cl.playAtMs = s.f64();
                            cl.beginTrimMs = s.f64();
                            cl.endTrimMs = s.f64();
                            cl.srcDurationMs = s.f64();
                            tr.clips.push_back(cl);
                            info.trackMedia.push_back(cl.wem);
                        }
                        if (nclips) tr.subtracks = std::max<uint32_t>(1, s.u32());
                        uint32_t na = s.u32();
                        for (uint32_t k = 0; k < na; ++k) {
                            uint32_t clip = s.u32(), type = s.u32(), np = s.u32();
                            Automation au;
                            bool keep = type == 0 || type == 3 || type == 4;
                            au.kind = type == 0 ? AutoKind::Volume : type == 3 ? AutoKind::FadeIn : AutoKind::FadeOut;
                            for (uint32_t q = 0; q < np; ++q) {
                                float from = s.f32(), to = s.f32();
                                uint32_t interp = s.u32();
                                au.points.push_back({from, to, curveFromWwise(interp == 0xFFFFFFFFu ? -1 : (int64_t)interp)});
                            }
                            if (keep && clip < tr.clips.size()) tr.clips[clip].automations.push_back(au);
                        }
                        NodeBase nb = nodeBase(s, ctx);
                        tr.volumeDb = nb.volumeDb;
                        uint8_t type = s.u8();
                        tr.kind = type == 1 ? TrackKind::Random : type == 2 ? TrackKind::Sequence : type == 3 ? TrackKind::Switch : TrackKind::Normal;
                        if (type == 3) {
                            s.u8();
                            tr.hasSwitch = true;
                            tr.switchGroup = s.u32();
                            tr.switchDefault = s.u32();
                            uint32_t n = s.u32();
                            for (uint32_t q = 0; q < n; ++q) tr.switchAssoc.push_back(s.u32());
                            fade(s); s.u32(); s.u32(); fade(s);
                        }
                        s.i32();
                        g_.tracks[id] = std::move(tr);
                    }
                } catch (const ParseError &) {
                    info.failedObjects++;
                }
            }
        }
    }
    for (auto &e : events) {
        EventDef ev;
        ev.id = e.first;
        for (uint32_t a : e.second) {
            auto it = actions.find(a);
            if (it != actions.end()) ev.actions.push_back(it->second);
        }
        g_.events[e.first] = std::move(ev);
    }
    return info;
}

Meter GraphBuilder::resolve(NodeId id, int depth) const {
    auto it = meters_.find(id);
    if (it == meters_.end()) return Meter();
    const RawMeter &rm = it->second;
    bool parentKnown = rm.parent != 0 && meters_.count(rm.parent);
    if ((rm.override_ || rm.parent == 0 || !parentKnown || depth > 32) && rm.has) return rm.m;
    if (parentKnown && depth <= 32) return resolve(rm.parent, depth + 1);
    return rm.has ? rm.m : Meter();
}

MusicGraph GraphBuilder::finish() {
    for (auto &s : g_.switches) s.second.meter = resolve(s.first, 0);
    for (auto &p : g_.playlists) p.second.meter = resolve(p.first, 0);
    for (auto &s : g_.segments) s.second.meter = resolve(s.first, 0);
    meters_.clear();
    return std::move(g_);
}

/* ---- MusicGraph helpers ---- */
NodeId MusicGraph::parent(NodeId id) const {
    if (auto s = seg(id)) return s->parent;
    if (auto p = pl(id)) return p->parent;
    if (auto w = sw(id)) return w->parent;
    return 0;
}
double MusicGraph::volumeDb(NodeId id) const {
    if (auto s = seg(id)) return s->volumeDb;
    if (auto p = pl(id)) return p->volumeDb;
    if (auto w = sw(id)) return w->volumeDb;
    return 0;
}
std::vector<NodeId> MusicGraph::ancestors(NodeId id) const {
    std::vector<NodeId> out;
    while (kind(id) != NodeKind::None) {
        NodeId p = parent(id);
        if (p == 0 || std::find(out.begin(), out.end(), p) != out.end() || out.size() > 64) break;
        out.push_back(p);
        id = p;
    }
    return out;
}
bool MusicGraph::isSelfOrAncestor(NodeId anc, NodeId id) const {
    if (anc == id) return true;
    auto a = ancestors(id);
    return std::find(a.begin(), a.end(), anc) != a.end();
}
std::vector<uint32_t> MusicGraph::reachableMedia(NodeId root) const {
    std::vector<NodeId> stack{root};
    std::unordered_map<NodeId, bool> seen;
    std::vector<uint32_t> media;
    std::function<void(const PlItem &)> walk;
    while (!stack.empty()) {
        NodeId id = stack.back();
        stack.pop_back();
        if (seen[id]) continue;
        seen[id] = true;
        if (auto s = sw(id)) {
            for (auto &p : s->paths) stack.push_back(p.second);
            for (auto &r : s->rules) if (r.hasTransition) stack.push_back(r.transition.segment);
        } else if (auto p = pl(id)) {
            walk = [&](const PlItem &it) { if (it.segment) stack.push_back(it.segment); for (auto &c : it.children) walk(c); };
            walk(p->root);
            for (auto &r : p->rules) if (r.hasTransition) stack.push_back(r.transition.segment);
        } else if (auto g = seg(id)) {
            for (NodeId t : g->tracks) {
                auto it = tracks.find(t);
                if (it != tracks.end()) for (auto &c : it->second.clips) media.push_back(c.wem);
            }
        }
    }
    std::sort(media.begin(), media.end());
    media.erase(std::unique(media.begin(), media.end()), media.end());
    return media;
}

} // namespace dm
