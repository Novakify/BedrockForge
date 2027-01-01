# Notice

**Renderer Foundation** is a modified version ("fork") of **BetterRenderDragon**.

- Original work: BetterRenderDragon, Copyright (C) ddf8196 and the BetterRenderDragon contributors
  (DDF/ddf8196, ENDERMANYK, Shrey, Arctrometa, jqms and others - see the git history of this branch).
  Upstream: https://github.com/ddf8196/BetterRenderDragon
- Modifications: Copyright (C) 2026 Novak (Bedrock Forge project).

Both are licensed under the **GNU Affero General Public License v3** (see `LICENSE`). The full upstream history
is kept in this branch. If you distribute this mod (or let people use a modified version over a network),
you must also offer its complete source code under the same licence.

## What changed from BetterRenderDragon v1.4.4 (2026-10-21)
- Rebuilt as a **LeviLamina client mod** for Minecraft Bedrock **1.26.51.01** (GDK/Win32) instead of a UWP-era
  injected DLL. Game functions come from LeviLamina's symbol table instead of per-version byte signatures.
- **MaterialBinLoader**: the 1.20/1.21 `readFile` signature hook is replaced by a version-independent file-open
  redirect; resource-pack materials are still fetched through `ResourcePackManager::load` like upstream.
  New: shaderpack folders (`mods/RendererFoundation/shaderpacks/<pack>`) selectable in the overlay.
- **Reload shaders**: upstream's frame-discard + shader-blob free used 1.20/1.21 struct offsets; the 1.26 port uses
  `MinecraftGame::cleanReloadMaterials` (experimental).
- **Vanilla2Deferred / Force Deferred Technical Preview** removed: on 1.26 the deferred renderer ships as
  Vibrant Visuals, so the overlay switches the real graphics mode (only where the game allows it).
- **Overlay**: ImGui via a throw-away D3D12 probe (works even if the swapchain already exists), Present + Present1
  hooks, D3D12 queue captured from `ExecuteCommandLists`, Win32 input instead of WinRT. Options live in the mod's
  config folder (`config/RendererFoundation.json`).
- Removed bundled Detours / ImGui / GSL copies (xmake packages instead).

## Spatial GUI + Cinematic Interactions (ported into this mod)
The in-world container screens (`src/SpatialPanel.cpp`, `src/SpatialCamera.cpp`) and the station scenes
(`src/Cinematic.cpp`, `src/CinematicGame.cpp`, `src/HammerModel.h`) are C++ ports of two Java Edition mods. Their
code is used under the MIT licence; the notices below are kept as those licences require.

### Spatial GUI
- Original work: **Spatial GUI** by **tastytrash** - https://github.com/tastytrash/Spatial-GUI
- Licence: MIT License, Copyright (c) 2026 tastytrash.

### Cinematic Interactions
- Original work: **Cinematic Interactions** by **Southware** - https://github.com/dcvke/CinematicInteractions
- Licence: MIT License, Copyright (c) 2026 Southware.

### "Just a Hammer" (the anvil scene's hammer, `src/HammerModel.h`)
- Creator: **RDiamonds** - https://sketchfab.com/3d-models/just-a-hammer-0b069177ed664af1b8efec018bc55cee
- Licence: Creative Commons Attribution 4.0 International (CC BY 4.0) - https://creativecommons.org/licenses/by/4.0/
- Changes: Cinematic Interactions converted the glTF geometry to Minecraft JSON, remapped the UVs, renamed the
  textures and adjusted scale and grip; this port converts that JSON model and its textures into a C++ header
  (`tools/gen_hammer.py`). The source textures are unchanged. No endorsement by the creator is implied.

### MIT License (applies to the Spatial GUI and Cinematic Interactions code named above)
Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Block textures shown in the scenes (the grindstone's wheel, the stonecutter's blade) are read at runtime from the
game's own installed resource pack; none are redistributed here. Minecraft is a trademark of Mojang Studios / Microsoft.

## LyricsFlow (world-space lyrics) - personal-use port
`src/LyricsPass.*`, `src/LyricsCamera.*`, `shaders/glyph.hlsl` draw the lyric text Bedrock Forge builds from its port of
**LyricsFlow v2.0 by 374m** (MIT; modification permitted for Fernando's personal use only, not distributed). The RF
code here is original; see Bedrock Forge `third_party/lyricsflow/NOTICE.md` for the full credit and licences.

LyricsFlow 1.0 (2026-12-31): `shaders/live_sky.hlsl` also holds its ten new skies (Vortex, Plasma, Kaleidoscope,
Hologram, Twin Suns, Crystal, Fireworks, Giant Planet, Biolume, Meteor Shower; presets 48..57 here, 34..43 in the mod),
ported from the 1.0 jar's `live_sky.fsh` (author cmonmanx / 374m, MIT; sent to Novak by the creator).

## Anime4K (video screen upscaling)
`shaders/anime4k.hlsl` and `src/Anime4KPasses.h` are generated by `tools/gen_anime4k.py` from the Restore CNN and
Upscale CNN x2 (S / M) shaders of **Anime4K by bloc97** (https://github.com/bloc97/Anime4K), MIT License,
Copyright (c) 2019-2021 bloc97 - full text in `third_party/Anime4K-LICENSE.txt`. The network weights are Anime4K's;
the HLSL conversion and the capture / screen code (`src/Screen*.*`, `shaders/screen.hlsl`) are original.

## Death scenes 7-15 - Finishers, Ragdollified, Sable Ragdolls - personal-use ports

Kill animations added to the World FX shuffle (shaders/death_scenes_ext.hlsli, tables baked by
tools/gen_death_tables.py into shaders/death_tables.hlsli). Used with each author's permission as reported by Novak,
for Fernando's personal use only, not distributed; the original mods are not relicensed.

- **Finishers 1.0.0 by akeresmods** (Fabric 1.20.1, MIT): First Finisher, Shield Counter, Quick Finisher 4 (headbutt),
  Quick Finisher 5 (kick) and the Ultimate Attack. The mod's own animation clips are sampled into the tables; the
  effects are rebuilt in the World FX pass.
- **Ragdollified 1.2.2 by raiiiden** (NeoForge, custom licence): its JBullet ragdoll recreated with Bullet (pybullet)
  offline, including the torn limb, and baked.
- **Sable Ragdolls 0.8.1 by Leonardoinc22** (NeoForge, Apache-2.0): its limp ragdoll fall and roll, simulated and baked
  the same way.
- **Sounds**: the death scenes play the mods' own .ogg files (Finishers' victim cry, sword swing and quick punches;
  Sable Ragdolls' impact / small impact), embedded in src/DeathSoundsData.h and played by src/DeathSounds.cpp.

## Death scenes 16-81 - Finishers 2, Epic Fight - personal-use ports

Same terms as above: used with each author's permission as reported by Novak, for Fernando's personal use only, not
distributed; the original mods are not relicensed.

- **Finishers 2.0.0 by kyryi / dulimo** (made with MCreator; All Rights Reserved): all 40 death effects and the 9
  special finishers, rebuilt as World FX effects (shaders/death_scenes_f2.hlsli, death_scenes_f2s.hlsli,
  death_mats.hlsli). No code or assets of the mod are copied; its specials play inside a bubble round the kill instead
  of taking over the camera. Its sounds are vanilla Minecraft's, so these scenes are scored with the .ogg files above.
- **Epic Fight 21.17.3.1 by Yesman, Gui, Asan, Wayfarer (squoshi), Fori and Ellet** (code GPL-3.0, assets All Rights Reserved - the animations are assets): 17 weapon-skill animations
  (The Guillotine ... Greatsword Slam) are converted from the mod's armature animation files by
  tools/gen_death_tables.py into the baked clip table; the phantom that performs them, the weapons, trails and the
  finishing effects are drawn in shaders/death_scenes_ef.hlsli. The phantom wears your own skin when Bedrock Forge sends it.
- The baked clips and ragdolls live in a texture (t5, src/DeathClipData.h) rather than shader constants.

## stb_vorbis

third_party/stb/stb_vorbis.c - Ogg Vorbis decoder by Sean Barrett, public domain (or MIT, its choice); used to decode
the death scene sounds.
