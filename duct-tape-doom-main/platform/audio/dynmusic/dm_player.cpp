/* Dynamic music: the player. A music thread loads the selected game's music
   graph, picks a level of the newer game for each classic map, drives the
   scheduler (dm_engine) through the intensity ladder, renders 48 kHz blocks,
   resamples them to the mixer rate and hands them to the SDL audio callback
   through a lock-free single-producer/single-consumer ring.
   Port of DoomMusic's music-player session (play / set_state / max transition
   wait) and music-catalog level/state binding, reduced to what DOOM needs. */
#include "dynmusic.h"
#include "dm_assets.h"
#include "dm_decode.h"
#include "dm_engine.h"
#include "dm_util.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

namespace dm {
namespace {

/* ------------------------------------------------------------------ levels */

/* Levels of each newer game, in an order that suits the classic episodes
   (tech bases first, hell later). Names hash to the Wwise switch values
   (DoomMusic data/display_names.json has the titles). */
const char *const ETERNAL_LEVELS[] = {"intro_music", "cultist_base_music", "doom_hunter_music", "supergorenest_music", "samuelsbase_music",
    "mars_core_music", "gladiator_music", "slayer_city_music", "metal_hell_music", "maykr_music", "icon_music", "dlc1_oil_rig",
    "dlc1_hell_swamp_music", "dlc1_maykr_city_music", "dlc_2_spear", "dlc2_overgrown_earth_music", "dlc2_tech_hell_music"};
const char *const DARKAGES_LEVELS[] = {"m1_intro", "m2_hebeth", "m3_holy_city", "m4_siege", "m5_forge", "m6_hell", "m7_armada", "m8_terror_below",
    "m9_cosmic_realm_a", "m10_cosmic_realm_b", "m11_styx", "m12_argent_return", "m13_final_battle", "m14_hell_boss", "m16_upper_hell",
    "m17_ice_hell", "m18_cosmic_maze", "m20_bone_city", "m21_argent_dnur"};
/* DOOM (2016): start events; state changes go through the event of the same family. */
const char *const DOOM2016_LEVELS[] = {"play_mus_intro_mapstart", "play_music_resops_mapstart", "play_music_foundry_mapstart",
    "play_music_surface_mapstart", "play_music_05_argent_mapstart", "play_music_bka_mapstart", "play_music_surface_mapstart_2",
    "play_music_08_bfg_mapstart", "play_music_lazarus_mapstart", "play_music_bkb_mapstart", "play_music_11_bkc_mapstart",
    "play_mus_polar_core_mapstart", "play_music_13_titan_mapstart"};

/* State names per tier, most fitting first. */
const char *const TIER_NAMES[4][7] = {
    {"main_ambient", "mapstart", "map_start", "main_pre_combat", nullptr},
    {"main_light", "light", "main_pre_combat", "main_heavy_low", nullptr},
    {"main_heavy", "heavy", "main_heavy_high", nullptr},
    {"boss_phase1", "boss_phase_1", "boss_phase_0", "main_heavy_high", "main_heavy", "heavy", nullptr},
};

struct LevelEntry {
    std::string key;
    NodeId root = 0;
    uint32_t startEvent = 0;
    std::vector<std::pair<uint32_t, uint32_t>> path, defaults;
    uint32_t stateGroup = 0;
    uint32_t tierValue[4] = {};
    uint32_t tierEvent[4] = {};
    const char *tierName[4] = {};
    int distinct = 0;
    bool boss = false;
};

std::vector<std::pair<uint32_t, uint32_t>> subtreeDefaults(const MusicGraph &g, NodeId node, const std::vector<uint32_t> &exclude) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    std::deque<NodeId> q{node};
    std::set<NodeId> seen;
    while (!q.empty()) {
        NodeId n = q.front();
        q.pop_front();
        if (!seen.insert(n).second) continue;
        const SwitchNode *sw = g.sw(n);
        if (!sw) continue;
        for (auto &p : sw->paths) {
            for (size_t i = 0; i < sw->args.size() && i < p.first.size(); ++i) {
                uint32_t grp = sw->args[i].group, key = p.first[i];
                if (key && std::find(exclude.begin(), exclude.end(), grp) == exclude.end() &&
                    std::none_of(out.begin(), out.end(), [&](const std::pair<uint32_t, uint32_t> &e) { return e.first == grp; }))
                    out.push_back({grp, key});
            }
            q.push_back(p.second);
        }
    }
    return out;
}

void pickTiers(LevelEntry &e, const std::set<uint32_t> &values) {
    for (int t = 0; t < 4; ++t)
        for (int k = 0; TIER_NAMES[t][k]; ++k)
            if (values.count(wwiseHash(TIER_NAMES[t][k]))) {
                e.tierValue[t] = wwiseHash(TIER_NAMES[t][k]);
                e.tierName[t] = TIER_NAMES[t][k];
                break;
            }
    e.boss = e.tierName[3] && !strncmp(e.tierName[3], "boss", 4);
    /* fill gaps from the neighbours */
    if (!e.tierValue[0]) for (int t = 1; t < 4 && !e.tierValue[0]; ++t) { e.tierValue[0] = e.tierValue[t]; e.tierName[0] = e.tierName[t]; }
    for (int t = 1; t < 4; ++t) if (!e.tierValue[t]) { e.tierValue[t] = e.tierValue[t - 1]; e.tierName[t] = e.tierName[t - 1]; }
    std::set<uint32_t> d(e.tierValue, e.tierValue + 4);
    d.erase(0);
    e.distinct = (int)d.size();
}

std::vector<LevelEntry> buildLevels(const GameMusic &gm) {
    std::vector<LevelEntry> out;
    const MusicGraph &g = gm.graph;
    if (gm.game == GAME_ETERNAL || gm.game == GAME_DARKAGES) {
        bool et = gm.game == GAME_ETERNAL;
        uint32_t rootGroup = wwiseHash(et ? "music_ghost_switch" : "music_titan_switch");
        uint32_t stateGroup = wwiseHash(et ? "music_ghost_states" : "music_titan_states");
        NodeId root = 0;
        size_t most = 0;
        for (auto &s : g.switches)
            if (!s.second.args.empty() && s.second.args[0].group == rootGroup && (s.second.paths.size() > most || (s.second.paths.size() == most && s.first < root))) {
                root = s.first;
                most = s.second.paths.size();
            }
        if (!root) return out;
        const SwitchNode &rs = *g.sw(root);
        const char *const *names = et ? ETERNAL_LEVELS : DARKAGES_LEVELS;
        size_t count = et ? sizeof ETERNAL_LEVELS / sizeof *ETERNAL_LEVELS : sizeof DARKAGES_LEVELS / sizeof *DARKAGES_LEVELS;
        for (size_t i = 0; i < count; ++i) {
            uint32_t v = wwiseHash(names[i]);
            NodeId node = 0;
            for (auto &p : rs.paths) if (!p.first.empty() && p.first[0] == v) { node = p.second; break; }
            const SwitchNode *ls = g.sw(node);
            if (!ls || ls->args.empty() || ls->args[0].group != stateGroup) continue;
            LevelEntry e;
            e.key = names[i];
            e.root = root;
            e.path = {{rootGroup, v}};
            e.stateGroup = stateGroup;
            e.defaults = subtreeDefaults(g, node, {rootGroup, stateGroup});
            std::set<uint32_t> values;
            for (auto &p : ls->paths) if (!p.first.empty()) values.insert(p.first[0]);
            pickTiers(e, values);
            if (e.distinct >= 2) out.push_back(e); /* a flat ladder is no adaptive music */
        }
    } else if (gm.game == GAME_DOOM2016) {
        for (const char *name : DOOM2016_LEVELS) {
            const EventDef *ev = g.event(wwiseHash(name));
            if (!ev) continue;
            NodeId target = 0;
            for (auto &a : ev->actions) if (a.kind == ActionKind::Play && g.kind(a.target) != NodeKind::None) target = a.target;
            const SwitchNode *sw = g.sw(target);
            if (!sw || sw->args.empty()) continue;
            LevelEntry e;
            e.key = name;
            e.root = target;
            e.startEvent = ev->id;
            e.stateGroup = sw->args[0].group;
            std::set<uint32_t> values;
            for (auto &p : sw->paths) if (!p.first.empty()) values.insert(p.first[0]);
            pickTiers(e, values);
            std::string family = name;
            family = family.substr(0, family.rfind('_') + 1);
            for (int t = 0; t < 4; ++t) {
                if (!e.tierName[t]) continue;
                const EventDef *se = g.event(wwiseHash((family + e.tierName[t]).c_str()));
                if (!se) continue;
                bool sets = false, plays = false;
                for (auto &a : se->actions) {
                    if ((a.kind == ActionKind::SetState || a.kind == ActionKind::SetSwitch) && a.group == e.stateGroup && a.value == e.tierValue[t]) sets = true;
                    if (a.kind == ActionKind::Play) plays = true;
                }
                if (sets && !plays) e.tierEvent[t] = se->id;
            }
            if (e.distinct >= 2) out.push_back(e); /* a flat ladder is no adaptive music */
        }
    }
    return out;
}

/* [personal] A fixed piece of DOOM Eternal's music under the root switch: the main menu (state menu_original)
   or the end-of-level screen. want == nullptr takes the first state found. */
bool buildFixed(const GameMusic &gm, const char *level, const char *want, LevelEntry &e) {
    const MusicGraph &g = gm.graph;
    uint32_t rootGroup = wwiseHash("music_ghost_switch"), stateGroup = wwiseHash("music_ghost_states");
    NodeId root = 0;
    size_t most = 0;
    for (auto &s : g.switches)
        if (!s.second.args.empty() && s.second.args[0].group == rootGroup && (s.second.paths.size() > most || (s.second.paths.size() == most && s.first < root))) {
            root = s.first;
            most = s.second.paths.size();
        }
    if (!root) return false;
    uint32_t v = wwiseHash(level);
    NodeId node = 0;
    for (auto &p : g.sw(root)->paths) if (!p.first.empty() && p.first[0] == v) { node = p.second; break; }
    if (!node) return false;
    e = LevelEntry();
    e.key = level;
    e.root = root;
    e.path = {{rootGroup, v}};
    const SwitchNode *ls = g.sw(node);
    if (!ls || ls->args.empty() || ls->paths.empty()) { /* plays without a state switch */
        e.defaults = subtreeDefaults(g, node, {rootGroup});
        for (int t = 0; t < 4; ++t) e.tierName[t] = "(no states)";
        e.distinct = 1;
        return true;
    }
    e.stateGroup = ls->args[0].group;
    e.defaults = subtreeDefaults(g, node, {rootGroup, e.stateGroup});
    uint32_t pick = 0;
    const char *name = want ? want : "first state";
    if (want) { uint32_t h = wwiseHash(want); for (auto &p : ls->paths) if (!p.first.empty() && p.first[0] == h) pick = h; }
    if (!pick) { for (auto &p : ls->paths) if (!p.first.empty() && p.first[0]) { pick = p.first[0]; break; } if (want) name = "first state (wanted one not found)"; }
    for (int t = 0; t < 4; ++t) { e.tierValue[t] = pick; e.tierName[t] = name; }
    e.distinct = 1;
    return pick != 0;
}

/* ------------------------------------------------------------------ ring buffer */
const size_t RING_FRAMES = 65536; /* ~1.5 s at 44.1 kHz */
float g_ring[RING_FRAMES * 2];
std::atomic<uint64_t> g_ringWrite{0}, g_ringRead{0};

/* ------------------------------------------------------------------ shared state */
std::atomic<int> g_outputRate{0};
std::atomic<bool> g_active{false}, g_paused{false};
std::atomic<float> g_volume{1.0f}, g_gameVolume{1.0f};
std::atomic<int> g_underruns{0};
std::atomic<int> g_mode{0};
std::atomic<float> g_sensitivity{1.0f};
std::atomic<int> g_status[GAME_COUNT];

/* audio thread only */
float a_origGain = 1, a_dynGain = 0, a_pauseGain = 1;
bool a_wasStarved = false;

struct Command {
    enum Kind { CONFIGURE, LEVEL_START, LEVEL_END, TIER, QUIT, MENU_START } kind;
    int a = 0, b = 0, c = 0;
    std::string text;
};

class Worker {
public:
    void start() { thread_ = std::thread([this] { run(); }); }
    void post(Command c) {
        { std::lock_guard<std::mutex> l(m_); q_.push_back(std::move(c)); }
        cv_.notify_one();
    }
    void join() { post({Command::QUIT}); if (thread_.joinable()) thread_.join(); }

private:
    void run();
    void handle(const Command &c);
    void ensureGame(int game);
    void startLevel();
    void startMenu();
    void beginEntry(uint64_t seed);
    void endLevel(bool log);
    void applyTier(int tier, bool initial);
    void renderSome();
    void scan();
    void logSummary();

    std::thread thread_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Command> q_;
    bool quit_ = false;

    bool scanned_ = false;
    std::vector<std::string> libs_;
    std::string installs_[GAME_COUNT];
    int mode_ = 0;
    std::shared_ptr<GameMusic> game_;
    std::shared_ptr<const MusicGraph> graph_;
    std::shared_ptr<Decoder> decoder_;
    std::vector<LevelEntry> levels_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<Engine> outgoing_;

    bool inLevel_ = false;
    int episode_ = 0, map_ = 0, commercial_ = 0;
    // [personal] Which game plays: the mode itself, or for the combined mode DOOM (2016) in E1-E2 (UAC tech) and Eternal
    // in E3-E4 (hell); in DOOM II DOOM (2016) for the starport (MAP01-11), Eternal from the city on (MAP12+).
    int gameFor() const {
        if (mode_ != DYNMUSIC_2016_ETERNAL) return mode_;
        bool eternal = commercial_ ? map_ >= 12 : episode_ >= 3;
        return eternal ? GAME_ETERNAL : GAME_DOOM2016;
    }
    // [personal] title screen / attract loop: DOOM Eternal's menu music in the Eternal modes
    int fixed_ = 0; /* 1 main menu, 2 end-of-level screen */
    bool hasFixed_[3] = {};
    LevelEntry fixedEntry_[3];
    bool wantsMenu() const { return mode_ == DYNMUSIC_ETERNAL || mode_ == DYNMUSIC_2016_ETERNAL; }
    const LevelEntry *level_ = nullptr;
    int tier_ = -1, requestedTier_ = 0;
    double tierRequestAt_ = 0;
    int forceStage_ = 0;
    /* per-level stats */
    int changesUp_ = 0, changesDown_ = 0, maxTier_ = 0, underrunsAtStart_ = 0, errorsAtStart_ = 0, segmentsAtStart_ = 0;
    std::chrono::steady_clock::time_point levelStartTime_;
    bool primed_ = false;

    /* resampler (48 kHz -> output rate), cubic Hermite */
    double rsPos_ = 0;
    float rsHist_[4][2] = {};
    std::vector<float> in_, out_;
};

Worker *g_worker = nullptr;

void Worker::scan() {
    if (scanned_) return;
    scanned_ = true;
    libs_ = steamLibraries();
    std::string all;
    for (auto &l : libs_) all += (all.empty() ? "" : ", ") + l;
    log("Steam libraries: %s", all.empty() ? "(none found)" : all.c_str());
    for (int gm = 1; gm < GAME_COUNT; ++gm) {
        installs_[gm] = findInstall(gm, libs_);
        g_status[gm] = installs_[gm].empty() ? DYNMUSIC_MISSING : (gm == GAME_DARKAGES ? DYNMUSIC_UNSUPPORTED : DYNMUSIC_INSTALLED);
        log("%s: %s%s", gameTitle(gm), installs_[gm].empty() ? "not installed" : installs_[gm].c_str(),
            (!installs_[gm].empty() && gm == GAME_DARKAGES) ? " (Wwise Opus media: no decoder in this build)" : "");
    }
}

void Worker::ensureGame(int gm) {
    if (game_ && game_->game == gm) return;
    if (engine_) { engine_->stop(600); outgoing_ = std::move(engine_); }
    g_active = false;
    game_.reset();
    graph_.reset();
    decoder_.reset();
    levels_.clear();
    level_ = nullptr;
    hasFixed_[1] = hasFixed_[2] = false;
    if (gm == GAME_NONE) return;
    scan();
    if (g_status[gm] == DYNMUSIC_UNSUPPORTED) { log("%s cannot be played by this build; original music stays", gameTitle(gm)); return; }
    if (installs_[gm].empty()) { log("%s is not installed; original music stays", gameTitle(gm)); return; }
    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    auto loaded = loadGame(gm, installs_[gm], err);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!loaded) { g_status[gm] = DYNMUSIC_UNSUPPORTED; log("%s: loading failed (%s); original music stays", gameTitle(gm), err.c_str()); return; }
    char codec[16];
    snprintf(codec, sizeof codec, "0x%04x", loaded->codec);
    log("%s: %zu switches, %zu playlists, %zu segments, %zu tracks, %zu events; media %zu referenced, %zu missing; codec %s; %.0f ms",
        gameTitle(gm), loaded->graph.switches.size(), loaded->graph.playlists.size(), loaded->graph.segments.size(), loaded->graph.tracks.size(),
        loaded->graph.events.size(), loaded->referenced, loaded->missing, loaded->codec == 0xFFFF ? "Wwise Vorbis" : loaded->codec == 2 ? "Wwise IMA ADPCM" : loaded->codec == 0x3041 ? "Wwise Opus" : codec, ms);
    if (loaded->codec == 0x3041 || loaded->codec == 0x3040) {
        g_status[gm] = DYNMUSIC_UNSUPPORTED;
        log("%s: Wwise Opus is not supported (no Opus decoder in this build); original music stays", gameTitle(gm));
        return;
    }
    levels_ = buildLevels(*loaded);
    if (levels_.empty()) { g_status[gm] = DYNMUSIC_UNSUPPORTED; log("%s: no usable levels found in the music graph", gameTitle(gm)); return; }
    std::string list;
    for (auto &l : levels_) list += (list.empty() ? "" : " ") + l.key + (l.boss ? "*" : "");
    log("%s: %zu levels with an intensity ladder (* = boss tier): %s", gameTitle(gm), levels_.size(), list.c_str());
    if (g_debug)
        for (auto &l : levels_) log("  %s: %s / %s / %s / %s%s", l.key.c_str(), l.tierName[0], l.tierName[1], l.tierName[2], l.tierName[3], l.startEvent ? (l.tierEvent[2] ? " (events)" : " (states)") : "");
    if (gm == GAME_ETERNAL) {
        hasFixed_[1] = buildFixed(*loaded, "menu_music", "menu_original", fixedEntry_[1]);
        hasFixed_[2] = buildFixed(*loaded, "end_of_level", nullptr, fixedEntry_[2]);
        log("DOOM Eternal menu music: %s; end-of-level music: %s", hasFixed_[1] ? fixedEntry_[1].tierName[0] : "not found",
            hasFixed_[2] ? fixedEntry_[2].tierName[0] : "not found");
    }
    bool useCache = getenv("DOOMMUSIC_NO_CACHE") == nullptr;
    game_ = std::shared_ptr<GameMusic>(std::move(loaded));
    graph_ = std::shared_ptr<const MusicGraph>(game_, &game_->graph);
    decoder_ = std::make_shared<Decoder>(game_, useCache);
    g_status[gm] = DYNMUSIC_READY;
}

void Worker::startLevel() {
    if (!game_ || !inLevel_ || levels_.empty()) return;
    int index = commercial_ ? map_ - 1 : (episode_ - 1) * 9 + (map_ - 1);
    if (index < 0) index = 0;
    bool bossMap = commercial_ ? (map_ == 7 || map_ == 20 || map_ == 30) : map_ == 8;
    std::vector<const LevelEntry *> pool;
    if (bossMap) for (auto &l : levels_) if (l.boss) pool.push_back(&l);
    if (pool.empty()) for (auto &l : levels_) pool.push_back(&l);
    level_ = pool[(size_t)index % pool.size()];
    beginEntry(0x00D00D00ull ^ ((uint64_t)index * 0x9E3779B97F4A7C15ull));
    char where[16];
    if (commercial_) snprintf(where, sizeof where, "MAP%02d", map_); else snprintf(where, sizeof where, "E%dM%d", episode_, map_);
    log("%s: %s level '%s'%s, ladder %s / %s / %s / %s", where, gameTitle(game_->game), level_->key.c_str(), bossMap ? " (boss map)" : "",
        level_->tierName[0], level_->tierName[1], level_->tierName[2], level_->tierName[3]);
}

void Worker::startMenu() {
    if (!game_ || !fixed_) return;
    const char *where = fixed_ == 1 ? "MENU" : "END OF LEVEL";
    if (!hasFixed_[fixed_]) { log("%s: DOOM Eternal music not found; original music stays", where); return; }
    level_ = &fixedEntry_[fixed_];
    requestedTier_ = 0;
    beginEntry(0x3E7u + fixed_);
    log("%s: %s '%s', state %s", where, gameTitle(game_->game), level_->key.c_str(), level_->tierName[0]);
}

void Worker::beginEntry(uint64_t seed) {
    if (engine_) { engine_->stop(800); outgoing_ = std::move(engine_); }
    EngineConfig cfg;
    cfg.seed = seed;
    engine_ = std::make_unique<Engine>(graph_, decoder_, cfg);
    tier_ = -1;
    changesUp_ = changesDown_ = maxTier_ = 0;
    underrunsAtStart_ = g_underruns.load();
    errorsAtStart_ = 0;
    segmentsAtStart_ = 0;
    levelStartTime_ = std::chrono::steady_clock::now();
    primed_ = false;
    if (level_->startEvent) engine_->postEvent(level_->startEvent);
    else {
        auto pairs = level_->path;
        pairs.insert(pairs.end(), level_->defaults.begin(), level_->defaults.end());
        engine_->setStates(pairs);
    }
    applyTier(requestedTier_ < 0 ? 0 : requestedTier_, true);
    if (!level_->startEvent) engine_->switchRoot(level_->root, 800);
}

void Worker::applyTier(int tier, bool initial) {
    if (!engine_ || !level_) return;
    tier = std::max(0, std::min(3, tier));
    if (tier == tier_) return;
    uint32_t value = level_->tierValue[tier];
    uint32_t cur = tier_ >= 0 ? level_->tierValue[tier_] : 0;
    if (!initial) {
        if (tier > tier_) changesUp_++; else changesDown_++;
    }
    maxTier_ = std::max(maxTier_, tier);
    tier_ = tier;
    if (value == cur && !initial) return; /* same music on both tiers */
    if (level_->startEvent && level_->tierEvent[tier] && !initial) engine_->postEvent(level_->tierEvent[tier]);
    else if (level_->stateGroup) engine_->setState(level_->stateGroup, value);
    tierRequestAt_ = samplesToS(engine_->now());
    forceStage_ = 0;
}

void Worker::logSummary() {
    if (!level_ || !engine_) return;
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - levelStartTime_).count();
    char where[16];
    if (commercial_) snprintf(where, sizeof where, "MAP%02d", map_); else snprintf(where, sizeof where, "E%dM%d", episode_, map_);
    if (fixed_) snprintf(where, sizeof where, fixed_ == 1 ? "MENU" : "END");
    log("summary %s: mode=%s level=%s levels=%zu tier changes=%d (up %d, down %d) max tier=%d segments=%d media errors=%d underruns=%d "
        "media opened=%d (cache %d, failed %d) %.0fs",
        where, gameTitle(game_->game), level_->key.c_str(), levels_.size(), changesUp_ + changesDown_, changesUp_, changesDown_, maxTier_,
        engine_->segmentsStarted(), engine_->errors(), g_underruns.load() - underrunsAtStart_, decoder_ ? decoder_->opened.load() : 0,
        decoder_ ? decoder_->fromCache.load() : 0, decoder_ ? decoder_->failed.load() : 0, secs);
}

void Worker::endLevel(bool doLog) {
    if (doLog) logSummary();
    g_active = false;
    if (engine_) { engine_->stop(1500); outgoing_ = std::move(engine_); }
    level_ = nullptr;
}

void Worker::handle(const Command &c) {
    switch (c.kind) {
    case Command::CONFIGURE: {
        int mode = c.a;
        if (mode == mode_) break;
        if (level_) endLevel(true);
        mode_ = mode;
        if (fixed_) { ensureGame(wantsMenu() ? GAME_ETERNAL : GAME_NONE); if (game_) startMenu(); break; }
        ensureGame(gameFor());
        if (inLevel_ && game_) startLevel();
        break;
    }
    case Command::MENU_START:
        if (fixed_ == c.a && level_ == &fixedEntry_[c.a] && engine_) break; /* already playing: keep it going across the attract loop */
        if (level_) endLevel(true);
        inLevel_ = false;
        fixed_ = c.a == 2 ? 2 : 1;
        if (wantsMenu()) { ensureGame(GAME_ETERNAL); startMenu(); }
        break;
    case Command::LEVEL_START:
        if (level_) endLevel(true);
        fixed_ = 0;
        inLevel_ = true;
        episode_ = c.a;
        map_ = c.b;
        commercial_ = c.c;
        requestedTier_ = 0;
        if (mode_ != DYNMUSIC_ORIGINAL) { ensureGame(gameFor()); startLevel(); }
        break;
    case Command::LEVEL_END:
        if (level_) endLevel(true);
        fixed_ = 0;
        inLevel_ = false;
        break;
    case Command::TIER:
        if (g_debug || (level_ && c.a != requestedTier_)) {
            if (g_debug && c.a != requestedTier_) log("intensity %d -> %d (%s)", requestedTier_, c.a, c.text.c_str());
        }
        requestedTier_ = c.a;
        applyTier(c.a, false);
        break;
    case Command::QUIT:
        quit_ = true;
        break;
    }
}

void Worker::renderSome() {
    int rate = g_outputRate.load();
    if (rate <= 0) return;
    const size_t BLOCK = 1024;
    uint64_t target = (uint64_t)rate * 300 / 1000;
    for (int iter = 0; iter < 8; ++iter) {
        uint64_t w = g_ringWrite.load(std::memory_order_relaxed), r = g_ringRead.load(std::memory_order_acquire);
        uint64_t fill = w - r;
        if (fill >= target) break;
        if (!engine_ && !outgoing_) break;
        in_.assign(BLOCK * 2, 0.0f);
        out_.assign(BLOCK * 2, 0.0f);
        std::vector<float> tmp(BLOCK * 2);
        if (engine_) engine_->render(in_.data(), BLOCK);
        if (outgoing_) {
            outgoing_->render(tmp.data(), BLOCK);
            for (size_t i = 0; i < BLOCK * 2; ++i) in_[i] += tmp[i];
            if (!outgoing_->playing()) outgoing_.reset();
        }
        /* resample 48 kHz -> rate */
        double step = (double)ENGINE_RATE / rate;
        size_t produced = 0;
        out_.resize((size_t)(BLOCK / step + 8) * 2);
        for (size_t i = 0; i < BLOCK; ++i) {
            for (int k = 0; k < 3; ++k) { rsHist_[k][0] = rsHist_[k + 1][0]; rsHist_[k][1] = rsHist_[k + 1][1]; }
            rsHist_[3][0] = in_[i * 2];
            rsHist_[3][1] = in_[i * 2 + 1];
            /* output samples between hist[1] and hist[2] */
            while (rsPos_ < 1.0) {
                float t = (float)rsPos_;
                for (int ch = 0; ch < 2; ++ch) {
                    float y0 = rsHist_[0][ch], y1 = rsHist_[1][ch], y2 = rsHist_[2][ch], y3 = rsHist_[3][ch];
                    float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                    out_[produced * 2 + ch] = ((c3 * t + c2) * t + c1) * t + y1;
                }
                produced++;
                rsPos_ += step;
            }
            rsPos_ -= 1.0;
        }
        for (size_t i = 0; i < produced; ++i) {
            size_t idx = (size_t)((w + i) % RING_FRAMES);
            g_ring[idx * 2] = out_[i * 2];
            g_ring[idx * 2 + 1] = out_[i * 2 + 1];
        }
        g_ringWrite.store(w + produced, std::memory_order_release);
        if (engine_ && !primed_ && w + produced - r >= target / 2) {
            primed_ = true;
            if (engine_->playing() || engine_->pending()) g_active = true;
        }
    }
    /* clean fallback: nothing decodes -> original music comes back */
    if (engine_ && level_ && g_active && engine_->errors() > 0 && engine_->segmentsStarted() > 0 && !engine_->playing() && !engine_->pending()) {
        log("no playable media (%s); falling back to the original music", engine_->lastError().c_str());
        endLevel(true);
    }
}

void Worker::run() {
    while (!quit_) {
        std::deque<Command> cmds;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(5), [&] { return !q_.empty(); });
            cmds.swap(q_);
        }
        for (auto &c : cmds) handle(c);
        if (quit_) break;
        if (g_paused) continue;
        /* max transition wait: some Wwise rules wait for an exit marker minutes away */
        if (engine_ && engine_->pending()) {
            double waited = samplesToS(engine_->now()) - tierRequestAt_;
            double left = engine_->pendingInSeconds();
            double limit = 4.0;
            if (forceStage_ == 0 && left > limit && waited >= 0.25) { engine_->forcePending(ForceSync::NextBar); forceStage_ = 1; }
            else if (forceStage_ == 1 && engine_->pendingInSeconds() > limit) { engine_->forcePending(ForceSync::NextBeat); forceStage_ = 2; }
            else if (forceStage_ == 2 && engine_->pendingInSeconds() > limit) { engine_->forcePending(ForceSync::Now); forceStage_ = 3; }
        }
        try {
            renderSome();
        } catch (const std::exception &e) {
            log("render failed (%s); falling back to the original music", e.what());
            endLevel(false);
        }
    }
    if (level_) logSummary();
}

} // namespace
} // namespace dm

using namespace dm;

extern "C" {

void DynMusic_Init(int output_rate) {
    if (g_worker) return;
    g_outputRate = output_rate;
    for (auto &s : g_status) s = DYNMUSIC_UNKNOWN;
    g_worker = new Worker();
    g_worker->start();
    if (g_mode.load() != DYNMUSIC_ORIGINAL) g_worker->post({Command::CONFIGURE, g_mode.load()});
}

void DynMusic_Shutdown(void) {
    if (!g_worker) return;
    g_active = false;
    g_worker->join();
    delete g_worker;
    g_worker = nullptr;
}

void DynMusic_Configure(int mode, float volume, float sensitivity) {
    mode = mode < 0 || mode > DYNMUSIC_2016_ETERNAL ? 0 : mode;
    g_volume = std::max(0.0f, std::min(2.0f, volume));
    g_sensitivity = std::max(0.1f, std::min(4.0f, sensitivity));
    int before = g_mode.exchange(mode);
    if (before != mode) log("music mode: %s%s", mode ? "dynamic " : "", mode == DYNMUSIC_2016_ETERNAL ? "DOOM (2016) in E1-E2 + DOOM Eternal in E3-E4" : gameTitle(mode));
    if (before != mode || mode != DYNMUSIC_ORIGINAL) {
        if (g_worker) g_worker->post({Command::CONFIGURE, mode});
    }
}

int DynMusic_Mode(void) { return g_mode; }
float DynMusic_Sensitivity(void) { return g_sensitivity; }
int DynMusic_GameStatus(int game) { return game > 0 && game < GAME_COUNT ? g_status[game].load() : DYNMUSIC_UNKNOWN; }

void DynMusic_LevelStart(int episode, int map, int commercial) {
    if (g_worker) g_worker->post({Command::LEVEL_START, episode, map, commercial});
}
void DynMusic_MenuStart(void) {
    if (g_worker) g_worker->post({Command::MENU_START, 1});
}
void DynMusic_IntermissionStart(void) {
    if (g_worker) g_worker->post({Command::MENU_START, 2});
}
void DynMusic_LevelEnd(void) {
    g_active = false;
    if (g_worker) g_worker->post({Command::LEVEL_END});
}
void DynMusic_SetTier(int tier, const char *reason) {
    if (!g_worker) return;
    Command c{Command::TIER, tier};
    if (reason) c.text = reason;
    g_worker->post(c);
}
void DynMusic_SetPaused(int paused) { g_paused = paused != 0; }
void DynMusic_SetGameVolume(float v) { g_gameVolume = std::max(0.0f, std::min(1.0f, v)); }
int DynMusic_Active(void) { return g_active ? 1 : 0; }
void DynMusic_SetDebug(int on) { g_debug = on != 0; }

void DynMusic_Render(float *buffer, const float *original, int frames) {
    int rate = g_outputRate.load(std::memory_order_relaxed);
    if (rate <= 0) rate = 44100;
    bool active = g_active.load(std::memory_order_relaxed);
    bool paused = g_paused.load(std::memory_order_relaxed);
    /* crossfade original <-> dynamic over ~1 s; the dynamic volume follows the menu smoothly */
    float kFade = 1.0f - expf(-1.0f / (0.35f * rate));
    float kVol = 1.0f - expf(-1.0f / (0.05f * rate));
    float kPause = 1.0f - expf(-1.0f / (0.02f * rate));
    float origTarget = active ? 0.0f : 1.0f;
    /* new DOOM masters are much louder than the OPL/SoundFont music: 0.5 at 100% */
    float volTarget = 0.5f * g_volume.load(std::memory_order_relaxed) * g_gameVolume.load(std::memory_order_relaxed);
    uint64_t r = g_ringRead.load(std::memory_order_relaxed);
    uint64_t w = g_ringWrite.load(std::memory_order_acquire);
    uint64_t avail = w - r;
    bool starved = false;
    for (int i = 0; i < frames; ++i) {
        a_origGain += (origTarget - a_origGain) * kFade;
        a_dynGain += (volTarget - a_dynGain) * kVol;
        a_pauseGain += ((paused ? 0.0f : 1.0f) - a_pauseGain) * kPause;
        if (original) {
            buffer[2 * i] += original[2 * i] * a_origGain;
            buffer[2 * i + 1] += original[2 * i + 1] * a_origGain;
        }
        if (paused && a_pauseGain < 0.001f) continue; /* frozen: keep the ring for resume */
        if (avail == 0) { starved = active; continue; }
        size_t idx = (size_t)(r % RING_FRAMES);
        float g = a_dynGain * a_pauseGain;
        buffer[2 * i] += g_ring[idx * 2] * g;
        buffer[2 * i + 1] += g_ring[idx * 2 + 1] * g;
        ++r;
        --avail;
    }
    g_ringRead.store(r, std::memory_order_release);
    if (starved && !a_wasStarved) g_underruns.fetch_add(1, std::memory_order_relaxed);
    a_wasStarved = starved;
}

} // extern "C"
