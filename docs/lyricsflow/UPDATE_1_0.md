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
| Ten skies (its presets 34..43): Vortex, Plasma, Kaleidoscope, Hologram, Twin Suns, Crystal, Fireworks, Giant Planet, Biolume, Meteor Shower | presets **48..57** (`SkyPresets.inc`; 34..47 are LyricsForge skies). ids `vortex plasma kaleido hologrid twin_suns crystal fireworks saturn biolume meteor_shower` (`meteor` is the LyricsForge painted sky). RF `shaders/live_sky.hlsl`: the ten functions ported mechanically (same rewrites as 2.1 / 2.2), drawn by the classic path. In the sky grid right after the realistic five. **Not** in the curated / mood / shuffle pools until Novak has seen them. | unit-tested; shader compiles with dxc (PSSky, PSSkyGame); **not seen in game** |
| "Sky lyrics follow your view" (`skyFollow`) | `Config::skyFollow` (default off = today's behaviour), `Scene::update`: past 26 deg the line turns after you, height eases to where a new line would sit. Panel: Lyrics > "Follow view" (beside "Floating words") | unit-tested; not seen in game |
| Crosshair shapes X, Square; Rainbow colour | Custom Crosshair module: styles "X", "Square", colour "Rainbow" (3 s wheel, 85 % saturation, as in the mod) | CI only |
| Menu color (12 dots) | `Config::menuColor`, Panel > More > "Menu": the panel's accent, cards and edges follow it | unit-tested; not seen in game |
| Search settings | the Bedrock Forge menu's search also lists LyricsForge settings (`Panel::settingsIndex()`, ~100 rows) and opens the panel on that page (`win::requestPanelAt`) | index unit-tested; menu part CI only |
| Sources YT Music, SoundCloud | `Source::YtMusic`, `Source::SoundCloud` (+ `sourceMatches`) | unit-tested |
| Fonts | the nine LyricsFlow lyric fonts we never built: Courgette, Damion, Grand Hotel, Marck Script, Norican, Quicksand, Syne, Yellowtail, Yesteryear (TTF + licence in `third_party/lyricsflow/fonts`, atlases in `resources/lyricsflow/fonts`) | atlases built; not seen in game |

## In 1.0, already here
- The seven death animations (Chains of the Deep, Blackjack, Tentacles, Lightning Ash, Giant Hand, Hungry Chest,
  Executioner): RF `shaders/death_scenes.hlsli` scenes 0..6. Same seven in 1.0.
- Keys / CPS on screen, corner music player, Lyrics on/off, Snow with any sky, the 2.2 skies, YT Music naming.

## In 1.0, not ported
- **Riptide in rain** (every player model spins like a riptide throw while it rains): needs a hook on the player
  model's render transform that does not exist yet; not written blind four days before the beta.
- Five cosmetic slots / the hat list / cosmetics sharing (ntfy.sh): Bedrock Forge has its own cosmetics.
- Spotify Web API login + tutorial: Windows media session is used instead.
- "Game settings" on the Performance page (render distance, max FPS, clouds, particles, entity shadows, VSync): Java
  video options.
- UI sound style "Serious" (5 new .ogg): the panel plays no sounds in this port.
- **Emotes: there are none in this jar** (no class, string or asset).

## Upstream preset values that differ from ours (left alone - ours were tuned in game)
`neon_city` stars 0.3 (ours 0), `frost` top/horizon 0x0A1A30 / 0x5F94C8 + stars 0.8, `prism` 0x070414 / 0x1A1036 +
stars 1.2 + shooting stars, `aquarell` 0xE6C8E8 / 0xFFE4D2 + petals, several top colours a shade off.
