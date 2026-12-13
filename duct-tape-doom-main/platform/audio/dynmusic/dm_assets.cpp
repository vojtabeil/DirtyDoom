/* Dynamic music: Steam discovery and per-game music index. */
#include "dm_assets.h"
#include "dm_bank.h"
#include "dm_util.h"
#include <algorithm>
#include <set>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace dm {

const char *gameTitle(int game) {
    switch (game) {
    case GAME_DOOM2016: return "DOOM (2016)";
    case GAME_ETERNAL: return "DOOM Eternal";
    case GAME_DARKAGES: return "DOOM: The Dark Ages";
    default: return "Original";
    }
}

static const char *installDir(int game) {
    switch (game) {
    case GAME_DOOM2016: return "DOOM";
    case GAME_ETERNAL: return "DOOMEternal";
    case GAME_DARKAGES: return "DOOMTheDarkAges";
    default: return "";
    }
}
static const char *bankSubdir(int game) { return game == GAME_DARKAGES ? "base/sound/soundbanks/hhpc" : "base/sound/soundbanks/pc"; }

uint32_t WemIndex::addFile(const std::string &path) {
    for (size_t i = 0; i < files.size(); ++i) if (files[i] == path) return (uint32_t)i;
    files.push_back(path);
    return (uint32_t)(files.size() - 1);
}

/* ---------------------------------------------------------------- Steam */

static std::string normalize(std::string p) {
    for (char &c : p) if (c == '\\') c = '/';
    while (p.size() > 3 && p.back() == '/') p.pop_back();
    return p;
}

#if defined(_WIN32)
static std::string regString(HKEY hive, const wchar_t *key, const wchar_t *value) {
    wchar_t buf[1024];
    DWORD size = sizeof buf;
    if (RegGetValueW(hive, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string s((size_t)n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, &s[0], n, nullptr, nullptr);
    return s;
}
#endif

/* All quoted strings of a VDF file, in order. */
static std::vector<std::string> vdfTokens(const std::vector<uint8_t> &d) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < d.size()) {
        if (d[i] != '"') { ++i; continue; }
        std::string s;
        ++i;
        while (i < d.size() && d[i] != '"') {
            if (d[i] == '\\' && i + 1 < d.size()) { s.push_back((char)d[i + 1]); i += 2; continue; }
            s.push_back((char)d[i++]);
        }
        ++i;
        out.push_back(s);
    }
    return out;
}

std::vector<std::string> steamLibraries() {
    std::vector<std::string> steams;
    if (getenv("DOOMMUSIC_NO_STEAM")) return {}; /* testing: behave as if no game is installed */
#if defined(_WIN32)
    steams.push_back(regString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"));
    steams.push_back(regString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"));
    steams.push_back(regString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath"));
    steams.push_back("C:/Program Files (x86)/Steam");
    steams.push_back("C:/Program Files/Steam");
#else
    if (const char *home = getenv("HOME")) {
        steams.push_back(std::string(home) + "/.steam/steam");
        steams.push_back(std::string(home) + "/.local/share/Steam");
    }
#endif
    std::vector<std::string> libs;
    auto add = [&](const std::string &p) {
        if (p.empty()) return;
        std::string n = normalize(p);
        if (!dirExists(n + "/steamapps")) return;
        for (auto &l : libs) if (lower(l) == lower(n)) return;
        libs.push_back(n);
    };
    for (auto &s : steams) {
        if (s.empty()) continue;
        add(s);
        std::vector<uint8_t> vdf;
        if (!readWholeFile(normalize(s) + "/steamapps/libraryfolders.vdf", vdf)) continue;
        auto t = vdfTokens(vdf);
        for (size_t i = 0; i + 1 < t.size(); ++i)
            if (lower(t[i]) == "path") add(t[i + 1]);
    }
    /* DOOMMUSIC_STEAM_LIBRARY=<dir> adds a library by hand */
    if (const char *extra = getenv("DOOMMUSIC_STEAM_LIBRARY")) add(extra);
    return libs;
}

std::string findInstall(int game, const std::vector<std::string> &libraries) {
    for (auto &lib : libraries) {
        std::string root = lib + "/steamapps/common/" + installDir(game);
        if (dirExists(root + "/" + bankSubdir(game))) return root;
    }
    return "";
}

/* ---------------------------------------------------------------- containers */

struct PckEntry { uint64_t id; uint64_t size, offset; uint32_t lang; };
struct Pck { std::string path; std::vector<PckEntry> banks, streams; uint32_t sfxLang = 0; };

static std::vector<PckEntry> pckTable(const uint8_t *d, size_t n, size_t base, size_t size) {
    std::vector<PckEntry> out;
    if (size < 4 || base + size > n) return out;
    uint32_t count = rd32(d + base);
    if (!count) return out;
    size_t esz = (size - 4) / count;
    if (esz != 20 && esz != 24) throw ParseError("unexpected AKPK entry size");
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *p = d + base + 4 + (size_t)i * esz;
        PckEntry e;
        size_t q;
        if (esz == 24) { e.id = rd64(p); q = 8; } else { e.id = rd32(p); q = 4; }
        uint32_t block = rd32(p + q);
        e.size = rd32(p + q + 4);
        e.offset = (uint64_t)rd32(p + q + 8) * (block ? block : 1);
        e.lang = rd32(p + q + 12);
        out.push_back(e);
    }
    return out;
}

static bool openPck(const std::string &path, Pck &pck) {
    std::vector<uint8_t> head;
    if (!readFileRange(path, 0, 8, head) || memcmp(head.data(), "AKPK", 4)) return false;
    size_t hsize = rd32(head.data() + 4);
    std::vector<uint8_t> d;
    if (!readFileRange(path, 0, 8 + hsize, d) || d.size() < 28) return false;
    size_t langSz = rd32(&d[12]), bnkSz = rd32(&d[16]), stmSz = rd32(&d[20]);
    size_t p = 28;
    /* language map: find "sfx" */
    if (p + 4 <= d.size()) {
        uint32_t nl = rd32(&d[p]);
        for (uint32_t i = 0; i < nl && p + 12 + i * 8 <= d.size(); ++i) {
            size_t off = rd32(&d[p + 4 + i * 8]);
            uint32_t id = rd32(&d[p + 8 + i * 8]);
            size_t q = p + off;
            std::string s;
            if (q + 1 < d.size() && d[q + 1] == 0) { while (q + 1 < d.size() && (d[q] | d[q + 1])) { s.push_back((char)d[q]); q += 2; } }
            else { while (q < d.size() && d[q]) s.push_back((char)d[q++]); }
            if (lower(s) == "sfx") pck.sfxLang = id;
        }
    }
    p += langSz;
    pck.banks = pckTable(d.data(), d.size(), p, bnkSz);
    p += bnkSz;
    pck.streams = pckTable(d.data(), d.size(), p, stmSz);
    pck.path = path;
    return true;
}

struct SndEntry { uint32_t id, size, offset; };
static bool openSnd(const std::string &path, std::vector<SndEntry> &out) {
    std::vector<uint8_t> head;
    if (!readFileRange(path, 0, 12, head)) return false;
    size_t hdr = rd32(&head[8]);
    std::vector<uint8_t> cnt;
    if (!readFileRange(path, 8 + hdr, 4, cnt)) return false;
    uint32_t count = rd32(cnt.data());
    if (count > 1000000) return false;
    std::vector<uint8_t> tab;
    if (!readFileRange(path, 8 + hdr + 4, (size_t)count * 32, tab)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *q = &tab[(size_t)i * 32];
        out.push_back({rd32(q + 8), rd32(q + 12), rd32(q + 16)});
    }
    return true;
}

/* `<base>.snd` then `<base>_patch_N.snd` in N order (patches override). */
static std::vector<std::string> sndChain(const std::string &dir, const std::string &base) {
    std::string main;
    std::vector<std::pair<int, std::string>> patches;
    std::string bl = lower(base);
    for (auto &name : listDir(dir)) {
        std::string l = lower(name);
        if (l.size() < 4 || l.compare(l.size() - 4, 4, ".snd")) continue;
        std::string stem = l.substr(0, l.size() - 4);
        if (stem == bl) main = dir + "/" + name;
        else if (stem.compare(0, bl.size() + 7, bl + "_patch_") == 0) {
            int n = atoi(stem.c_str() + bl.size() + 7);
            patches.push_back({n, dir + "/" + name});
        }
    }
    std::vector<std::string> out;
    if (main.empty()) return out;
    out.push_back(main);
    std::sort(patches.begin(), patches.end());
    for (auto &p : patches) out.push_back(p.second);
    return out;
}

static uint32_t metadataBankId(const std::string &path, const char *name) {
    std::vector<uint8_t> d;
    if (!readWholeFile(path, d)) return 0;
    try {
        Reader r(d.data(), d.size());
        uint32_t n = r.u32();
        if (n > 1000000) return 0;
        for (uint32_t i = 0; i < n; ++i) {
            std::string s = r.str(r.u32());
            uint32_t id = r.u32();
            r.u8();
            r.skip(r.u32());
            if (lower(s) == lower(name)) return id;
        }
    } catch (const ParseError &) {
    }
    return 0;
}

/* ---------------------------------------------------------------- loading */

struct LoadedBank { std::string path; uint64_t offset; BankInfo info; };

std::unique_ptr<GameMusic> loadGame(int game, const std::string &root, std::string &err) {
    auto gm = std::make_unique<GameMusic>();
    gm->game = game;
    gm->root = root;
    gm->soundbankDir = root + "/" + bankSubdir(game);
    const std::string &dir = gm->soundbankDir;
    GraphBuilder gb;
    std::vector<LoadedBank> banks;
    try {
        auto addLoose = [&](const std::string &name) {
            std::vector<uint8_t> b;
            std::string p = dir + "/" + name;
            if (!readWholeFile(p, b)) throw ParseError("missing " + name);
            banks.push_back({p, 0, gb.addBank(b.data(), b.size())});
        };
        auto addPck = [&](const Pck &pck, uint64_t id) {
            const PckEntry *best = nullptr;
            for (auto &e : pck.banks)
                if (e.id == id && (!best || e.lang == pck.sfxLang)) best = &e;
            if (!best) throw ParseError("bank " + std::to_string(id) + " missing in package");
            std::vector<uint8_t> b;
            if (!readFileRange(pck.path, best->offset, (size_t)best->size, b)) throw ParseError("read failed");
            banks.push_back({pck.path, best->offset, gb.addBank(b.data(), b.size())});
        };
        if (game == GAME_DOOM2016) {
            addLoose("Init.bnk");
            addLoose("doom_music.bnk");
        } else if (game == GAME_ETERNAL) {
            Pck pck;
            if (!openPck(dir + "/mus.pck", pck)) throw ParseError("mus.pck missing");
            std::set<uint64_t> done;
            for (auto &e : pck.banks) if (done.insert(e.id).second) addPck(pck, e.id);
        } else if (game == GAME_DARKAGES) {
            Pck pck;
            if (!openPck(dir + "/Titan.pck", pck)) throw ParseError("Titan.pck missing");
            for (const char *name : {"Init", "play_music_titan_switch"}) {
                uint32_t id = metadataBankId(dir + "/soundmetadata.bin", name);
                if (!id) throw ParseError(std::string("bank ") + name + " not in soundmetadata.bin");
                addPck(pck, id);
            }
        } else {
            throw ParseError("unknown game");
        }
    } catch (const ParseError &e) {
        err = e.what();
        return nullptr;
    }
    std::set<uint32_t> wanted;
    for (auto &b : banks) wanted.insert(b.info.trackMedia.begin(), b.info.trackMedia.end());
    gm->graph = gb.finish();
    for (auto &t : gm->graph.tracks) for (auto &c : t.second.clips) wanted.insert(c.wem);

    WemIndex &w = gm->wems;
    if (game == GAME_ETERNAL || game == GAME_DARKAGES) {
        for (auto &path : sndChain(dir, game == GAME_ETERNAL ? "music" : "MUSIC")) {
            std::vector<SndEntry> es;
            if (!openSnd(path, es)) continue;
            uint32_t f = w.addFile(path);
            for (auto &e : es) if (wanted.count(e.id)) w.insert(e.id, {f, e.offset, e.size});
        }
    } else {
        std::vector<std::string> paks{dir + "/initial.pck"};
        std::vector<std::string> streamed;
        for (auto &name : listDir(dir)) {
            std::string l = lower(name);
            if (l.compare(0, 9, "streamed_") == 0 && l.size() > 4 && l.compare(l.size() - 4, 4, ".pck") == 0) streamed.push_back(dir + "/" + name);
        }
        std::sort(streamed.begin(), streamed.end());
        paks.insert(paks.end(), streamed.begin(), streamed.end());
        for (auto &path : paks) {
            Pck p;
            try { if (!openPck(path, p)) continue; } catch (const ParseError &) { continue; }
            uint32_t f = w.addFile(path);
            for (auto &e : p.streams) if (wanted.count((uint32_t)e.id)) w.insertFallback((uint32_t)e.id, {f, e.offset, (uint32_t)e.size});
        }
    }
    /* in-bank media last: they may be prefetch heads of streamed files */
    for (auto &b : banks) {
        if (!b.info.hasData) continue;
        uint32_t f = w.addFile(b.path);
        for (auto &m : b.info.media)
            if (wanted.count(m.id)) w.insertFallback(m.id, {f, b.offset + b.info.dataStart + m.offset, m.size});
    }
    gm->referenced = wanted.size();
    for (uint32_t id : wanted) if (!w.get(id)) gm->missing++;
    /* sniff the codec of one WEM */
    for (auto &kv : w.wems) {
        std::vector<uint8_t> h;
        if (readFileRange(w.files[kv.second.file], kv.second.offset, std::min<uint32_t>(kv.second.size, 64), h) && h.size() >= 24 &&
            !memcmp(h.data(), "RIFF", 4) && !memcmp(h.data() + 12, "fmt ", 4)) {
            gm->codec = rd16(h.data() + 20);
            break;
        }
    }
    return gm;
}

} // namespace dm
