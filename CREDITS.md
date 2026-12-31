# Bedrock Forge - credits and licences

Bedrock Forge is made by Novak (Novakify). It builds on other people's work; this file says whose and under what terms.
Each licence text ships next to the part it covers (paths below).

## The client mod (mods/BedrockForgeCore)
| Part | From | Licence | Where the text is |
|---|---|---|---|
| Mod loader and game symbols | LeviLamina (LiteLDev) | LGPL-3.0 | installed separately through LeviLauncher |
| Lyrics (LyricsFlow port: lyrics in the world, panel icons, live sky shader) | LyricsFlow v2.0 / 2.1 / 1.0 by 374m (cmonmanx) | MIT | `resources/lyricsflow/licenses/` |
| Lyrics fonts (Inter, Noto Sans JP and the display fonts) | Google Fonts authors | SIL OFL 1.1 / Apache 2.0 | `resources/lyricsflow/licenses/fonts/`, `resources/lyricsflow/fonts/` |
| Avatar script VM | Lua 5.2.3, Lua.org, PUC-Rio | MIT | `third_party/lua52/README.md` (source tree) |
| Avatar format support (FiguraBridge reads Figura avatars) | Figura file format; no Figura code is included | - | - |

## Renderer Foundation (mods/RendererFoundation)
| Part | From | Licence | Where the text is |
|---|---|---|---|
| The renderer mod itself | fork of BetterRenderDragon by ddf8196 and contributors | GNU AGPL v3 | `LICENSE`, `NOTICE.md` |
| In-world container screens | Spatial GUI by tastytrash | MIT | `NOTICE.md` |
| Station scenes | Cinematic Interactions by Southware | MIT | `NOTICE.md` |

Renderer Foundation is AGPL: whoever receives the mod must be able to get its complete source. It is the
`worldfx/rf` branch of the project repository.

## Packs that ship with the client
| Pack | From | Licence / terms |
|---|---|---|
| Cloud Sea by Novak (block, item and bed textures) | Faithful 32x (Bedrock) by the Faithful team, colour-graded, material ids added | Faithful licence, `FAITHFUL_LICENSE.txt` and `CREDITS.txt` in the pack |
| World FX Materials, BF Cosmetics, Bedrock Forge Impact, LyricsFlow Glass Hotbar | made for Bedrock Forge | - |

## Before a public release
The notes inside the source tree still record some permissions as "personal use only" (LyricsFlow in
`third_party/lyricsflow/NOTICE.md`; several creators in the Blue Lock pack's `CREDITS`). Those lines have to be
replaced with the permission each author actually gave, in the author's own terms, before anything is published.

Minecraft is a trademark of Mojang AB / Microsoft. Bedrock Forge is not affiliated with or endorsed by them.

## Weather sounds
The rain loop, the thunderstorm loop and the thunder claps in `resources/client/sounds/weather` were generated with
ElevenLabs Sound Effects (eleven_text_to_sound_v3) from Novak's ElevenLabs account on 2026-12-29.

Checked on 2026-12-30:
- the account is on the paid Creator plan (active). ElevenLabs' publishing rules give every paid plan a commercial
  licence for what is generated while the plan is paid; the free plan has none.
- the Sound Effects terms (elevenlabs.io/sound-effects-terms, Exhibit 4) allow the output inside "games, applications,
  and other productions", combined with other material, and forbid handing it out on its own as "isolated audio files
  or samples". So: the sounds ship inside the mod only - never as a separate sound pack or download.
- not settled: ElevenLabs excludes "Beta Services" from commercial use, and their pages do not say whether the sound
  model used here counts as one. Ask ElevenLabs support (or check the model's page) before a PAID public release; a
  free closed beta is not a commercial use.
