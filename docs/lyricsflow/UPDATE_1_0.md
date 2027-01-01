# LyricsFlow 1.0 -> LyricsForge (2026-12-31)

Source: `LyricsFlowNew.jar` (fabric.mod.json: LyricsFlow `1.0+1.21.11`, author **cmonmanx** - the creator earlier
credited here as 374m; MIT; the jar also carries `LICENSE-BEDROCKFORGE-MIT.txt`, "Copyright (c) 2026 Novak"). Sent to
Novak by the creator. sha256 `b7bbd4822b59344b07b10032ab3ddad806098c65c3370078d9512400178bbe67`. Not committed.
Class names in this build are obfuscated (`Il1O`, `lI00` ...); strings and public API names are not. Decompiled with
Vineflower 1.11.1 for reading only.

## What did not change (checked, not assumed)
The jar's own `parseLrc` / `parseYrc` / `spread`, `TitleCleaner` (`clean`, `mainArtist`, `fold`, `splitYoutube`,
`variants`) and `Anim` (`hash01`, easings) were run on `tests/lyrics/fixtures` with `tools/LyricsGolden/Golden.java`
(class names swapped: `lI00`, `II01`, `IlI1`, `l1I1`): the output is byte-identical to `golden_java.json`. The lyric
model, parsers, word timing and title cleaning are the ones LyricsForge already matches.

## New in 1.0 and ported
| LyricsFlow 1.0 | LyricsForge | State |
|---|---|---|
| Ten skies (its presets 34..43): Vortex, Plasma, Kaleidoscope, Hologram, Twin Suns, Crystal, Fireworks, Giant Planet, Biolume, Meteor Shower | presets **48..57** (`SkyPresets.inc`; 34..47 are LyricsForge skies). ids `vortex plasma kaleido hologrid twin_suns crystal fireworks saturn biolume meteor_shower` (`meteor` is the LyricsForge painted sky). RF `shaders/live_sky.hlsl`: the ten functions ported mechanically (same rewrites as 2.1 / 2.2), drawn by the classic path. In the sky grid right after the realistic five. **Not** in the curated / mood pools, and held out of the Sky module's Shuffle (`kNotYet` in Runtime_win.cpp) until Novak has seen them; pickable under Sky > More skies (34..43). | unit-tested; **seen in game** |
| "Sky lyrics follow your view" (`skyFollow`) | `Config::skyFollow` (default off = today's behaviour), `Scene::update`: past 26 deg the line turns after you, height eases to where a new line would sit. Panel: Lyrics > "Follow view" (beside "Floating words") | unit-tested; **seen in game** |
| Crosshair shapes X, Square; Rainbow colour | Custom Crosshair module: styles "X", "Square", colour "Rainbow" (3 s wheel, 85 % saturation, as in the mod) | **seen in game** |
| Menu color (12 dots) | `Config::menuColor`, Panel > More > "Menu": the panel's accent, cards and edges follow it | unit-tested; **seen in game** |
| Search settings | the Bedrock Forge menu's search also lists LyricsForge settings (`Panel::settingsIndex()`, ~100 rows) and opens the panel on that page (`win::requestPanelAt`) | index unit-tested; **seen in game** |
| Sources YT Music, SoundCloud | `Source::YtMusic`, `Source::SoundCloud` (+ `sourceMatches`) | unit-tested |
| Fonts | the nine LyricsFlow lyric fonts we never built: Courgette, Damion, Grand Hotel, Marck Script, Norican, Quicksand, Syne, Yellowtail, Yesteryear (TTF + licence in `third_party/lyricsflow/fonts`, atlases in `resources/lyricsflow/fonts`) | atlases built; installed by hand on the PC; Syne and a script font **seen in game**, the other seven not looked at one by one |

## In 1.0, already here
- The seven death animations (Chains of the Deep, Blackjack, Tentacles, Lightning Ash, Giant Hand, Hungry Chest,
  Executioner): RF `shaders/death_scenes.hlsli` scenes 0..6. Same seven in 1.0.
- Keys / CPS on screen, corner music player, Lyrics on/off, Snow with any sky, the 2.2 skies, YT Music naming.

## In 1.0, not ported
- Five cosmetic slots / the hat list / cosmetics sharing (ntfy.sh): Bedrock Forge has its own cosmetics.
- Spotify Web API login + tutorial: Windows media session is used instead.
- "Game settings" on the Performance page (render distance, max FPS, clouds, particles, entity shadows, VSync): Java
  video options.
- UI sound style "Serious" (5 new .ogg): the panel plays no sounds in this port.
- **Emotes: there are none in this jar** (no class, string or asset).

## Upstream preset values that differ from ours (left alone - ours were tuned in game)
`neon_city` stars 0.3 (ours 0), `frost` top/horizon 0x0A1A30 / 0x5F94C8 + stars 0.8, `prism` 0x070414 / 0x1A1036 +
stars 1.2 + shooting stars, `aquarell` 0xE6C8E8 / 0xFFE4D2 + petals, several top colours a shade off.

## Seen in game (2026-12-31, RF 137e235 + BF e5b4cb9, test island, 3840x2160, sky quality Fast)
- All ten skies draw and match the offline renders of the original shader (shots\lf10\sky_*_a/b.jpg, via the demo
  file's sky tour). 170 - 195 FPS while looking up at them (the same spot shows ~230 with a Living Sky and the camera
  level - not a like-for-like number). No crash, no hang report, log clean.
- Twin Suns: the two suns sit low (el 9 and 4.5 deg): from inside a map they can be behind blocks, and the zenith is
  the preset's dark top colour - looking straight up it reads as a dark patch on a red sky. That is the mod's own look.
- Follow view: with it on, the line that was up before a 90 deg turn is back inside the view ~1.5 s later (3 of 3
  turns); with it off the old line stays behind and only new lines appear in view.
- Panel: Lyrics page shows "Floating words | Follow view"; More page shows the twelve Menu dots; pink and teal recolour
  switches, selected buttons and the rim; back to purple with 0. The Sky page lists Vortex as tile 6.
- Menu search: Right Shift > Mods, typing "words" lists 16 LyricsForge settings ("Floating words - LyricsForge >
  Lyrics" ...); clicking "Words leave" closes the menu and opens the panel on FX > Words.
- Crosshair: X, Square and Rainbow (white -> green between two grabs 1.2 s apart) draw.
- NOT checked in game: YT Music / SoundCloud as sources (nothing in the panel picks a source; unit tests only), the
  seven other new fonts one by one, the new skies on Hive, the new skies' cost against each other.

## Second round (2026-12-31 evening): Riptide in Rain, source picker, shuffle
- **Riptide in Rain** (module `riptide_rain`, Visual, off by default; "Also without rain", spin speed). How it is built:
  `packs/BFCosmetics/animations/bf_riptide.animation.json` redefines `animation.humanoid.base_pose` with a `root` bone
  turn and offset read from `v.bf_rx / bf_ry / bf_rz / bf_py / bf_pz` (`?? 0`, so nothing moves without the client);
  Modules.cpp writes those on every player each frame while the module is on and it rains (`Dimension::mWeather`
  rain level). Head first = tilt +90, bone order x-y-z, z offset `+c sin(tilt)` (all three seen in game from a top
  view; build e05363b: chest stays over the feet, dry = standing, `/weather rain` = spinning, clear = standing
  again). **Needs the BF Cosmetics pack on**, like No Hands. First person is untouched (that state does not play
  base_pose). Not checked: other players (nobody else in the test world), Hive, the inventory doll.
  - Dead end, do not retry: a hook on `ActorRenderDispatcher::render` (6-argument overload) that edited the top of
    `camera.worldMatrixStack` ran once a frame for the player (pos / camera / rot all 0) and changed nothing on screen.
- **"Music from"** choice on the LyricsForge module (Any app, Spotify, Browser / YouTube, Apple Music, YT Music,
  SoundCloud) - in game: choice 4 wrote `"source": "YTMUSIC"` to lyricsflow.json, 0 wrote `"ANY"`. Not checked with
  the apps themselves playing.
- The ten 1.0 skies are in the Sky module Shuffle pool (Novak asked; PR #238).
- **All nine 1.0 fonts seen in game** (BF e05363b, Flamingo demo at 66.5 s, speed 0.3, autoFont off): courgette, damion,
  marck, norican, quicksand, yellowtail, yesteryear drawn in their own face on the English lines (grandhotel and
  syne were seen in the first round). Japanese lines fall back to the CJK face, as before. Note for the next test:
  the silent demo only produced lyrics for Flamingo; "Rick Astley - Never Gonna Give You Up" showed no lines at all
  (not looked into - lookup or cache).
- **Hive hub pass** (2026-12-31 ~20:43 local, BF db25516 main + RF b2a90fb, seq_lf10_hive.json, shots\hive\lf_*.jpg):
  sky mode 0 + "More skies" 34..43, 7 s each: every shot shows a LyricsFlow 1.0 sky over the hub (vortex, crystal,
  fireworks, biolume, meteor shower plain to see; with a 7 s gap some shots still show the sky before, so not all
  ten are matched one to one). Flamingo demo in Yesteryear drew in the sky. 107-183 FPS, no ERR line in the game log.
  Riptide in Rain switched on there changes nothing, as expected: BF Cosmetics is not a global pack (Novak has not
  said to make it one). Left with sky.mode 2, more 0, riptide off, lyrics off; game on Play > Servers.
  Not done: a Hive game (only the hub), video capture.
