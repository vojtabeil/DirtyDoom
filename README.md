# DirtyDoom

**DirtyDoom procedurally dresses the original DOOM levels.** It reads each map and generates the detail id Software never had room for: grime, wear, pipes and ducts, dripping leaks, steam, debris, warning tape, and, as hell bleeds into our world, flesh, bile and gore. The levels keep their layout, gameplay and lighting. They just look lived-in, abused and slowly infected.

The result is deterministic. A map always looks the same, every time and on every machine, but no two rooms are alike, because every detail is chosen from what surrounds it.

DirtyDoom is a fork of [Tuin-Doom-Enhanced](https://github.com/tuin-boop/Tuin-Doom-Enhanced), which builds on [Duct-Tape DOOM / DERP](https://github.com/robongrui/duct-tape-doom) and its Vulkan renderer with real, destructible map geometry. DOOM and Ultimate DOOM are supported, and DOOM II too.

![E2M2, vanilla vs DirtyDoom: the corruption begins](docs/images/e2m2-corruption-begins.jpg)

## The idea

Classic DOOM maps are clean boxes with one texture per wall. DirtyDoom treats them as a scene description and fills them in the way an environment artist would:

- **Context drives everything.** The generators look at textures, sector heights, light levels, liquids, doors, steps and the shape of each room. A tech wall gets conduits and stains, a stone wall gets scree and gravel at its foot, a step gets worn edges or hazard tape, and a pipe over a floor gets a leak and a puddle.
- **A corruption gradient tells the story.** Every sector gets a corruption value from 0 to 1. It is based on the episode and map, and it spreads outwards from hellish textures and flats (skin, gore, fire, pentagrams, blood and lava). E1 stays mostly grimy UAC tech. Corruption creeps in at the end of E1 and through E2. E3 and E4, and DOOM II's city and hell maps, are overgrown. Each generator reads the gradient, so the same pipe drips rusty water in E1, acid in E2, and blood or bile in hell.
- **The original look leads.** The sector lighting of the original game stays the main light. Added and baked light only supports it. Detail is subtle and dirty rather than shiny.
- **Stable randomness.** Every choice comes from integer hashes of the map data, never from the game's RNG. The simulation, demos and saves stay untouched and in sync.

## What gets generated

| Layer | What it adds |
|---|---|
| Wear and grime | Dirt, stains, scratches, rust and soot on floors, walls and ceilings, denser in hell. There are about as many wall marks as a real building would have (roughly one per 10 m in early tech areas). |
| Flesh layer | Flesh growth on walls, floors and ceilings in corrupted sectors: membranes, veins and a slow pulse. |
| Flesh props | Cocoons, corner masses, membranes, bone, pustules and viscera piles as 3D props. |
| Bile and gore | Bile pools and trails, blood stains, drag trails, claw streaks and wall splatters, placed where monsters live and die. |
| Infrastructure | Pipes, ducts, conduits, cables and cable trays routed along walls and ceilings, with valves, junction boxes and broken runs. In hell they turn into creeping tendrils. |
| Pipe drips | Leaks from pipes and ducts with streaks and puddles. The liquid follows corruption: water and rusty water, then oil and acid, then blood, ichor, bile and pus. |
| Steam and rifts | Wall vents, floor grates, ceiling exhausts and pipe leaks in tech areas, and glowing, smoking hell rifts in corrupted ones. |
| Stone debris | Gravel, cobbles, stone piles, boulders and sand at stone and rock walls. |
| Safety markings | Hazard tape on step edges and fall-hazard signs at big drops, in early tech areas only. |
| Edge wear | Blunted, eroded edges on steps, ledges and pit rims in later and natural areas. This changes the rendering only, never collision. |
| Barrels | Acid spills around barrels, and multi-stage explosions: an acid burst, splatter, ignition, a fireball, burning patches and a charred crust. |

Every layer can be switched off or tuned in the **F4** graphics menu, and `-corruptiondebug` shows the gradient in false colour.

| | |
|---|---|
| ![E1M3](docs/images/e1m3-tech-base.jpg) | ![E3M3](docs/images/e3m3-flesh.jpg) |
| E1M3: grimy tech base, hazard tape at the drop | E3M3: flesh growth, gore and viscera |
| ![E4M2](docs/images/e4m2-worn-stairs.jpg) | ![DOOM II MAP15](docs/images/doom2-map15-city.jpg) |
| E4M2: worn stair edges, hell light | DOOM II MAP15: the city, already infected |

The left half of each image is the original software renderer, the right half is DirtyDoom, with the same camera.

## Iconic scenes

The places every DOOM player knows, from their start positions.

**E1M1, Hangar.** The very first room of DOOM.
![E1M1](docs/images/iconic/e1m1-hangar.jpg)

**E2M8, Tower of Babel.**
![E2M8](docs/images/iconic/e2m8-tower-of-babel.jpg)

**E3M1, Hell Keep.**
![E3M1](docs/images/iconic/e3m1-hell-keep.jpg)

**E3M8, Dis.**
![E3M8](docs/images/iconic/e3m8-dis.jpg)

**DOOM II MAP13, Downtown.**
![MAP13](docs/images/iconic/map13-downtown.jpg)

**DOOM II MAP30, Icon of Sin.**
![MAP30](docs/images/iconic/map30-icon-of-sin.jpg)

**[The full gallery](docs/GALLERY.md)** has more: E1M2, E1M3, E1M5, E2M1, E3M3, E4M1, MAP11, MAP20, MAP29 and others.

## Also in this fork

- **Dynamic music from the newer DOOM games (optional).** In **F4 > Sound > Music mode**, the adaptive soundtrack of **DOOM (2016)** or **DOOM Eternal** plays straight from *your own* Steam install. It rises from ambient to heavy combat and boss music as monsters hunt you. A combined mode plays DOOM (2016) in E1–E2 and DOOM II MAP01–11, and Eternal in E3–E4 and DOOM II from MAP12. DOOM Eternal's original main menu theme plays on the title screen, and its end-of-level music on the intermission screen. **No music is included in this repository**, and without the games installed the original music plays. The Wwise player is a C++ port of the author's own DoomMusic player. The Dark Ages (Wwise Opus) is not supported yet.
- **Voxel models (optional).** These load [Cheello's Voxel Doom](https://www.moddb.com/mods/voxel-doom-ii) with `-voxeldoom <pk3>` (version 2.1 covers DOOM and DOOM II). The pack is not included, and only its voxel models are used.
- **Tuned lighting and damage.** The original sector light leads, with gentle added and baked light. Rockets leave scars on undamaged walls, and real wall damage needs repeated hits.
- **Classic cheats work again** with the fork's extra key bindings (IDDQD, IDKFA, IDCLEV and the others), including IDCLEV in DOOM II.

Everything else (the Vulkan renderer, destructible solid maps, Fluid Weapons, the HUD, the PDA, LAN play and more) comes from Tuin-Doom-Enhanced and Duct-Tape DOOM. [The upstream Tuin README](docs/TUIN-README.md) describes it.

## Building and running

Windows, with Visual Studio 2022 or 2026 (C++ and CMake) and the Windows SDK. The shaders need `glslang` and `spirv-cross`.

```powershell
cmake -S duct-tape-doom-main -B build -A x64 -DDOOM_BUILD_SDL=ON -DDOOM_RENDER3D=ON `
      -DDOOM_GLSLANG="C:/path/to/glslang.exe" -DDOOM_SPIRV_CROSS="C:/path/to/spirv-cross.exe"
cmake --build build --config Release --target doom
```

Run it with your own IWAD. No commercial game data is supplied.

```powershell
build\Release\doom.exe -windowed -solidmaps -iwad "C:\path\to\DOOM.WAD"  [-voxeldoom cheello_voxels_v2_1.pk3] [-warp 1 1]
build\Release\doom.exe -windowed -solidmaps -iwad "C:\path\to\DOOM2.WAD" [-warp 01]
```

`-solidmaps` turns on the solid, destructible map geometry that several generators build on. [BUILDING.md](BUILDING.md) has the upstream build notes, tests and the single-exe launcher.

## Repository layout

| Path | Contents |
|---|---|
| `duct-tape-doom-main/` | The game: the DOOM engine and the 3D renderer. The procedural generators are in `platform/scene3d/` (`corruption.cpp`, `wear.cpp`, `infrastructure.cpp`, `pipe_drips.cpp`, `steam.cpp`, `bile.cpp`, `flesh_props.cpp`, `detail_props.cpp`, `detail_cards.cpp`, `safety_markings.cpp`, `edge_wear.cpp`, `barrel_fx.cpp` and others). The dynamic music is in `platform/audio/dynmusic/`. The fork's changes are marked `[personal]`. |
| `solid-volume/` | The solid map geometry library (map source, volume carving, scene) shared by the game, with its tests and viewer. |
| `launcher/`, `dependencies/`, `test-maps/`, `licenses/` | From upstream: the launcher, vendored dependencies, test maps and licence texts. |
| `docs/` | Documentation, the upstream README, release notes and images. |

## Credits and licence

- **Duct-Tape DOOM / DERP** by Robert Heidenreich: the engine, renderer, lighting and solid maps.
- **Tuin-Doom-Enhanced** by tuin-boop: the base of this fork.
- **id Software**: the DOOM source, released under the GPL.
- **MR's Fluid Weapons** (mickromash and contributors) and **FluidMonsters**: these are bundled upstream, and their credits are in [launcher/mods](launcher/mods).
- **Cheello**: the Voxel Doom models, which are not included and are loaded only from your own copy.
- **vgmstream** and **ww2ogg**: the Wwise Vorbis codebooks and rebuild logic used by the music player. [THIRD_PARTY.md](duct-tape-doom-main/THIRD_PARTY.md) lists all third-party code.

DirtyDoom is released under the **GNU GPL v3** (see [LICENSE](LICENSE)). Third-party components keep their own licences in [licenses/](licenses). DOOM, DOOM II, DOOM (2016) and DOOM Eternal are trademarks of id Software. Their game data and music are not part of this project, so you need your own copies.
