/* Dynamic music: scheduler (port of DoomMusic music-engine engine.rs,
   mixer.rs, playlist.rs). Comments refer to Wwise behaviour as DoomMusic
   documents it. */
#include "dm_engine.h"
#include "dm_util.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace dm {

namespace {
const int64_t CUT_RAMP = 240; /* 5 ms anti-click when a clip is entered/left off its edge */
const int64_t EDGE_RAMP = 96; /* 2 ms de-click at every clip's own edges */
const double FORCE_SRC_FADE_MS = 300, FORCE_DST_FADE_MS = 200;
}

/* ------------------------------------------------------------------ Rng */
uint64_t Rng::below(uint64_t n) {
    if (!n) return 0;
#if defined(_MSC_VER) && !defined(__clang__)
    uint64_t hi;
    _umul128(next(), n, &hi);
    return hi;
#else
    return (uint64_t)(((unsigned __int128)next() * n) >> 64);
#endif
}
size_t Rng::weighted(const std::vector<uint64_t> &w) {
    uint64_t total = 0;
    for (uint64_t x : w) total += x;
    if (!total) return (size_t)below(w.size());
    uint64_t r = below(total);
    for (size_t i = 0; i < w.size(); ++i) {
        if (r < w[i]) return i;
        r -= w[i];
    }
    return w.size() - 1;
}

/* ------------------------------------------------------------------ playlist */
PlaylistIter::State PlaylistIter::make(const PlItem &it) {
    State s;
    for (auto &c : it.children) s.children.push_back(make(c));
    return s;
}
PlaylistIter::PlaylistIter(std::shared_ptr<const PlItem> root) : root_(std::move(root)) { state_ = make(*root_); }
PlaylistIter PlaylistIter::single(NodeId seg) {
    auto it = std::make_shared<PlItem>();
    it->segment = seg;
    it->kind = PlKind::Leaf;
    it->loopCount = 1;
    it->weight = 1;
    return PlaylistIter(it);
}
NodeId PlaylistIter::next(Rng &rng) {
    if (finished_ || !root_) return 0;
    NodeId r = nextIn(*root_, state_, rng, 0);
    if (!r) finished_ = true;
    return r;
}
size_t PlaylistIter::pickRandom(const PlItem &it, const State &st, Rng &rng) {
    size_t n = it.children.size();
    size_t avoid = std::min<size_t>(it.avoidRepeat, n ? n - 1 : 0);
    std::vector<size_t> recent;
    for (auto i = st.history.rbegin(); i != st.history.rend() && recent.size() < avoid; ++i) recent.push_back(*i);
    std::vector<uint64_t> w(n);
    bool any = false;
    for (size_t i = 0; i < n; ++i) {
        bool r = std::find(recent.begin(), recent.end(), i) != recent.end();
        w[i] = r ? 0 : std::max<uint64_t>(it.children[i].weight, 1);
        any |= w[i] != 0;
    }
    return any ? rng.weighted(w) : (size_t)rng.below(n);
}
static void remember(std::deque<size_t> &h, size_t i, size_t keep) {
    h.push_back(i);
    while (h.size() > std::max<size_t>(keep, 1)) h.pop_front();
}
void PlaylistIter::buildLoop(const PlItem &it, State &st, Rng &rng) {
    size_t n = it.children.size();
    st.queue.clear();
    if (!n) return;
    switch (it.kind) {
    case PlKind::ContinuousSequence:
    case PlKind::Leaf:
        for (size_t i = 0; i < n; ++i) st.queue.push_back(i);
        break;
    case PlKind::StepSequence:
        st.queue.push_back(st.step % n);
        st.step = (st.step + 1) % n;
        break;
    case PlKind::StepRandom: {
        size_t i = pickRandom(it, st, rng);
        remember(st.history, i, it.avoidRepeat);
        st.queue.push_back(i);
        break;
    }
    case PlKind::ContinuousRandom:
        if (it.shuffle) {
            std::vector<size_t> order(n);
            for (size_t i = 0; i < n; ++i) order[i] = i;
            for (size_t i = n - 1; i >= 1; --i) std::swap(order[i], order[(size_t)rng.below(i + 1)]);
            if (n > 1 && !st.history.empty() && st.history.back() == order.front()) std::swap(order[0], order[n - 1]);
            for (size_t i : order) remember(st.history, i, it.avoidRepeat);
            for (size_t i : order) st.queue.push_back(i);
        } else {
            for (size_t k = 0; k < n; ++k) {
                size_t i = pickRandom(it, st, rng);
                remember(st.history, i, it.avoidRepeat);
                st.queue.push_back(i);
            }
        }
        break;
    }
}
NodeId PlaylistIter::nextIn(const PlItem &it, State &st, Rng &rng, int depth) {
    if (depth > 64) return 0;
    if (it.kind == PlKind::Leaf || it.children.empty()) {
        if (!it.segment) return 0;
        if (it.loopCount == 0 || st.loops < it.loopCount) {
            st.loops++;
            return it.segment;
        }
        st.reset();
        return 0;
    }
    int idle = 0;
    for (;;) {
        if (st.current < 0) {
            if (st.queue.empty()) {
                if ((it.loopCount != 0 && st.loops >= it.loopCount) || idle >= 2) {
                    st.reset();
                    return 0;
                }
                st.loops++;
                idle++;
                buildLoop(it, st, rng);
            }
            if (st.queue.empty()) continue;
            st.current = (long)st.queue.front();
            st.queue.pop_front();
        }
        size_t ci = (size_t)st.current;
        NodeId s = nextIn(it.children[ci], st.children[ci], rng, depth + 1);
        if (s) return s;
        st.current = -1;
    }
}

/* ------------------------------------------------------------------ mixing helpers */
float Engine::Ramp::gain(int64_t t) const {
    double x;
    if (len <= 0) x = t >= start ? 1 : 0;
    else { x = (double)(t - start) / (double)len; x = x < 0 ? 0 : x > 1 ? 1 : x; }
    return (float)(rising ? curveFadeIn(curve, x) : curveFadeOut(curve, x));
}
float Engine::AutoEnv::gain(int64_t t) const {
    double v;
    if (points.empty()) v = 1;
    else if (t <= points.front().t) v = points.front().v;
    else if (t >= points.back().t) v = points.back().v;
    else {
        size_t i = 0;
        while (i + 1 < points.size() && points[i + 1].t <= t) ++i;
        const P &a = points[i], &b = points[i + 1];
        v = (a.c == Curve::Constant || b.t <= a.t) ? a.v : curveInterp(a.c, a.v, b.v, (double)(t - a.t) / (double)(b.t - a.t));
    }
    double g = volume ? v + 1 : v; /* volume automation is -1..0..1 relative, fades 0..1 */
    return (float)(g < 0 ? 0 : g);
}
uint64_t Engine::Voice::firstSrcFrame(int64_t instStart) const {
    int64_t vs = std::max(instStart, clipStart);
    int64_t r = (vs - srcOrigin) % srcLen;
    if (r < 0) r += srcLen;
    return (uint64_t)r;
}
int64_t Engine::Instance::soundingEnd() const { return end < naturalEnd ? end + CUT_RAMP : std::max(naturalEnd, end); }

/* ------------------------------------------------------------------ engine */
Engine::Engine(std::shared_ptr<const MusicGraph> graph, std::shared_ptr<Decoder> decoder, EngineConfig cfg)
    : g_(std::move(graph)), dec_(std::move(decoder)), cfg_(cfg), rng_(cfg.seed) {}
Engine::~Engine() {}

void Engine::setStates(const std::vector<std::pair<uint32_t, uint32_t>> &pairs) {
    for (auto &p : pairs) states_[p.first] = p.second;
    if (root_ && !pairs.empty()) reevaluate();
}

bool Engine::postEvent(uint32_t event) {
    const EventDef *ev = g_->event(event);
    if (!ev) return false;
    std::vector<std::pair<uint32_t, uint32_t>> sets;
    for (auto &a : ev->actions)
        if (a.kind == ActionKind::SetState || a.kind == ActionKind::SetSwitch) sets.push_back({a.group, a.value});
    setStates(sets);
    for (auto &a : ev->actions)
        if (a.kind == ActionKind::Stop && root_ && (g_->isSelfOrAncestor(a.target, root_) || g_->isSelfOrAncestor(root_, a.target))) stop(cfg_.stopFadeMs);
    for (auto &a : ev->actions)
        if (a.kind == ActionKind::Play && g_->kind(a.target) != NodeKind::None && root_ != a.target) switchRoot(a.target, cfg_.stopFadeMs);
    return true;
}

void Engine::switchRoot(NodeId root, double fadeMs) {
    if (root_ || !instances_.empty()) fadeOutAll(fadeMs);
    ctx_.reset();
    pending_.reset();
    root_ = root;
    path_.clear();
    reevaluate();
}

void Engine::stop(double fadeMs) {
    fadeOutAll(fadeMs);
    ctx_.reset();
    pending_.reset();
    root_ = 0;
    path_.clear();
}

void Engine::fadeOutAll(double fadeMs) {
    int64_t len = msToSamples(fadeMs);
    for (auto &i : instances_) {
        if (i->soundingEnd() <= now_) continue;
        if (len > 0) i->ramps.push_back({now_, len, false, Curve::Linear});
        int64_t e = std::max(now_ + len, std::max(now_, i->start));
        if (e < i->end) i->end = e;
        i->chain = false;
    }
}

std::vector<NodeId> Engine::resolvePath(NodeId root) const {
    std::vector<NodeId> path{root};
    NodeId node = root;
    for (int d = 0; d < 16; ++d) {
        const SwitchNode *sw = g_->sw(node);
        if (!sw) break;
        std::vector<uint32_t> values;
        for (auto &a : sw->args) values.push_back(state(a.group));
        bool found = false;
        std::vector<bool> bestExact;
        NodeId best = 0;
        for (auto &p : sw->paths) {
            const auto &keys = p.first;
            if (keys.size() > std::max<size_t>(values.size(), 1)) continue;
            bool ok = true;
            std::vector<bool> exact;
            for (size_t i = 0; i < keys.size(); ++i) {
                uint32_t v = i < values.size() ? values[i] : 0;
                if (keys[i] == v && keys[i] != 0) exact.push_back(true);
                else if (keys[i] == 0) exact.push_back(false);
                else { ok = false; break; }
            }
            if (ok && (!found || exact > bestExact)) { found = true; bestExact = exact; best = p.second; }
        }
        if (!found) break;
        path.push_back(best);
        node = best;
    }
    return path;
}

void Engine::reevaluate() {
    if (!root_) return;
    std::vector<NodeId> newPath = resolvePath(root_);
    NodeId leaf = newPath.back();
    NodeKind k = g_->kind(leaf);
    if (k == NodeKind::Switch || k == NodeKind::None) leaf = 0;
    const std::vector<NodeId> &target = pending_ ? pending_->toPath : path_;
    if (newPath == target) return;
    if (newPath == path_ && ctx_) {
        if (pending_) {
            pending_.reset();
            if (g_debug) log("transition cancelled (state returned to current)");
        }
        return;
    }
    if (pending_) {
        pending_.reset();
        if (g_debug) log("transition superseded");
    }
    planTransition(std::move(newPath), leaf);
}

bool Engine::findRule(NodeId owner, NodeId src, NodeId dst, Rule &out) const {
    const std::vector<Rule> *rules = nullptr;
    if (auto s = g_->sw(owner)) rules = &s->rules;
    else if (auto p = g_->pl(owner)) rules = &p->rules;
    if (!rules || rules->empty()) return false;
    std::vector<NodeId> srcChain, dstChain;
    if (src) { srcChain.push_back(src); auto a = g_->ancestors(src); srcChain.insert(srcChain.end(), a.begin(), a.end()); }
    if (dst) { dstChain.push_back(dst); auto a = g_->ancestors(dst); dstChain.insert(dstChain.end(), a.begin(), a.end()); }
    auto score = [](const std::vector<int64_t> &ids, const std::vector<NodeId> &chain, bool none, int64_t &best) {
        bool any = false;
        for (int64_t id : ids) {
            int64_t s;
            if (id == -1) s = 0;
            else if (id == 0) { if (!none) continue; s = 100; }
            else {
                auto it = std::find(chain.begin(), chain.end(), (NodeId)id);
                if (it == chain.end()) continue;
                s = 100 - (int64_t)(it - chain.begin());
            }
            if (!any || s > best) best = s;
            any = true;
        }
        return any;
    };
    const Rule *bestRule = nullptr;
    std::tuple<int64_t, int64_t, size_t> bestKey;
    for (size_t i = 0; i < rules->size(); ++i) {
        const Rule &r = (*rules)[i];
        int64_t ss, ds;
        if (!score(r.src, srcChain, src == 0, ss) || !score(r.dst, dstChain, dst == 0, ds)) continue;
        auto key = std::make_tuple(ss, ds, i);
        if (!bestRule || key > bestKey) { bestKey = key; bestRule = &r; }
    }
    out = bestRule ? *bestRule : rules->front();
    return true;
}

std::vector<Engine::Instance *> Engine::chainInstances() {
    std::vector<Instance *> v;
    if (!ctx_) return v;
    for (auto &i : instances_) if (i->ctx == ctx_->id && i->chain) v.push_back(i.get());
    std::sort(v.begin(), v.end(), [](Instance *a, Instance *b) { return a->entry < b->entry; });
    return v;
}

int64_t Engine::findSyncPoint(Sync sync, int64_t lead, uint64_t *gridUid) {
    int64_t tMin = now_ + msToSamples(cfg_.minLatencyMs) + std::max<int64_t>(lead, 0);
    auto chain = chainInstances();
    for (Instance *i : chain)
        if (i->start <= now_ && i->entry > now_) tMin = std::max(tMin, i->entry + 1);
    for (Instance *i : chain) {
        if (i->exit < tMin || i->end <= i->start) continue;
        int64_t from = std::max(tMin, i->entry);
        auto grid = [&](double originMs, double stepMs, int64_t &out) -> bool {
            if (stepMs <= 0) return false;
            double relMs = (double)(from - i->entry) * 1000.0 / ENGINE_RATE - originMs;
            double k = std::max(0.0, std::ceil(relMs / stepMs - 1e-9));
            int64_t p = i->entry + msToSamples(originMs + k * stepMs);
            if (p > i->exit) return false;
            out = p;
            return true;
        };
        int64_t p = i->exit;
        bool ok = false;
        switch (sync) {
        case Sync::Immediate: p = from; ok = true; break;
        case Sync::NextBeat: ok = grid(0, i->meter.beatMs(), p); break;
        case Sync::NextBar: ok = grid(0, i->meter.barMs(), p); break;
        case Sync::NextGrid: ok = grid(i->meter.gridOffsetMs, i->meter.gridPeriodMs, p); break;
        case Sync::NextMarker:
        case Sync::NextUserMarker: {
            int64_t best = INT64_MAX;
            for (int64_t m : i->userMarkers) if (m >= from && m <= i->exit && m < best) best = m;
            if (best != INT64_MAX) { p = best; ok = true; }
            break;
        }
        default: break;
        }
        if (!ok) p = i->exit; /* the exit cue is always a valid sync point */
        if (gridUid) *gridUid = i->uid;
        return p;
    }
    if (gridUid) *gridUid = 0;
    return tMin;
}

int64_t Engine::firstDstPreentry(const Rule &rule, NodeId first) const {
    if (rule.hasTransition) {
        if (auto ts = g_->seg(rule.transition.segment)) return rule.transition.playPreEntry ? msToSamples(ts->entryMs) : 0;
    }
    if (first && rule.playPreEntry) {
        if (auto s = g_->seg(first)) return msToSamples(s->entryMs);
    }
    return 0;
}

Engine::Instance *Engine::byUid(uint64_t uid) {
    for (auto &i : instances_) if (i->uid == uid) return i.get();
    return nullptr;
}

Engine::Instance *Engine::currentMain() {
    if (!ctx_) return nullptr;
    Instance *started = nullptr, *firstSched = nullptr;
    for (auto &up : instances_) {
        Instance *i = up.get();
        if (i->ctx != ctx_->id || !i->chain || i->end <= i->start) continue;
        if (i->start <= now_) { if (!started || i->entry > started->entry) started = i; }
        if (!firstSched || i->entry < firstSched->entry) firstSched = i;
    }
    return started ? started : firstSched;
}

void Engine::planTransition(std::vector<NodeId> newPath, NodeId leaf) {
    size_t common = 0;
    while (common < newPath.size() && common < path_.size() && newPath[common] == path_[common]) ++common;
    NodeId owner;
    if (common == 0) {
        owner = newPath[0];
        for (auto it = newPath.rbegin(); it != newPath.rend(); ++it) if (g_->kind(*it) == NodeKind::Switch) { owner = *it; break; }
    } else owner = newPath[common - 1];
    Instance *srcInst = currentMain();
    NodeId srcSeg = srcInst ? srcInst->seg : 0;
    NodeId dstNode = common < newPath.size() ? newPath[common] : leaf;
    Rule rule;
    if (!findRule(owner, srcSeg, dstNode, rule)) { rule = Rule::defaultSequence(); rule.sync = Sync::Immediate; }
    Rng rng(rng_.next());
    PlaylistIter iter;
    NodeId rulesOwner = 0;
    if (leaf) {
        if (auto p = g_->pl(leaf)) {
            iter = PlaylistIter(std::shared_ptr<const PlItem>(g_, &p->root));
            rulesOwner = p->id;
        } else if (g_->seg(leaf)) {
            iter = PlaylistIter::single(leaf);
        }
    }
    NodeId first = leaf ? iter.next(rng) : 0;
    int64_t lead = firstDstPreentry(rule, first);
    int64_t sync;
    uint64_t gridUid = 0;
    if (srcSeg) {
        sync = findSyncPoint(rule.sync, lead, &gridUid);
        if (!gridUid) sync = findSyncPoint(rule.sync, 0, &gridUid);
    } else {
        sync = now_ + msToSamples(cfg_.startLatencyMs) + lead;
    }
    int64_t pre = firstDstPreentry(rule, first);
    int64_t commitAt = sync - pre;
    if (srcSeg && rule.srcFade.active()) commitAt = std::min(commitAt, sync + msToSamples(rule.srcFade.offsetMs - rule.srcFade.ms));
    if (rule.dstFade.active()) commitAt = std::min(commitAt, sync + msToSamples(rule.dstFade.offsetMs));
    if (g_debug)
        log("transition planned: %u -> %u (%s, rule %d) at +%.2fs", srcSeg, leaf, syncName(rule.sync), rule.index == (size_t)-1 ? -1 : (int)rule.index,
            samplesToS(sync - now_));
    auto p = std::make_unique<Pending>();
    p->sync = sync;
    p->commitAt = commitAt;
    p->rule = rule;
    p->toPath = std::move(newPath);
    p->leaf = leaf;
    p->rulesOwner = rulesOwner;
    p->first = first;
    p->iter = iter;
    p->rng = rng;
    pending_ = std::move(p);
}

bool Engine::forcePending(ForceSync mode) {
    if (!pending_ || !ctx_) return false;
    Rule rule = pending_->rule;
    NodeId first = pending_->first;
    int64_t oldSync = pending_->sync;
    Sync st = mode == ForceSync::NextBar ? Sync::NextBar : mode == ForceSync::NextBeat ? Sync::NextBeat : Sync::Immediate;
    if (mode == ForceSync::Now) {
        rule.hasTransition = false;
        rule.playPreEntry = false;
        rule.playPostExit = false;
        rule.srcFade = {FORCE_SRC_FADE_MS, FORCE_SRC_FADE_MS, Curve::Linear};
        rule.dstFade = {FORCE_DST_FADE_MS, 0, Curve::Linear};
    }
    rule.sync = st;
    uint64_t gridUid = 0;
    int64_t lead = firstDstPreentry(rule, first);
    int64_t sync = findSyncPoint(st, lead, &gridUid);
    if (!gridUid) sync = findSyncPoint(st, 0, &gridUid);
    if (sync >= oldSync) return mode != ForceSync::Now || sync == oldSync;
    int64_t pre = firstDstPreentry(rule, first);
    if (sync - pre < now_) {
        rule.playPreEntry = false;
        rule.transition.playPreEntry = false;
        pre = firstDstPreentry(rule, first);
        if (sync - pre < now_) sync = findSyncPoint(st, 0, &gridUid);
    }
    int64_t commitAt = sync - pre;
    if (rule.srcFade.active()) commitAt = std::min(commitAt, sync + msToSamples(rule.srcFade.offsetMs - rule.srcFade.ms));
    if (rule.dstFade.active()) commitAt = std::min(commitAt, sync + msToSamples(rule.dstFade.offsetMs));
    pending_->sync = sync;
    pending_->commitAt = commitAt;
    pending_->rule = rule;
    if (g_debug) log("transition forced (%s): %.2fs -> %.2fs", syncName(st), samplesToS(oldSync - now_), samplesToS(sync - now_));
    return true;
}

void Engine::applySourceExit(uint64_t uid, int64_t s, const Fade &fade, bool postExit) {
    Instance *inst = byUid(uid);
    if (!inst) return;
    bool atExit = s >= inst->exit;
    int64_t end = (atExit && postExit) ? inst->naturalEnd : s;
    if (fade.active()) {
        int64_t fs = s + msToSamples(fade.offsetMs - fade.ms);
        int64_t len = msToSamples(fade.ms);
        inst->ramps.push_back({fs, len, false, fade.curve});
        end = (atExit && postExit) ? std::min(end, fs + len) : std::max(fs + len, s);
    } else if (fade.offsetMs > 0 && atExit && postExit) {
        end = std::min(end, s + msToSamples(fade.offsetMs));
    }
    end = std::max(end, now_);
    if (end < inst->end) inst->end = end;
}

uint64_t Engine::spawn(NodeId segId, int64_t entryAt, bool playPreEntry, uint64_t ctx, bool chain, const char *reason) {
    const SegmentNode *s = g_->seg(segId);
    if (!s) return 0;
    int64_t t0 = entryAt - msToSamples(s->entryMs);
    int64_t start = std::max(playPreEntry ? t0 : entryAt, now_);
    auto inst = std::make_unique<Instance>();
    inst->uid = nextUid_++;
    for (NodeId tid : s->tracks) {
        auto it = g_->tracks.find(tid);
        if (it == g_->tracks.end()) continue;
        const TrackNode &tr = it->second;
        long pick = -1;
        if (tr.kind == TrackKind::Random) pick = (long)rng_.below(tr.subtracks);
        else if (tr.kind == TrackKind::Sequence) { uint32_t &c = trackSeq_[tr.id]; pick = (long)(c % tr.subtracks); c++; }
        else if (tr.kind == TrackKind::Switch && tr.hasSwitch) {
            /* DoomMusic crossfades switch-track stems as layers; here the stem
               matching the group's current value (or the default) plays. */
            uint32_t v = state(tr.switchGroup);
            if (!v) v = tr.switchDefault;
            pick = 0;
            for (size_t k = 0; k < tr.switchAssoc.size(); ++k) if (tr.switchAssoc[k] == v) { pick = (long)k; break; }
        }
        for (const Clip &c : tr.clips) {
            if (pick >= 0 && (long)c.subtrack != pick) continue;
            int64_t cs = t0 + msToSamples(c.windowStart());
            int64_t ce = t0 + msToSamples(c.windowEnd());
            int64_t srcLen = msToSamples(c.srcDurationMs);
            if (ce <= cs || srcLen <= 0) continue;
            auto v = std::make_unique<Voice>();
            v->wem = c.wem;
            v->clipStart = cs;
            v->clipEnd = ce;
            v->srcOrigin = t0 + msToSamples(c.playAtMs);
            v->srcLen = srcLen;
            v->gain = dbToGain(tr.volumeDb);
            for (auto &au : c.automations) {
                AutoEnv e;
                e.volume = au.kind == AutoKind::Volume;
                for (auto &p : au.points) e.points.push_back({cs + (int64_t)std::llround(p.t * ENGINE_RATE), p.v, p.c});
                v->autos.push_back(std::move(e));
            }
            inst->voices.push_back(std::move(v));
        }
    }
    /* open media now (the voice starts lookahead + ring buffer later) */
    for (auto &v : inst->voices) {
        if (std::max(start, v->clipStart) >= v->clipEnd) continue;
        std::string err;
        v->stream = dec_->open(v->wem, err);
        if (!v->stream) {
            v->failed = true;
            errors_++;
            lastError_ = "media " + std::to_string(v->wem) + ": " + err;
            if (errors_ <= 5 || g_debug) log("%s", lastError_.c_str());
            continue;
        }
        uint64_t first = v->firstSrcFrame(start);
        if (first < v->stream->totalFrames && first != v->stream->position()) v->stream->seek(first);
    }
    double vol = s->volumeDb;
    for (NodeId a : g_->ancestors(segId)) vol += g_->volumeDb(a);
    inst->seg = segId;
    inst->ctx = ctx;
    inst->chain = chain;
    inst->t0 = t0;
    inst->start = start;
    inst->end = t0 + msToSamples(s->durationMs);
    inst->entry = entryAt;
    inst->exit = t0 + msToSamples(s->exitMs);
    inst->naturalEnd = t0 + msToSamples(s->durationMs);
    inst->gain = dbToGain(vol);
    inst->meter = s->meter;
    for (double m : s->markersMs) inst->userMarkers.push_back(t0 + msToSamples(m));
    segmentsStarted_++;
    if (g_debug)
        log("segment %u (%s) entry +%.2fs len %.1fs tempo %.1f voices %zu", segId, reason, samplesToS(entryAt - now_), s->durationMs / 1000.0,
            s->meter.tempo, inst->voices.size());
    uint64_t uid = inst->uid;
    instances_.push_back(std::move(inst));
    return uid;
}

uint64_t Engine::spawnDestination(int64_t s, const Rule &rule, NodeId seg, uint64_t ctx, const char *reason) {
    int64_t entry = s;
    uint64_t fadeTarget = 0;
    if (rule.hasTransition) {
        if (const SegmentNode *ts = g_->seg(rule.transition.segment)) {
            const TransitionObject tr = rule.transition;
            double tEntry = ts->entryMs, tExit = ts->exitMs;
            uint64_t tu = spawn(tr.segment, s, tr.playPreEntry, ctx, true, "transition-segment");
            if (tu) {
                int64_t texit = s + msToSamples(tExit - tEntry);
                if (tr.fadeIn.active()) byUid(tu)->ramps.push_back({s + msToSamples(tr.fadeIn.offsetMs), msToSamples(tr.fadeIn.ms), true, tr.fadeIn.curve});
                fadeTarget = tu;
                applySourceExit(tu, texit, tr.fadeOut, tr.playPostExit);
                entry = texit;
            }
        }
    }
    uint64_t du = spawn(seg, entry, rule.playPreEntry, ctx, true, reason);
    if (!du) return 0;
    uint64_t ft = fadeTarget ? fadeTarget : du;
    if (rule.dstFade.active())
        if (Instance *i = byUid(ft)) i->ramps.push_back({s + msToSamples(rule.dstFade.offsetMs), msToSamples(rule.dstFade.ms), true, rule.dstFade.curve});
    return du;
}

void Engine::commitPending() {
    std::unique_ptr<Pending> p = std::move(pending_);
    if (!p) return;
    int64_t s = p->sync;
    if (ctx_) {
        uint64_t oldId = ctx_->id;
        ctx_.reset();
        std::vector<uint64_t> dropped;
        for (auto &i : instances_)
            if (i->ctx == oldId && i->chain && i->entry >= s) {
                if (i->start > now_) dropped.push_back(i->uid);
                else i->end = std::min(i->end, std::max(now_, i->start));
            }
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [&](const std::unique_ptr<Instance> &i) { return std::find(dropped.begin(), dropped.end(), i->uid) != dropped.end(); }),
                         instances_.end());
        Instance *main = nullptr;
        for (auto &i : instances_)
            if (i->ctx == oldId && i->chain && i->entry <= s && s <= i->exit && (!main || i->entry > main->entry)) main = i.get();
        uint64_t mainUid = main ? main->uid : 0;
        if (main) applySourceExit(mainUid, s, p->rule.srcFade, p->rule.playPostExit);
        if (p->rule.srcFade.active()) {
            int64_t fs = s + msToSamples(p->rule.srcFade.offsetMs - p->rule.srcFade.ms);
            int64_t len = msToSamples(p->rule.srcFade.ms);
            for (auto &i : instances_)
                if (i->ctx == oldId && i->uid != mainUid && i->soundingEnd() > fs) {
                    i->ramps.push_back({fs, len, false, p->rule.srcFade.curve});
                    i->end = std::min(i->end, std::max(fs + len, now_));
                }
        }
    }
    if (g_debug) log("transition committed at +%.2fs -> leaf %u", samplesToS(s - now_), p->leaf);
    path_ = p->toPath;
    if (!p->leaf) return;
    auto ctx = std::make_unique<Context>();
    ctx->id = nextUid_++;
    ctx->leaf = p->leaf;
    ctx->rulesOwner = p->rulesOwner;
    ctx->iter = p->iter;
    ctx->rng = p->rng;
    uint64_t id = ctx->id;
    ctx_ = std::move(ctx);
    if (p->first) ctx_->last = spawnDestination(s, p->rule, p->first, id, "transition");
}

void Engine::update(int64_t horizon) {
    if (pending_ && pending_->commitAt <= horizon) commitPending();
    for (int guard = 0; guard < 64; ++guard) {
        if (!ctx_ || !ctx_->last) break;
        Instance *last = byUid(ctx_->last);
        if (!last) { ctx_->last = 0; break; }
        NodeId lastSeg = last->seg;
        int64_t lastExit = last->exit;
        if (pending_ && pending_->sync <= lastExit) break;
        if (!ctx_->hasPeek) {
            PlaylistIter it = ctx_->iter;
            Rng rng = ctx_->rng;
            NodeId seg = it.next(rng);
            if (!seg) {
                if (!ctx_->endedLogged) { ctx_->endedLogged = true; if (g_debug) log("playlist %u ended", ctx_->leaf); }
                break;
            }
            ctx_->peek = {seg, it, rng};
            ctx_->hasPeek = true;
        }
        NodeId next = ctx_->peek.seg;
        Rule rule;
        if (!ctx_->rulesOwner || !findRule(ctx_->rulesOwner, lastSeg, next, rule)) rule = Rule::defaultSequence();
        int64_t s = lastExit;
        int64_t commitAt = s - firstDstPreentry(rule, next);
        if (rule.srcFade.active()) commitAt = std::min(commitAt, s + msToSamples(rule.srcFade.offsetMs - rule.srcFade.ms));
        if (commitAt > horizon) break;
        ctx_->iter = ctx_->peek.iter;
        ctx_->rng = ctx_->peek.rng;
        ctx_->hasPeek = false;
        uint64_t ctxId = ctx_->id;
        uint64_t lastUid = ctx_->last;
        applySourceExit(lastUid, s, rule.srcFade, rule.playPostExit);
        uint64_t nl = spawnDestination(s, rule, next, ctxId, "playlist");
        if (!ctx_) break;
        if (nl) ctx_->last = nl;
        else break;
    }
}

void Engine::mixInstance(Instance &inst, float *out, size_t n) {
    if (inst.end <= inst.start) return;
    int64_t istart = inst.start, iend = inst.end;
    for (auto &vp : inst.voices) {
        Voice &v = *vp;
        if (v.failed || !v.stream) continue;
        bool cutIn = istart > v.clipStart, cutOut = iend < v.clipEnd;
        int64_t vs = std::max(istart, v.clipStart);
        int64_t ve = cutOut ? std::min(v.clipEnd, iend + CUT_RAMP) : v.clipEnd;
        int64_t a = std::max(vs, now_), b = std::min(ve, now_ + (int64_t)n);
        if (a >= b) continue;
        PcmStream &st = *v.stream;
        int64_t edgeLen = std::max<int64_t>(1, std::min(EDGE_RAMP, (v.clipEnd - v.clipStart) / 2));
        int64_t t = a;
        while (t < b) {
            int64_t src = (t - v.srcOrigin) % v.srcLen;
            if (src < 0) src += v.srcLen;
            size_t run = (size_t)std::min<int64_t>({b - t, v.srcLen - src, 4096});
            scratch_.assign(run * 2, 0.0f);
            if ((uint64_t)src < st.totalFrames) {
                if (st.position() != (uint64_t)src && !st.seek((uint64_t)src)) { v.failed = true; errors_++; break; }
                size_t got = 0;
                while (got < run) {
                    size_t k = st.read(&scratch_[got * 2], run - got);
                    if (!k) break;
                    got += k;
                }
            }
            for (size_t i = 0; i < run; ++i) {
                int64_t tt = t + (int64_t)i;
                float g = v.gain * inst.gain;
                for (auto &r : inst.ramps) g *= r.gain(tt);
                for (auto &au : v.autos) g *= au.gain(tt);
                if (tt < v.clipStart + edgeLen) g *= (float)(tt - v.clipStart + 1) / (float)(edgeLen + 1);
                if (tt >= v.clipEnd - edgeLen) g *= (float)(v.clipEnd - tt) / (float)(edgeLen + 1);
                if (cutIn && tt < istart + CUT_RAMP) g *= (float)(tt - istart) / (float)CUT_RAMP;
                if (cutOut && tt >= iend) g *= 1.0f - (float)(tt - iend) / (float)CUT_RAMP;
                if (g <= 0) continue;
                size_t o = (size_t)(tt - now_) * 2;
                out[o] += scratch_[i * 2] * g;
                out[o + 1] += scratch_[i * 2 + 1] * g;
            }
            t += (int64_t)run;
        }
    }
}

void Engine::render(float *out, size_t frames) {
    std::fill(out, out + frames * 2, 0.0f);
    size_t done = 0;
    int64_t lookahead = msToSamples(cfg_.lookaheadMs);
    while (done < frames) {
        size_t n = std::min<size_t>(frames - done, 512);
        update(now_ + (int64_t)n + lookahead);
        for (auto &inst : instances_) mixInstance(*inst, out + done * 2, n);
        now_ += (int64_t)n;
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [&](const std::unique_ptr<Instance> &i) { return i->soundingEnd() <= now_ || i->end <= i->start; }),
                         instances_.end());
        done += n;
    }
}

double Engine::pendingInSeconds() const { return pending_ ? samplesToS(pending_->sync - now_) : 0; }
NodeId Engine::leaf() const { return ctx_ ? ctx_->leaf : 0; }
bool Engine::playing() const {
    for (auto &i : instances_) if (i->soundingEnd() > now_) return true;
    return false;
}

} // namespace dm
