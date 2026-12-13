/* Dynamic music: Wwise SoundBank (.bnk) parser, the subset needed for
   interactive music (BKHD, DIDX/DATA, HIRC: Event, Action, MusicSwitch,
   MusicRanSeq, MusicSegment, MusicTrack). Port of DoomMusic's
   wwise-bank/src/{bank,hirc,graph}.rs and the JSON->model step of
   music-engine/src/model.rs. Bank versions 113 (DOOM 2016), 135 (Eternal),
   145 (The Dark Ages). */
#ifndef DM_BANK_H
#define DM_BANK_H
#include "dm_model.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace dm {

struct BankMedia { uint32_t id, offset, size; };

struct BankInfo {
    uint32_t version = 0, id = 0;
    std::vector<BankMedia> media; /* DIDX, offsets relative to the DATA payload */
    size_t dataStart = 0;         /* DATA payload offset inside the bank bytes */
    bool hasData = false;
    std::vector<uint32_t> trackMedia; /* media referenced by music tracks (sources + clips) */
    int musicObjects = 0, failedObjects = 0;
};

/* Accumulates banks in load order (Init first); later objects replace earlier ones. */
class GraphBuilder {
public:
    /* Throws ParseError for a broken container; broken objects are counted and skipped. */
    BankInfo addBank(const uint8_t *data, size_t size);
    /* Resolves inherited meters and returns the graph. */
    MusicGraph finish();

private:
    struct RawMeter { bool has = false; Meter m; bool override_ = false; NodeId parent = 0; };
    MusicGraph g_;
    std::unordered_map<NodeId, RawMeter> meters_;
    Meter resolve(NodeId id, int depth) const;
};

} // namespace dm
#endif
