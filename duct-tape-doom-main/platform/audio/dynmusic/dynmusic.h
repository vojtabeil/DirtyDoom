/* Dynamic (adaptive) music from the newer DOOM games, played straight from
   the user's own Steam installs, in place of a level's original music.
   C++ port of the user's DoomMusic player; see docs/dynamic-music.md.

   Threads: the game thread calls everything except DynMusic_Render, which is
   the only call made from the SDL audio callback (lock-free, no allocation).
   Decoding and scheduling run on a music thread of their own. The module only
   reads game state (see dm_director.c), so demos, saves and netgames are
   unaffected. With music_mode "Original" nothing here runs. */
#ifndef DOOM_DYNMUSIC_H
#define DOOM_DYNMUSIC_H
#ifdef __cplusplus
extern "C" {
#endif

enum { DYNMUSIC_ORIGINAL = 0, DYNMUSIC_DOOM2016 = 1, DYNMUSIC_ETERNAL = 2, DYNMUSIC_DARKAGES = 3,
       DYNMUSIC_2016_ETERNAL = 4 /* [personal] E1-E2 DOOM (2016), E3-E4 Eternal */ };
/* Intensity tiers of the ladder. */
enum { DYNMUSIC_AMBIENT = 0, DYNMUSIC_LIGHT = 1, DYNMUSIC_HEAVY = 2, DYNMUSIC_BOSS = 3 };
/* What is known about a game's install (DynMusic_GameStatus). */
enum { DYNMUSIC_UNKNOWN = 0, DYNMUSIC_MISSING = 1, DYNMUSIC_INSTALLED = 2, DYNMUSIC_READY = 3, DYNMUSIC_UNSUPPORTED = 4 };

/* Output rate of the SDL mixer; call once after the device opened. */
void DynMusic_Init(int output_rate);
void DynMusic_Shutdown(void);
/* From the settings: mode (DYNMUSIC_*), volume 0..2 (1 = 100%), sensitivity 0.25..2. Live. */
void DynMusic_Configure(int mode, float volume, float sensitivity);
int DynMusic_Mode(void);
float DynMusic_Sensitivity(void);
int DynMusic_GameStatus(int game);
/* A level began (after the original music started) / ends. */
void DynMusic_LevelStart(int episode, int map, int commercial);
void DynMusic_LevelEnd(void);
/* [personal] The title screen / attract loop is showing: DOOM Eternal's main menu music (state menu_original) in the Eternal modes. */
void DynMusic_MenuStart(void);
/* [personal] The end-of-level (intermission) screen: DOOM Eternal's end_of_level music in the Eternal modes. */
void DynMusic_IntermissionStart(void);
/* Director output: target tier and the reason, for the debug log. */
void DynMusic_SetTier(int tier, const char *reason);
void DynMusic_SetPaused(int paused);
/* The game's music volume, 0..1. */
void DynMusic_SetGameVolume(float volume);
/* Dynamic music is replacing the original right now. */
int DynMusic_Active(void);
/* Audio thread: adds dynamic music to `buffer` and the original music
   (`original`, rendered by the mixer into its own buffer) faded against it. */
void DynMusic_Render(float *buffer, const float *original, int frames);
/* Print intensity transitions (-dynmusic-debug). */
void DynMusic_SetDebug(int on);

/* dm_director.c: once per frame from S_UpdateSounds; reads game state only. */
void DynDirector_Update(void);
/* From S_Start: the level's music just started. */
void DynDirector_LevelStart(void);

#ifdef __cplusplus
}
#endif
#endif
