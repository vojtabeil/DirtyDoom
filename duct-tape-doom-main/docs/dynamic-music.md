# Dynamic music (personal build)

An option that replaces a level's music with the adaptive soundtrack of a newer
DOOM, played straight from the user's own Steam installs. It is a C++ port of
the user's Rust project DoomMusic (`C:\Dev\Git\DoomMusic`, MIT), reduced to
what DOOM needs. The original music stays the default.

**Copyright:** the music belongs to its publishers. It is read in place from the
user's purchased, installed games for personal use only. Nothing is copied into
the repository or the build output, nothing is bundled, and there is no export.

## Options (F4 → Sound → Music)

| key | values | default |
|---|---|---|
| `music_mode` | Original / Dynamic: DOOM (2016) / Dynamic: DOOM Eternal / Dynamic: The Dark Ages | Original |
| `dynamic_music_volume` | 25–200 % | 100 % |
| `dynamic_music_sensitivity` | 25–200 % | 100 % |

Labels show `(not installed)` or `(unsupported, plays original)` once the Steam
scan has run. A change takes effect at once, also in the middle of a level. The
original music keeps playing silently under the dynamic one and fades back for
intermissions, the finale, a missing install, a load failure or media that do
not decode.

Command line: `-dynmusic-debug` logs every intensity change with its reason and
every scheduler transition; `-dynmusic-script "0:0,20:1,40:2,60:3"` replaces the
director with a timeline (seconds since the level began : tier) for testing.
`-rendersoundmenu` opens F4 at the music options (screenshots). `doom-dynmusic-probe` (not built by default) renders a level
through the ladder offline and prints loudness per second, or `compare 2 N` checks the native Vorbis decode against
DoomMusic's cache; it writes no audio.
Environment: `DOOMMUSIC_STEAM_LIBRARY=<dir>` adds a Steam library by hand,
`DOOMMUSIC_NO_CACHE=1` ignores DoomMusic's WAV cache, `DOOMMUSIC_NO_STEAM=1` pretends nothing is installed (fallback test).

## Module (`platform/audio/dynmusic/`)

| file | ported from DoomMusic | role |
|---|---|---|
| `dm_assets.*` | `doom-data` (steam, vdf, pck, snd, metadata, game) | Steam libraries (registry + `libraryfolders.vdf`), installs, AKPK `.pck`, id `.snd` (+ `_patch_N` overrides), `soundmetadata.bin`, WEM index (id → file/offset/size) |
| `dm_bank.*`, `dm_model.h` | `wwise-bank` (bank, hirc, graph) + `music-engine/model.rs`, `curve.rs` | BKHD/DIDX/DATA/HIRC subset: events, actions, music switch (decision tree), random/sequence playlist, segment (entry/exit markers), track (clips, automation), transition rules; bank v113/v135/v145 |
| `dm_engine.*` | `music-engine` (engine, mixer, playlist, rng) | The Wwise-like scheduler: absolute 48 kHz sample clock, commits playlist continuations and transitions within a 250 ms lookahead, sync points Immediate / NextBeat / NextBar / NextGrid / marker / exit cue, pre-entry / post-exit, transition segments, fade curves, de-click ramps, `force_pending` |
| `dm_decode.*`, `dm_wwvorbis.cpp`, `dm_codebooks_wwise.h` | `wem-decoder` (it used libvgmstream) | Native decoders, see below; 2.1 / 5.1 downmix to stereo |
| `dm_player.cpp` | `music-player` session + `music-catalog` | Music thread, level/ladder binding, max transition wait, resampling, SPSC ring to the SDL callback, logging |
| `dm_director.c` | — (new) | Reads the game each tic → target tier with hysteresis |

### Assets and decoding

* **DOOM (2016)** – `Init.bnk` + `doom_music.bnk`, media in the stream tables of
  `initial.pck` / `streamed_sfx*.pck`. Wwise IMA ADPCM (mono-interleaved 0x24-byte
  XBOX-IMA blocks, 64 samples each), 3 channels FL FR LFE folded to stereo
  (LFE −6 dB). Decoded natively.
* **DOOM Eternal** – the banks of `mus.pck`, media in `music.snd` + patches.
  Wwise Vorbis: the setup packet references external codebooks, packets lack the
  type bit and window flags. `dm_wwvorbis.cpp` ports vgmstream's ww2ogg code to
  rebuild a standard Vorbis stream (aoTuV 6.03 codebook list, falling back to the
  standard list), wraps it in Ogg pages with real granule positions and decodes it
  with the vendored `stb_vorbis`, which can then also seek. **Fast path:** if
  `%LOCALAPPDATA%\DoomMusic\cache\wem\<id>.wav` exists (DoomMusic's fallback
  decoder cache, ~1000 of Eternal's 1514 media), it is streamed instead: exact
  vgmstream output and less CPU, but it is only a cache – everything still works
  without it, and nothing ever writes to it.
* **The Dark Ages** – `Init` + `play_music_titan_switch` from `Titan.pck` (ids via
  `soundmetadata.bin`), media in `MUSIC.snd`. The graph loads, but the media are
  Wwise Opus 5.1 and this tree has no Opus decoder (libopus is not vendored), so
  the mode reports "unsupported" and the original music plays.

### Levels and the intensity ladder

Each classic map gets a level of the chosen game: E1–E4 / MAP01–32 rotate
through a list ordered tech bases first, hell later (`dm_player.cpp`), boss maps
(ExM8, MAP07/20/30) prefer levels that have boss states. The ladder per level
is picked from its states by name: ambient (`main_ambient`, `MapStart`) → light
(`main_light`, `Light`) → heavy (`main_heavy`, `Heavy`) → boss (`boss_phase1`,
else the heaviest). Eternal/The Dark Ages: root switch `music_ghost_switch` /
`music_titan_switch` = level, state group `music_ghost_states` /
`music_titan_states`. DOOM (2016): the level's `play_music_*_mapstart` event, and
the state changes through the event of the same family (as the game does), else
a direct `Combat_States` change.

Transitions follow the bank's own rules (often next bar or the exit cue). Some
wait for an exit marker minutes away, so a pending change is forced to the next
bar after 4 s, then the next beat, then a 300 ms crossfade.

### Director (`dm_director.c`)

Every tic (every 4th for the thinker scan), only reading:

* **threat** – monsters with `MF_COUNTKILL`, alive, out of their spawn state and
  targeting a player, within 2600 units (full weight inside 1024), weighted by
  spawn health / 60 (0.3–4), Cyberdemon/Spider 6;
* **heat** – damage taken ×0.5, kills ×3, shooting while hunted, decaying with a
  ~4 s half-life;
* **boss** – a hunting Cyberdemon or Spider Mastermind, or a Baron on E1M8.

score = (threat + heat/2) × sensitivity → light ≥ 1.5, heavy ≥ 9, boss when a
boss hunts. Up after 0.6 s (light) / 0.4 s (heavy) / 0.17 s (boss); down one step
at a time after 16 s (light), 9 s (heavy) or 10 s (boss) below, and at least 12 s
after the last change. A secret found in a quiet moment calms the music at once.
Level start = ambient; level exit fades the dynamic music out (1.5 s) while the
intermission music fades in. It never touches the RNG, `validcount` (no
`P_CheckSight`) or any game state, so demos, saves and netgames stay in sync.

### Threads and audio

The music thread renders 1024-frame blocks at 48 kHz, resamples them to the
mixer rate (44.1 kHz, cubic Hermite) and keeps ~300 ms in a 64k-frame lock-free
SPSC ring. The SDL callback (`DynMusic_Render`) only reads the ring, applies the
volume (game music volume × option × 0.7) and crossfades the original music
against it (~1 s); it never blocks or allocates. Pause freezes the ring with a
20 ms fade. Underruns are counted and logged per level.

### Logging

`[dynmusic]` lines on stderr: Steam libraries and installs, graph statistics and
codec, the levels with a ladder, per level `E1M1: DOOM Eternal level 'intro_music',
ladder ...`, and at level end a summary line (tier changes up/down, max tier,
segments, media errors, underruns, media opened / from cache / failed).

### Known limits

* No Opus decoder → The Dark Ages does not play.
* No stingers, no RTPC layers (DoomMusic does not use them for DOOM either);
  switch tracks play the selected stem instead of crossfading stems.
* Stop actions use a fixed 1 s fade, like DoomMusic.
* Music media are opened (read + Vorbis rebuild) on the music thread when a
  segment is committed; the ring absorbs it, but a very slow disk could underrun.
* The map → level table is a fixed rotation, not configurable yet.
