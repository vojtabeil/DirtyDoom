/* Dynamic music: finding the newer DOOM games in the user's Steam libraries
   and indexing their music (banks + where every WEM lives). Port of DoomMusic's
   doom-data crate (steam.rs, vdf.rs, pck.rs, snd.rs, metadata.rs, game.rs).
   Everything is read in place from the installed game; nothing is copied. */
#ifndef DM_ASSETS_H
#define DM_ASSETS_H
#include "dm_model.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dm {

enum Game { GAME_NONE = 0, GAME_DOOM2016 = 1, GAME_ETERNAL = 2, GAME_DARKAGES = 3, GAME_COUNT = 4 };
const char *gameTitle(int game);

struct WemLocation {
    uint32_t file = 0;
    uint64_t offset = 0;
    uint32_t size = 0;
};

struct WemIndex {
    std::vector<std::string> files;
    std::unordered_map<uint32_t, WemLocation> wems;
    uint32_t addFile(const std::string &path);
    void insert(uint32_t id, const WemLocation &l) { wems[id] = l; }
    void insertFallback(uint32_t id, const WemLocation &l) { wems.emplace(id, l); }
    const WemLocation *get(uint32_t id) const { auto i = wems.find(id); return i == wems.end() ? nullptr : &i->second; }
};

struct GameMusic {
    int game = GAME_NONE;
    std::string root;         /* install dir */
    std::string soundbankDir;
    MusicGraph graph;
    WemIndex wems;
    size_t referenced = 0, missing = 0;
    uint16_t codec = 0;       /* RIFF format tag of a sample WEM (0xFFFF Vorbis, 0x0002 IMA, 0x3041 Opus) */
};

/* Steam library roots (each has a steamapps folder): registry + libraryfolders.vdf. */
std::vector<std::string> steamLibraries();
/* Install root of a game, or "" when not installed. */
std::string findInstall(int game, const std::vector<std::string> &libraries);
/* Loads banks and the WEM index; throws ParseError / returns nullptr on failure (err set). */
std::unique_ptr<GameMusic> loadGame(int game, const std::string &root, std::string &err);

} // namespace dm
#endif
