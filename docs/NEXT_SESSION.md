# Addendum 12 (2027-01-01 ~05:25 local, overnight: thunderstorm) - READ FIRST

On the PC: **BF 67ad532 (main), RF 800a4f9 (worldfx/rf)** = PRs 250 + 251.
- **Storm crash fixed (PR 250).** Reproduced 2 of 2 (storm on, look straight down, Sky on): a command list failed to Close (0x80070057), device removed.
  Two causes: what RF remembered of a command list survived its Close (pipeline, targets, heaps, root arguments), so the looking-down fallback put a
  dropped pipeline on a fresh list; and applySkyMode said setTargetsWanted(false) while the storm / haze still needed the targets. Now
  `forgetList` at Close, the fallback only uses what the game bound in this recording, and "wanted" is said every frame.
  After: the same steps clean, 342 random switches in ~8 min and 86 more on the merged build, no crash. Not run on Hive.
- **Storm with clouds off and looking down**: targets learned from the game's sky draw (`noteSkyDraw`). Seen in game.
- **Mirror puddles** under a storm show its dark deck where the mirror image is off screen (was flat light grey). Seen.
- **Hide Clouds** module (Atmos.txt `no_clouds`), Fast puddles default, looks go live while the menu is open, safe mode message (PR 251). All seen.
- OPEN: in safe mode the Cloud Sea / Novak Glass BLOCK shaders stay on without their sky pass (pink blocks). One of seven screenshots in the
  first storm run had no hand / HUD for that frame; not seen again. The release folder is older than main.
- Switching skies with config/test.txt changes shaderpack.txt and WorldFx.txt: put both back after a soak.

# Addendum 11 (2026-12-31 ~22:00 local, pass 13: Novak's 8-item list) - READ FIRST

On the PC at the end: **BF 09227c6 (main), RF 29531b7 (worldfx/rf)**, installed over the release install (see below).
sky.mode 0, sky.quality 0, look_res 0. `lyricsflow.json` syncOffsetMs is **0** now (was 1600; copy:
config\lyricsflow.json.bak-1231-2110-offset1600). RF config holds blockres.txt (-1) and latesky.txt (1): test switches.

- **Installer run against the real instance** (20:06): `make_release.py` (run in the PC's device shell, it reaches GitHub)
  -> bf_demo_work\rel\BedrockForge-0.9.0-beta1 (399 MB), `Install-BedrockForge.ps1 -Instance 1.26.51.01 -NoPause`:
  with the game open it refuses ("Minecraft is running from this instance"); closed: 5.5 s, old mods moved to
  `<instance>\_BedrockForge_backups\20261231-200610` (all the dev DLL copies, _stage folders, logs), config + loadouts
  kept, six packs copied. Game then logs "Loading BedrockForgeCore v0.9.0", world loads (241 FPS), menu opens.
  **Version is 0.9.0** (xmake.lua; PR 241).
- **Hints for "Words come in" / "Words leave"** (PR 241): seen in game ("Words spin into place", "The old line floats up
  and away"). Pointer = the screen centre; `mouse dx dy` turns the view over the panel.
- **Look resolution now also thins the game's own block shader** (RF PR 242, merged): the block pipelines are bound with
  RSSetShadingRate 2x1 / 2x2 while Cloud Sea / Novak Glass is on and look_res > 0; taken off at every other pipeline,
  target change, clear and close. Hive BedWars lobby, 4K, Novak Glass, Performance, flipping config\blockres.txt 0 / 2
  every 14 s: **120-138 FPS without, 176-184 with**. Players, hand, HUD unchanged; the picture at 1280 wide looks the same.
  Not looked at 1:1, not in a match, not Cloud Sea.
- **A look picked mid-server over vanilla blocks** (PR 244, merged): Living Skies -> Cloud Sea in the Hive hub showed the
  glass city (BF reported "vanilla", RF kept the look of the session before). Now the sky is the look picked: seen
  Living -> Cloud Sea -> Novak Glass -> Living in the hub, each the right sky.
- **"Skipped World FX frames"**: only in the 5 s windows that hold a world change (loading). 21 windows of steady Hive
  play: 0.
- **Lyrics timing with real music (Apple Music)**: 4K capture with the PC's sound (volume was ~0.2 %, enough), a song
  change inside the clip. "Sunflower" (netease words): seven line starts against the vocal entries in the sound ->
  lines 0.3 s BEFORE the word with +1600 ms, i.e. Apple Music's reported position runs ~1.3-1.6 s behind the sound.
  **The +1600 is built in for Apple Music now** (PR 247, `appLagMs`), his Timing set to 0. **Correction: the
  second-song check ("liar", "within ~0.1 s") does not hold.** One line change sat near a loudness rise, the others were
  1-2 s off, and those rises repeat every 7.8 s (the beat, not the voice). So the evidence is ONE song, judged from
  loudness rises (not by ear), plus Novak's own +1600. Re-check by ear on 2-3 more Apple Music songs.
  Video time = wav time + 3.43 s (bf_run's MUX offset). tools: bf_demo_work\lyr_an.py.
  Not measured: Spotify, browsers (assumed 0).
- **Living Sky after the blocks - NOT merged** (branch `test-rf/late-sky`, CI builds to `rf-test-builds`): the dome
  deferred to the first draw after the blocks with a depth test. It draws right (sky, world, players, lyrics all as
  before) but **no FPS change**: Sharp 77-80 looking at the horizon, straight down or up, switch on or off. Either the
  dome still lands before the blocks (another list / targets) or Sharp's cost is not the covered pixels. Needs a log
  of what is drawn between the sky and the first block before another try. Fast stays the default (208-233 FPS).
- The game closed itself once (20:17:52, clicking Save & Quit on Hive): no crash dump, process still there 90 s
  later with no window. Not reproduced in the next identical run. Task Manager was open on the PC at the time.
- **The release folder (0.9.0-beta1) is older than main**: built from BF 72e6286 / RF 137e235, so it lacks PRs 242, 244,
  246, 247. Run make_release.py again on the current builds before anything is handed out.
- Apple Music cannot be driven by computer use (policy). The other chat did item 3 (fonts, Hive skies) and 4 (Riptide).

# Addendum 10 (2026-12-31 ~19:30 local, LyricsFlow 1.0 chat, second round) - READ FIRST
- PC: BF test build e05363b from `lf10/riptide` is installed and running (same code as main after PR #237; copy:
  bf_demo_work\BedrockForgeCore.e05363b.dll; the main build before it: BedrockForgeCore.e5b4cb9.dll). RF 137e235
  unchanged. Test island weather was set to rain and back to clear.
- PC files this chat changed: `development_resource_packs\BF Cosmetics\animations\bf_riptide.animation.json` (new);
  test island `minecraftWorlds\yfVv8SYn7k0=\world_resource_packs.json` now lists BF Cosmetics (was `[]`, copy beside
  it: `world_resource_packs.json.before-riptide`). com.mojang is a connected folder for this chat now.
- MISTAKE to know about: a second "Play" click landed on a world tile and opened the other Creative "My World"
  (was dated 12/20, underwater spawn). Nothing was run or built there; left with Save & Quit. Its date and thumbnail
  changed, so it is now the FIRST tile and the test island is the SECOND. Look at the list before clicking.
- Riptide in Rain, source picker, shuffle: docs/lyricsflow/UPDATE_1_0.md "Second round".

# Addendum 9 (2026-12-31 ~19:25 local, pass 12b: block-swap fix seen on Hive) - READ FIRST

Run in a quiet window of the other chat (its Riptide build BF 4501324 was installed; it holds main incl. 7b2f5f1). RF 137e235.
- **BF 7b2f5f1 verified on Hive.** Connected with Cloud Sea (log: "latest block shader open got CloudSea"), `set sky mode 2`
  in the hub, went to the BedWars lobby: sky stayed Cloud Sea over Cloud Sea blocks (log: "world look: NovakGlass ... the
  game's latest block shader open got CloudSea, 34 s ago"). Disconnected and connected again: Novak Glass sky AND blocks
  ("latest block shader open got NovakGlass, 1 s ago", opens 89 -> 161). Shots: shots\hive\s35.jpg, s37.jpg.
  FPS at Full resolution, 4K: Cloud Sea hub / lobby 90-107, Novak Glass hub 89-110.
  Not looked at: pack off (mode 0) -> 1 on a server.
- **Main Menu panorama captured again on the test island** (Cloud Sea sunset, 19:17); it shows behind the Play screen.
  The title screen itself (hand in the bottom face? band in the front face?) was not looked at.
- Leaving a server returns to Play > Servers, not to the title screen. The server list order changes between visits:
  screenshot before clicking a row.
- PC state: game on Play > Servers, sky.mode 0 (Living Skies, pack off), BF 4501324 (the other chat's), no test.txt left.

# Addendum 8 (2026-12-31 ~19:00 local, pass 12: module smoke on e5b4cb9, PC collisions) - READ FIRST

**The two chats collided on the PC three times in ten minutes (18:42, 18:44, 18:52).** Novak told this (release-audit)
chat "this one" drives; the LyricsFlow chat kept booting its Riptide build (PR 237, BF 6fd5368) anyway. This chat stopped
driving at 18:54. A note for the other chat is in bf_demo_work\_READ_ME_OTHER_CHAT_1846.txt. Before any run: blender
`list_jobs`, and start nothing while a bf_run / bf_boot / bf_lf10_boot job is running.

Done and seen on RF 137e235 / BF e5b4cb9 (4K, test island, Living Skies, sky quality Fast):
- **Module smoke pass, all 72 modules** on -> screenshot -> off (seq_smoke.json, 820 s, shots\sm_*.jpg, sheets
  shots\hive\sm0-2.jpg): no crash, no ERR line, game log clean, modules.json back to its state. FPS 96-166 over the run;
  the only modules under 110: Cyberspace 96, Cute World 102, Bokeh 104, Haze 110. One frame over 100 ms in 13.5 minutes.
  (`on pvp_coach` is still in the list; the module is gone and the line is ignored.)
- **Main Menu capture works end to end**: "capture" wrote the six faces (panorama_0..5.tga + .hdr) in 6 s and the title
  screen showed them after the next start. BUT it was fired by accident in the Hive hub (a stale test.txt line ran when
  the next world ticked), so **the title screen now shows the Hive hub, and whatever panorama was there before is
  overwritten**. Seen in that capture: the held item / hand is in the bottom face and there is a smeared vertical band in
  the middle of the front face. Capture again on the island, with the hand hidden, and look for that band.
- The atmosphere note reads "Cloud Sea - from your next world, or the next time you connect to a server" (seen).
- Hive hub on this build, Living Sky: 149-179 FPS.

NOT verified (game was closed under the run): **BF 7b2f5f1, sky follows the block look really loaded**, on Hive.
Check: sky mode 1, connect, lobby, `set sky mode 2`, next lobby / game -> sky must stay Cloud Sea over Cloud Sea blocks
and the log must say "latest block shader open got CloudSea"; reconnect -> Novak Glass for both. Also look at the case
mode 0 (pack off) -> 1 on a server: no pack open was served, so BF reports the chosen look and the Cloud Sea sky may
draw over vanilla blocks.

bf_run.py: a `test` step whose put fails ("put FAILED test.txt") leaves the OLD test.txt in config, and it runs when the
next world ticks - that is how the capture fired on Hive. test.txt is only read inside a world. Look for "put FAILED" in
the seq log and move a leftover config\test.txt into config\_to_delete before joining anything.

PC state when this chat stopped: the other chat's bf_lf10_boot was running with BF 6fd5368. modules.json sky.mode is 1
(Cloud Sea; it was 0) - set by this chat at 18:52 and not put back. Backup from before the smoke pass:
modules.json.bak-1231-1830-presmoke2. A desktop right-click menu may have been left open (a click landed after the game closed).

Still open for the beta (nothing below changed this pass): installer never run against the real instance + version string
0.2.0; LyricsForge timing with real music (syncOffsetMs +1600 in his file); LyricsFlow 1.0 leftovers (YT Music /
SoundCloud sources, seven new fonts one by one, the ten new skies on Hive) ; Novak Glass at Performance 108-120 FPS on
Hive (its own block shader); Living Sky shades pixels the world covers (Fast 233 / Balanced 148 / Sharp 84); hints for the
enter / exit animation names; 2 skipped World FX frames in 2.5 min on the Hive hub; the packs (another chat).
# Addendum 7 (2026-12-31 ~18:00 local, LyricsFlow 1.0 chat: installed + tested) - READ FIRST

A second chat (the LyricsFlow 1.0 port) installed builds and ran tests on the PC between 17:34 and 17:57 local while the
release chat was waiting on CI. What it left:

On the PC: **RF 137e235** (worldfx-rf-builds = PRs 231 + 233), **BF e5b4cb9** (builds = PRs 230 + 232 + 234). Game left
running in the test island ("My World", first tile), panel and menu closed.
- **modules.json: `sky.mode` is 0 (Living Skies)** - it was 2 (Novak Glass, from the look-resolution tests); set on disk
  before the boot so the Living Sky drew. `shaderpacks.settings.pack` went 16 -> 0 with it. Copy from before:
  bf_demo_work\modules.json.before-lf10 (and lyricsflow.json.before-lf10).
- **config\lyricsflow_demo.json had held a running Flamingo demo since 05:53** (not `{}` as Addendum 4 says): the
  Director was running its chorus skies the whole time, with no music, and that overrode `set sky more N` (every pick
  showed the red eclipse_heart scene sky). It holds `{}` now; the old files are in config\_to_delete.
- **bf_run.py's "demo" action cannot overwrite the demo file**: put() waits for a file in config to disappear, the mod
  never removes lyricsflow_demo.json, so the write fails after 4 s ("put FAILED"). Move the file into _to_delete first
  (or write it from the device shell). Not fixed in bf_run.py.
- New font atlases (courgette, damion, grandhotel, marck, norican, quicksand, syne, yellowtail, yesteryear .json + .png)
  were copied into mods\BedrockForgeCore\resources\lyricsflow\fonts by hand (the DLL install does not carry resources).
- The test world's time was set to midnight for the sky shots and back to noon. It is raining in that world (not ours).
- Test files: bf_demo_work\seq_lf10_*.json, shots\lf10\.

What was seen in game (4K, sky quality Fast): docs/lyricsflow/UPDATE_1_0.md, section "Seen in game".

# Addendum 7 (2026-12-31 ~17:40 local, pass 11) - READ FIRST

**Two chats are using the same PC.** At 17:23 another session wrote seq_lf10_*.json, lyricsflow.json.before-lf10 and
modules.json.before-lf10 into bf_demo_work and merged "LyricsFlow 1.0" (PRs 230, 234) into main. This session stopped
touching the PC at that point. Agree with Novak which chat drives the game before running anything.

On the PC when this session stopped: RF 66112c3, BF 3dcc51a, in a Hive BedWars match, sky.mode 2, look_res 0.
Built, NOT installed by this session: BF main e5b4cb9 (holds this session's 7b2f5f1 AND the other chat's LyricsFlow 1.0),
RF 137e235 (note wording only; merged while its PR check was still running - the build on worldfx/rf then passed).

- **Novak said yes to Performance as the PvP default**: PvP Preset on -> Atmos.txt look_res 2 (seen: 2 with it on, 0 off).
- **LyricsForge hint line seen in game**: "Sky reacts" -> "The sky moves and flashes with the music", "Beat pulse" ->
  "Words pulse with the beat". Fits. The enter / exit animation names (Pop, Fade, Shatter...) have no hint.
- **Block-swap bug, cause found on Hive** (new log line): a server opens the block shader once when you connect (hub: 73
  opens) and never again between its lobbies and games. Cloud Sea -> Novak Glass in the lobby: two worlds later still
  "latest block shader open got CloudSea, 89 s ago" = glass city sky over cloud blocks. A local world reopens it on
  every join. Fix (7b2f5f1, not seen in game): BF_LoadedAtmosphere reports the pack really opened, so RF's sky stays
  with the blocks; the note now says "from your next world, or the next time you connect to a server". A true mid-server
  swap needs the game to reload its materials - not attempted.
- **FPS in Performance, Hive BedWars at 4K**: with Cloud Sea blocks 150-169 (pass 2.4-3.1 ms even at quarter rate: the
  floor is the frame + depth copies); with Novak Glass blocks 108-120. The gap left is Novak Glass's own block shader.
- LyricsForge lyrics timing is still +1600 ms in his file.

# Addendum 6 (2026-12-31 ~16:40 local, pass 10: pass-9 builds installed and measured) - READ FIRST

On the PC: **RF 66112c3, BF 657ff57**. Game left on Play > Worlds. sky.mode 0, sky.look_res 0 (Full), sky.fade 1.
- Boots clean without the PvP module (215 FPS on the island, menu opens, log clean).
- **Look resolution, 4K, test island (still scene):** Cloud Sea Full 122 / Balanced 141 / Performance 152 FPS.
  Novak Glass Full 115 / Balanced 125 / Performance 141. 1:1 crops (shots\lr\cs_ab.jpg, ng_ab.jpg): Performance shows
  2 px steps on block edges and textures, glass rims still read, hand / HUD sharp.
- **Hive BedWars Solos, 4K, same match, flipping every 12 s** (look_res is live, no rejoin):
  Novak Glass Full 78-88 -> Performance 108-120. Cloud Sea sky (see the mix-up below) Full 72-109 -> Performance 94-142;
  pairs 79->115, 73->100, 75->92, 78->125, 100->140, 87->118. No crash. Clip: look_resolution_full_vs_performance.mp4.
  150 is reached on the island in Performance, not yet in every Hive view.
- **Found: switching sky mode does not always swap the block look on the next join.** `set sky mode 2` then a rejoin 2 s
  later loaded CloudSea again ("world look: CloudSea"), the second rejoin loaded NovakGlass. On Hive after mode 2 -> 1 the
  log said "world look: CloudSea" but "block shader opens" stayed at 77 and the blocks kept Novak Glass's rims under the
  Cloud Sea sky. Not caused by tonight's change (ShaderPacks only lost the lab code) - needs a look.
- NOT checked: the LyricsForge hint line in game (LAN worlds were sitting in front of the island tile; did not gamble a click).

# Addendum 5 (2026-12-31 ~12:30 local, pass 9: Novak's answers, built but NOT installed) - READ FIRST

Novak answered the three questions from pass 8. His PC dropped off the bridge before anything could be installed, so
everything below is built and CI-green but has never run in the game.

Builds to install: **RF 66112c3** (worldfx-rf-builds), **BF = whatever `builds` holds after the cleanup PR** (8e20642 + cleanup).
On the PC: RF 146e278 / BF e2cef69, game left on the Play > Worlds list.

## What changed
- **Sky crossfade on by default** (he watched sky_crossfade_test.mp4: "looks right"). His modules.json still holds
  `sky.fade false` from the tests: send `set sky fade 1` once.
- **PvP Coach + PvP Lab scrapped** ("completely scrap PVP Coach in PVP lab"): module pvp_coach, PvpCoach*.cpp, the chat /
  crit / knockback hooks, resources/pvplab, tools/PvPLab, tests/pvplab, the CI test + packaging steps, and the lab-world
  detection in ShaderPacks.cpp. docs/pvp (the research) stays. His "PvP Lab" world and the PvPLab_BP folder on the PC are
  untouched; a `pvp_coach` block left in modules.json is ignored. If he only meant the coach HUD: `git revert` 338cab02.
- **"Cloud Sea / Novak Glass resolution"** (Sky module, `look_res`: Full / Balanced / Performance (PvP), default Full) ->
  Atmos.txt `look_res 0|1|2` -> RF shades the block half of the split 2x1 / 2x2 (VRS). With it on the split runs at every
  resolution and the sky half goes 2x2. Hand, hotbar, HUD draw after the pass and stay sharp. Kill frames whose halves
  are not built yet still take the one full-rate draw.
- 8 LyricsForge config fields nothing read are gone (starDensity, moteDensity, streakDensity, weatherRain, weatherSnow,
  weatherEmbers, showOnlyWhenPlaying, fxSkyColor). `motes` and `streaks` stay (other code uses the names). 2485 checks pass.

- **LyricsForge panel explains itself** (he asked: "very understandable and not confusing"): resting the pointer on any
  switch, option or slider swaps the song line under the panel's name for one plain sentence saying what it does
  (hintFor() in Panel.cpp, ~95 labels; the short labels like Grade / Motes / Cuts / Ribbon stay because the buttons are
  52 px wide). NOT seen in game: check the line fits (158 px, shrinks to fit) on every page, especially FX > Director.

## First thing when the PC is back (in this order)
1. bf_boot2.py with both DLLs, look at _shot_boot_list.jpg, click the island tile, look before the first command.
2. Boot check: game starts without the PvP module (log clean, menu Combat tab has no PvP Coach).
3. `set sky fade 1`; `set sky mode 1`; rejoin the island; `set sky look_res 0 / 1 / 2` with 1:1 crops (shotc) of blocks,
   a player in third person, text on signs / nametags. Then pass ms + FPS for each (pass_ms.txt, perf.txt).
4. Same for `set sky mode 2` (Novak Glass). Watch the glass rim and the refraction at 2x2: they are thin features.
5. Hive: BedWars Solos with Cloud Sea, then Novak Glass, each at look_res 0 and 2: FPS in lobby + match (indoors and
   open sky), a kill (death scene must still play), crash guard. Target he set: 150+ in Performance.
6. Clip for him: the same view Full vs Performance side by side, with the FPS counter in frame.
Risks to look for: VRS 2x2 on the block half reads the scene at the coarse pixel's centre - expect a half-resolution
world under the look; if it shimmers when moving, try 2x1 as the PvP default instead. Unknown until seen.

# Addendum 4 (2026-12-31 ~03:00 local, pass 8: Hive round, night fixes, Cloud Sea speed-up) - READ FIRST

Builds on the PC at the time of writing (~04:00): RF 146e278 (worldfx-rf-builds: PRs 220 + 222 + 223), BF e2cef69 (builds).
The game was left on the Play > Worlds list (not in a world), sky.mode 0. Packs (Blue Lock x Novak, Event Horizon) are being reworked in ANOTHER chat: not touched here.

## Done and seen in game this pass
- **Hive, real matches (4K, RF f86c9f5):** hub, BedWars lobby, a Squads/Duels match, a Solos match. No crash, no GPU loss,
  no main-menu freeze in 5 boots. Clips sent: hive_bedwars_test.mp4 (Living Sky), hive_cloudsea_match.mp4 (Cloud Sea).
  - Living Sky (eclipse_heart scene): match ~155 FPS, lobby ~150-185. The LyricsForge eclipse sky tints Hive maps strongly red.
  - **Cloud Sea** (sky mode 1): triggers by itself on the next world join ("world look: CloudSea"), holds through lobby and
    match. FPS: hub ~72, lobby ~85-92, match ~110 (same places without the look ~155). Pass 4.5-5 ms GPU.
  - **Novak Glass** (sky mode 2): triggers, holds, glass blocks + city + Novak bed all draw. FPS: match 71-88. Pass 5.3-7.3 ms,
    and "quality 0" still costs 5.3 ms (floor nothing in wfxbench moves). First NG session logged one pipeline build of
    10.8 s and one of 98.5 s on worker threads (no freeze; first run after a shader change only, driver cache after).
  - wfxbench on Hive at 4K, Cloud Sea lobby (hold 1): shadows 3.03 -> 4.61 ms, ao 4.28 -> 5.02, quality 0 -> 1 = 2.39 -> 4.73;
    clouds / rays / air / living / skyrate / rim / trails within noise. Novak Glass match: shadows 5.97 -> 7.27, quality 0 -> 1 =
    5.30 -> 6.08, the rest within noise.
  - Both looks are UNDER Novak's 150 FPS bar at 3840x2160. The bar is reachable at 4K only by shading the look at lower
    resolution than the blocks (half-res light buffer + depth-aware upsample, or a (mul, add) dual-source output under
    VRS so block textures stay full-res). That is a rebuild, not a tweak: first post-beta item unless Novak says otherwise.
- **Cloud Sea speed-up (RF PRs 220 + 222, build 940253b), measured on Hive at 4K:**
  - PR 220: at 4K the shadow walk / occlusion take Novak Glass's fixed schedule (12/8/5 steps, 3/2 taps). Lobby bench after:
    shadows 0 -> 1 = 3.81 -> 4.31 ms (was 3.03 -> 4.61), ao 3.99 -> 4.30 (was 4.28 -> 5.02). Small: a Solos match stayed at 88-102 FPS.
  - PR 222: the sky + cloud deck get their own draw at a coarse shading rate (2x2 at 4K, 2x1 at 1440p, off at 1080p) - the
    depth split Novak Glass already had (pipelines 32/33, with death scenes 34/35; the full single draw stays until both
    halves are built and on kill frames whose halves are not ready). Same-spot A/B in a BedWars Solos match
    (`skyrate 0 2 seconds 12 hold 1`, three runs): pass 4.24 -> 2.56, 4.16 -> 2.80, 4.54 -> 3.19 ms; frames per 6 s
    542 -> 673, 492 -> 579, 489 -> 602 (about 113 -> 140 FPS). Match FPS log with the split: 120-130. Lobby: 5.28 -> 4.01 ms.
    Looked at a 1:1 4K crop: blocks sharp, no seam at the sky edge, cloud-deck edges step by 2 px.
  - PR 223 (build 146e278): sun shafts take 5-9 taps at 4K instead of 7-16. Novak Glass on the still test island at 4K
    (wfxbench, hold 1): before - pass ~5.3 ms, rays 0 -> 1 = 3.82 -> 5.77, skyrate 0 -> 2 = 8.15 -> 5.53, quality 0 -> 1 =
    3.13 -> 5.34, shadows 4.52 -> 5.05; after - rays 3.92 -> 5.06, quality 2.97 -> 4.84. About 0.8 ms with the sun in view.
  - Final build on Hive (Cloud Sea, BedWars Solos, 146e278): hub 85-113, lobby 72-92, match 82-103 FPS in a view that was
    all walls (inside the base). So the honest Cloud Sea range at 4K is ~85 (indoors, all block pixels) to ~135 (open sky).
  - Novak Glass clouds show straight cut lines in both the old and the new build (1:1 crops shots\n5\rays_ab.jpg) - not
    from tonight; either the prism look or a seam worth a look.
  - Still under 150 at 4K in matches; the rest of the pass is block pixels (see the rebuild note above).
  - Novak Glass on 940253b: renders (test island 105 FPS at 4K, an empty world 176-182). Not re-run in a Hive match on this build.
  - SkyWars Solos with Cloud Sea (before PR 222): triggers, holds, 90-117 FPS in the match. Clip hive_cloudsea_skywars.mp4.
  - Pipelines 34/35 (and 15) take ~90-105 s to build on a worker the first time after a shader change.
- **"Black world" in the BedWars lobby after an AFK kick is NOT a bug**: Hive parks AFK players in a black box ("You've been
  away for a bit"); pausing shows the raw dark blocks. Cost 10 minutes to find out.
- **Sky crossfade** (Sky -> "fade" switch, PR 218, default OFF): test island 44 switches (30 of them 0.6 s apart), Hive
  32 switches (24 rapid), 14 + fades with a kept frame: no GPU loss, no crash, log clean. Stable. The look of the dissolve
  itself was only checked on stills - Novak should watch it once before it becomes the default.
- **No hand over the glass menu** (PR 218): seen, the menu is clean.
- **Hand Movement z**: + moves the item away (forward), - brings it closer. Seen.
- **LyricsForge whole-line floating lyrics faint** - root cause: Combat safe's keep-out ring (his file: combatSafe true,
  keepOutDeg 14) fades anything within 14 deg of the crosshair to 15-100 %; the whole-line row is placed 8 deg under it
  -> ~40 %. `lf fade` did not show it because the ring multiplies after that log line. Fix (PR 219): the row starts
  keepOutDeg + 3 under the crosshair when Combat safe is on. Seen solid in game.
- **Fixed-position floating words stacked** (randomPosition false): now the first free row of a 9-row ladder (PR 219). Seen:
  words in a column; two words can still touch for a moment while one is leaving.
- **Release mode** (dev.txt renamed away, same build): boots, enters the world, test.txt is ignored, Right Shift menu
  opens, a keybind (F9 on Motion Blur, set for the test and removed after) toggles the module and the notification card
  shows bottom right. dev.txt is back.
- **Notifications**: by design only on keybind toggles (not menu clicks). Works (see above).
- **Menu toggles from the real menu**: clicking Motion Blur's switch turns it on / off.

## Not done / open
- PvP Coach: inert outside the PvP Lab world by design (needs the lab's "PVPLAB|" chat events). Not tested: it means
  entering his "PvP Lab" world (5th tile), and the standing rule is test-world only.
- Main-menu module: only seen that the title screen shows.
- LyricsForge: panel is bigger (55 % of width) but pages are not re-categorised; timing with real music not checked
  (his syncOffsetMs 1600 is probably too early after the clock fix); 10 config fields are read by nothing
  (starDensity, motes, moteDensity, streaks, streakDensity, weatherRain, weatherSnow, weatherEmbers,
  showOnlyWhenPlaying, fxSkyColor).
- Living Sky still shades every pixel before the world (Fast 233 / Balanced 148 / Sharp 84 FPS on the island at 4K).
- Effect costs on the Hive hub at 4K (from ~150): Cyberspace ~99, Cute World ~95, Bokeh ~92, Radiance ~85.
- "World FX pass skipped (colour 2048 guessed, depth 2048 guessed)": 2 frames in ~2.5 min on the Hive hub, 0 in matches.
- Installer: never run against the real instance / a game started from an installed copy. Version string says 0.2.0.
- Hook guard: loader lock is not covered (not seen in any dump).

## PC state left behind
- modules.json: sky.quality 0 (Fast; was 1), sky.fade false (new key), sky.mode 0. motion_blur key back to 0.
  Backups: modules.json.bak-1231-0055, modules.json.bak-1231-0100-before-reltest.
- lyricsflow_demo.json holds {} (demo stopped). LyricsForge settings in memory were restored to his file values.
- bf_demo_work: new seq_n2/n3/n4/rel/fade/hfade/hj*/hq/hive6-9.json, shots\n2, n4, fade, hive; clips hive_match_*,
  hive_cs_*, hive_ng_*, hive_bedwars_test.mp4, hive_cloudsea_match.mp4.
- MISTAKE to know about: the Worlds list is not stable - LAN worlds (CubeCraft, Lifeboat) appear in front after a few
  seconds and vanish again, and the last-played world sorts first. One click meant for the test island landed on his
  world "test" (12/25): I was in it ~1 minute, sent no command, left with Save & Quit. Its date is now 12/31 and its
  thumbnail changed. bf_boot2.py (new) stops at the list and takes _shot_boot_list.jpg. bf_boot.py / seq_world.json click the first tile blind: ALWAYS take a shot of the list, click within a
  second, and look at the world before the first command.
- How to reach a Hive match by script: Servers tab, select The Hive (list order changes - use Down), PLAY, slot 1 +
  right click (compass), BEDWARS tile (0.367, 0.2875), then in the BedWars lobby the same again opens "Play BedWars":
  Solos is (0.475, 0.165). The AFK kick comes after ~70 s without movement keys.

# Addendum 3 (2026-12-30 ~23:50 local, pass 7: the main-menu freeze + Hand Movement) - READ FIRST

Installed on the PC now: RF f86c9f5 (worldfx-rf-builds), BF 6161f65 (builds). Game left running in the test island.

THE MAIN-MENU FREEZE (item 15) - caught live, cause found:
- Boot of BF e3027c0 froze on the title screen: window "not responding", process CPU time not moving at all.
- Facts from the PC: 118 of 124 threads had suspend count 1; the six that did not were RF's panel prewarm worker and
  threads made later, all waiting on a critical section inside the heap. Main thread stopped inside RtlFreeHeap.
- Minidump (bf_demo_work\bf_freeze.dmp), worker's stack: SpatialPanel.cpp prewarmTick lambda -> ensureInputHooks ->
  installSourceHooks -> hookExport("PeekMessageW") -> rf::ll_shim::hook -> PreLoader -> RtlEnterCriticalSection.
- So: LeviLamina's hook suspends every other thread, then allocates. If a suspended thread holds a heap lock, the
  hooking thread waits forever and nobody is resumed. RF's hang watchdog cannot fire (it is suspended too) and
  LeviLamina's CrashLogger sees no exception - hence no report, ever.
- Fix (RF PRs 212 + 216, BF PRs 213 + 215): a guard takes the lock of EVERY heap of the process (GetProcessHeaps +
  HeapLock) before any hook / unhook - rf::ll_shim::HookHold (LLShim.h), bf::HookHold (core/HookSafe.h). First try held
  only the default heap: the stress test below still froze once (hooking thread in RtlReAllocateHeap on another heap,
  bf_freeze3.dmp, 130 of 131 threads suspended).
- Evidence, honestly: dev command "hookstress <n> <guard>" (config/test.txt) hooks + unhooks n times on the game thread.
  All-heaps guard: 2,100 rounds, no freeze. NO guard: 2,100 rounds, also no freeze - in an idle test world the game
  thread rarely meets a held heap lock, so this A/B does not prove the fix. Default-heap-only guard: froze once within
  2,000 rounds. The fix rests on the dump, not on the stress numbers. Keep rounds <= 300 per command (15 s): RF's
  watchdog ends a game that draws nothing for 30 s.
- Still open: other locks a suspended thread could hold (the loader lock). Not seen in either dump.
- Tools in bf_demo_work: bf_hung.py, bf_susp.py <pid> (suspend count per thread), bf_dump_pid.py <pid> <name>,
  bf_ps.py, bf_exports.py (nearest ntdll export for an offset). Symbolise with llvm-symbolizer --obj=<dll> (the PDBs
  are on the builds branches).

Hand Movement (BF PRs 208-211, 214): works again. On 1.26.51 the held item in first person is drawn inside
ItemInHandRenderer::renderFirstPerson (renderItem's once-a-frame call is the HUD paper doll, flags UIPass|InHand;
_applyDefaultItemTransforms is never called with isInHandItem). The hook shifts the camera's world matrix around
renderFirstPerson: arm and item move together. Stills: left / right / up / closer / bigger / smaller all move it. The
"+ = forward" sign flip (PR 214) is merged but NOT looked at in game yet. Size shrinks toward a guessed pivot
(0.45, -0.45, -0.6): at 0.4 the item slides down-right a little.

# Addendum 2 (2026-12-30 ~21:20 local, pass 6: non-pack work) - READ FIRST, then the 19:05 addendum and pass 5 below

Novak: "keep working on anything else other than the packs" (the Blue Lock x Novak and Event Horizon reworks wait until
he says what he finds lacking - asked, no answer yet).

Installed on the PC now: RF 137092e (worldfx-rf-builds), BF 9861e7f (builds). DLL copies in bf_demo_work.

Done and checked in game (test island, 4K):
- Living Sky cost, measured properly (display awake): no sky 297 FPS, Fast 233, Balanced 148, Sharp 84. Fast and Balanced
  stills look the same. His Sky quality was Balanced: set to Fast (modules.json sky.quality 0) - one click to undo.
  The dome runs on every pixel before the world is drawn, so looking at the ground still costs the same (140 FPS at
  Balanced). Not changed: drawing it after the opaque world with a depth test is the real fix, post-beta.
- Freelook far-terrain fix (render origin follows freelook, RF e8d0c19): orbit stills show the island and blocks from
  every side, nothing culled.
- Looking straight down in third person (RF PR 206 / 137092e): two 29 s runs, 1,740 frames each, 0 single-frame
  dropouts, 0 "World FX pass skipped" lines. NOTE: the new "targets read as being drawn to" line never logged either -
  the guessed-COPY_SOURCE case did not come up in these runs, so the fix is in but not seen firing. Clip sent to Novak
  (cosmetics_lookdown.mp4). Detector: 240x175 grey frames, a frame that differs from both neighbours while they agree.
- LyricsForge panel (BF PR 207): opens where it fills 62% of the screen height at the game FOV (Panel::openDistance;
  was fixed 3.2 blocks = a quarter of the screen at FOV 110). All 8 pages captured (shots\t2). Six dead switches removed
  (Clock, FPS, Ping, Glass hotbar, Menu sounds, FPS boost: Java leftovers nothing reads). Tests: 2485 checks pass.
- New dev test commands in config/test.txt: "lf panel", "lf tab <0-7>", "lf {json}" (applies LyricsForge settings in
  memory). bf_run.py has "shotc" (full-resolution crop: "name x y w h"); plain "shot" does not create subfolders.
- Settings triage: the 89 "no visible change" settings from the sweep are situational, not dead: fps / direction size,
  opacity, x, y belong to the frame graph / compass strip; armor_hud needs armour; custom_* need palette Custom;
  notifications need a real toggle from the menu (the test hook raises none). Post Processing bloom / sharpen / ca /
  ca_style all change the picture at full resolution. Time Changer works.
- LyricsForge config, static check: 207 fields. Never read anywhere: starDensity, motes, moteDensity, streaks,
  streakDensity, weatherRain, weatherSnow, weatherEmbers, showOnlyWhenPlaying, fxSkyColor (file-only, not in the panel).

Broken, in progress:
- Hand Movement moved nothing. Cause: 1.26.51 never calls _applyDefaultItemTransforms for the held item (hook
  installed, 0 calls). renderItem is called once a frame but its flags never carry FirstPersonPass (PR 208, merged,
  still moves nothing). Branch fix/hand-movement3 uses ScreenContext::isDrawingFirstPersonObjects and logs the flags
  ("[BF] hand: ..." every 5 s while the module is on). Scale is about a guessed pivot (0.45, -0.45, -0.6): check it.

Not started: every LyricsForge setting in game with music (use "lf {json}" + the demo file in
config\_to_delete\lyricsflow_demo.json.used), hand tests (menu sections, PvP Coach, main-menu module), main-menu
freeze, sky fade rebuild, Cloud Sea items, installer on real Windows, Hive (he is signed in now: test everything green
locally), final check. The test world keeps turning its weather back to rain / thunder a minute after /weather clear.

# Addendum (2026-12-30 ~19:05 local) - READ WITH THE PASS 5 SECTION BELOW
- Novak's picks for January 4: "blue lock x novak and horizon" - and (18:59) "horizon basically needs reworked from
  scratch and blue lock x novak also needs reworked. i feel like they are lacking". He has NOT said what is lacking;
  earlier he gave leave to rebuild whole packs without asking. Look at both in game first, then rebuild.
- Pack audit (files on the PC, folders now connected: resource_packs\NovakXBlue(1), NovakXBlue, EventHorizon):
  - Novak X Blue Lock: 2386 files, 223 MB (PNG 166, HDR 31, JSON 16, OGG 5.7). 154 textures of 1024+ on a side; the
    big ones are flipbooks (team wool 256 x 8192-15360, anim_rin 256 x 12800), UI backdrops (shop 640 x 7350,
    inventory 8000 x 302), novak_moon 2048^2 (5.2 MB), eye_rin 2160 x 1680. No broken JSON. A Lite build exists
    (1295 files, 71 MB).
  - Event Horizon 3.0.0: 473 files, 382 MB, almost all in two subpacks: ultra 288 MB (16 flipbook sheets of
    3072 x 6144 = ~75 MB of video memory each uncompressed, ~1.2 GB together), high 92 MB (1920 / 3840 sheets). Base
    2 MB. Sounds: one rumble loop + one groan (1.1 MB wav). No broken JSON. Credits: his own work.
- A second settings sweep was started at 18:57 with the Sky module OFF (stills in shots\set2, ends ~19:31, the
  sequence switches Sky back on and leaves third person). Analyse it with the diff script in the pass 5 notes
  (threshold: mean < 1.2 and 99.5th percentile < 30 = "no visible change"), then look at the flagged ones by eye.

# Next session handoff (2026-12-30 ~18:35 local, pass 5: third-person cosmetics, freelook culling, credits) - READ FIRST
- INSTALLED AND RUNNING: RF e8d0c19 (worldfx-rf-builds; PRs 201, 202, 203 on top of pass 4), BF 09b1f52. Game is in
  the TEST world (see below), third person may be on (his perspective key is mouse side button 1).
- NOVAK IS SIGNED IN to Microsoft again (gamertag TtkNovakDady): his 18 worlds are listed. THE TEST WORLD is the
  Creative "My World" with the island thumbnail (coloured blocks + one tree). A blind click opened ANOTHER Creative
  "My World" (forest) once and the cosmetics script ran in it (walked a few blocks, /tp + /time may have run): told
  him. bf_boot.py now only launches, clicks Play, clicks the FIRST tile and takes _shot_boot_world.jpg - LOOK AT IT
  before running anything. A LAN world can sit first in the list.
- HIS ORDER (17:41): "finish everything you can on your own local world then test on hive right after (test
  everything green lit locally on hive)". Deadline he wants: release by January 4. His wider list (16:43): every
  client setting checked / reworked, every LyricsForge toggle checked + a bigger, better categorised LyricsForge UI,
  all packs polished or reworked for publication (sounds, performance, looks). I told him that is more than 4 days
  and asked which two packs matter most - NO ANSWER YET.
- COSMETICS, where it stands (he watched the capture and said: halo / wings flicker with any mouse move, vanish
  looking straight down):
  - Cause 1 (fixed, RF 201-203): in third person the hooked camera is often a camera at the EYE (the far one is only
    refreshed while the view changes). World FX now takes the position from LevelRendererCamera
    (rf::spatialcam::levelCamera) whenever the hooked camera is not within 0.5 of it.
  - Wings were upright flat sheets (edge-on from above): they lean back with camera height now (RF 201).
  - STILL THERE: 8 single-frame dropouts in ~8 s of looking straight down at the ground in third person (fr\ld_strip,
    counted per frame from the capture). Cause seen in the log: "World FX pass skipped: the world's targets are not
    in a state the pass can start from (colour 2048 guessed, depth 2048 guessed)" - with no sky on screen the pass
    anchors at the end of the world list and the targets' state is only a GUESS (COPY_SOURCE seen on another list),
    which the 2026-12-25 Hive-join crash guard refuses. Needs a safe way to know the state there (or a different
    anchor). In his forest world it was worse (most look-down frames).
  - No clip was sent after his complaint (none was clean). Send one only when the per-frame dropout count is 0.
- FREELOOK: the render origin now follows the freelook camera (RF 203, afterPreRender) - meant to fix the far terrain
  that was missing. NOT YET LOOKED AT in game.
- DONE: Chroma approved by Novak. Blue Lock CREDITS rewritten calm / human (resource_packs\NovakXBlue(1)\CREDITS.txt,
  copy added to NovakXBlue\Novak X Blue Lock Lite; old text in bf_demo_work\BlueLock_CREDITS.before-1230.txt).
- SETTINGS SWEEP: bf_settings.json (290 settings of 53 modules, parsed from Modules.cpp) + seq_set.json flip every
  slider (min, max), toggle and choice one at a time in third person, one still each (shots\set\<module>__<setting>
  __<value>.jpg, 497 stills, 33 min, no crash). The automatic "did anything change" diff is USELESS as run: the
  Living Sky's moving clouds give a noise of ~11 / 255. Re-run with the Sky module OFF (vanilla sky) or diff only the
  lower half, then look at the flagged ones by eye. Not swept: client_ui, hud_layout, main_menu, lyricsflow, sky,
  pvp_preset, freelook, zoom, auto_gg / auto_requeue (need their own passes or a server).
- NOT STARTED: Hive (he is signed in now - nothing blocks it), LyricsForge settings pass + UI rework, packs, Bokeh /
  Cyberspace / Cute World cost, Aura / Trail look, installer on real Windows.
- bf_demo_work additions: bf_boot.py, bf_restore.py (un-minimise the game), bf_run.py action `xbtn 1|2` (mouse side
  buttons: 1 = perspective, 2 = inventory), seq_ld.json (look-down test), seq_cos.json + clip_cos.json.

# Next session handoff (2026-12-30 ~15:30 local, pass 4: effects cost, cosmetics tracking, freelook, lyrics clock) - READ FIRST
- INSTALLED AND RUNNING: RF 0cd048b (worldfx-rf-builds; PRs 196, 197, 199), BF 09b1f52 (builds; PR 198). Older DLLs in
  Videos\Captures\bf_demo_work. Game left in "My World", Weather module OFF (it was on, mode 3: switch it back on if he
  asks why). His other modules are as in config\modules.json.bak-1230-audit. lyricsflow.json untouched (lyrics are
  switched off with O: "enabled": false - that is HIS state, O turns them on).
- NOVAK'S NEW ASKS (13:24): cosmetics shake when turning (cape worst), body clips through the cape, head clips through
  the halo looking down, halo moves oddly in 3rd person; "freelook is completely broken"; every module needs testing
  and refinement, "especially all of LyricsFlow (lyrics / timing / responsiveness / fx / advanced settings)".
- DONE THIS PASS (all measured / captured in game, 4K, island, baseline 164):
  - Mist / Haze ride in the one coarse draw (RF 196): Mist 124.5 -> 145, Haze 141 -> 148, Mist + Haze 143.5,
    Mist + Thunderstorm 110 -> 137. Same picture as the full pass (A/B stills, WfxDev.txt "fog_full 1" forces the old
    path). With snow / embers / Ambience or a picture-reshaping effect on, the full pass still draws them.
  - Cyberspace's TV start-up is drawn at Present (RF 196): hand + hotbar squeeze into the line and go dark with the
    world (burst of stills tv_*.jpg). Falls back to the world-only version if the post pass is not running.
  - Cosmetics tracking (RF 197): the pose is the game's own blend - a hook on Timer::advanceTime reads mAlpha (plain
    field; NO virtual calls: getFrameAlpha / getInterpolatedBodyRot crash on 1.26.51) and LyricsCamera.cpp blends the
    last two tick states (feet, body yaw, head yaw / pitch). Nothing extrapolates or rebuilds the anchor from the
    camera any more. 16 consecutive 60 fps frames while sprint-turning: cape / wings / halo sit still on the body.
    Halo rides over the head (follows where the head turns), cape hangs 4 cm further back and clears the legs by
    speed. NOT yet judged by Novak (video cosmetics_freelook.mp4 sent).
  - Freelook (RF 197 + 199): the game's own turn (LocalPlayer::localPlayerTurn) is skipped while the key is held and
    the orbit takes the mouse (scale / sign learned from the game while freelook is off). Before: Facing went N -> E
    while held; after 197 it held but the whole turn came back on release; after 199 Facing stays N during and after.
    STILL OPEN in freelook: far terrain that the player's own view is not facing is not drawn when the orbit looks
    there (the world is culled for the real look), and the Living Sky's black void shows instead - on the floating
    test island that is most of the lower half at big angles. Near blocks are fine. Needs the culling camera.
    Also a one-frame ghosted double image as the camera pulls back (frame blend) - not looked into.
  - LyricsForge clock (BF 198): Apple Music reports whole seconds about once a second (logs\lyrics_clock.txt: the report
    creeps ~10 ms / s behind, then skips a second). The clock took every such report for a seek and re-synced onto it:
    lyrics up to a second late, a different amount every half minute. Now a whole-second report is a bound (song is
    at least here, under a second further). Unit test song_clock_whole_second_app (old code fails it). HIS
    syncOffsetMs IS 1600 - set by hand against the old lateness; it will now be too early. Told him to re-tune.
    Core tests: 2448 checks pass, also under ASan + UBSan.
  - LyricsForge in game with the demo song (config\lyricsflow_demo.json, no music): O turns the lyrics on (top bar +
    sky lyrics, word highlight, letter FX all draw), O again hides them. ~140 FPS with lyrics + sky (164 without).
    NOT done: any setting-by-setting pass (208 settings), fonts, world / follow modes, falling letters, panel.
  - 33 "More skies" toured one by one (the picker lists 33, not 34): all draw, 159-167 FPS, except lupine_sunset
    141. event_horizon and deep_voyage look nearly empty standing still at noon (song-scene skies). Stills more_*.jpg.
  - Module smoke pass: 72 modules on / off one by one (seq_smoke.json): no crash, no error or warning in the log,
    every HUD module that has something to show showed it. Steady costs seen there: bokeh 110, cyberspace 114-120,
    cute world 121, radiance 131, ambience 133, motion blur 140 standing still (Smooth style copies every frame),
    post processing 144, trail / aura / halo / wings 145-148, cape 154.
  - 3rd person check (/camera @s set minecraft:third_person - F5 is not bound to anything here): halo, wings, cape,
    radiance clear; aura faint; trail showed nothing in a 1.6 s walk.
- LESSONS: Esc on the TITLE screen quits the game (two "crashes" were that). A LAN world can appear first in the
  Worlds list and shift "My World" right (seq_world.json clicks both spots). Launch the game as a direct child of the
  Blender job (bf_boot.py), not from a nested subprocess. perf.txt attribution lags a window: use the second value.
- MICROSOFT: sign-in was approved on his phone, then Microsoft showed "Help us secure your account" (verify + change
  password). Left for him. Hive (Part 6) stays blocked on that.
- STILL OPEN: freelook culling; Bokeh / Cute World / Cyberspace / Radiance cost; copy floor; sky fade rebuild; Cloud
  Sea items; LyricsForge full settings pass; hand tests (menu sections, PvP Coach, main-menu module); main-menu
  freeze; six packs; installer on real Windows; Blue Lock credits wording (waiting on Novak); puddles Mirror vs Fast
  pick and Chroma verdict (waiting on Novak); Hive; final check.

# Next session handoff (2026-12-30 ~05:45 local, STORM pass 3: Part 1 closed) - READ FIRST
- INSTALLED AND RUNNING: RF 850b539 (worldfx-rf-builds, PRs 185, 189, 193), BF c976ca3 (builds, PRs 184, 188, 190, 191, 192, 194).
  Older DLLs are in Videos\Captures\bf_demo_work. Settings backup: config\modules.json.bak-1230-audit.
- CORRECTIONS to the handoff below (written before these were found):
  - "the PC dropped off" was the Claude desktop app crashing; the game survived. A crash of the app can leave the game's
    window HIDDEN (no WS_VISIBLE): bf_win.py show brings it back (then Esc: the game pauses when it loses focus).
  - bf_run.py's `cmd` wrote command.txt, which never ran a command (that file is the shader-pack hook). Commands go
    through bench.txt (`cmd /...`, polled once a second). So the first stability run's "deaths / dimension changes during
    a strike" never happened, and its "island" numbers were taken wherever the player stood. Both were redone (below).
  - The display sleeps after 15 min without input and the game then presents at exactly 10 FPS (101 ms frames). Two
    soaks were cut short by it. bf_run.py now nudges the mouse 1 px every 50 s and sets the execution state.
  - After a fresh launch the game runs ~9 % slower (150 FPS at the island) until its window has lost and regained
    focus once (then 165). Seen on three launches. Not looked into (flip model? the way bf_ctl.py launches it?).
    ALWAYS do `bf_win.py show`, then `bf_run.py seq_k_esc.json`, before measuring.
- MEASURED, 4K, standing on the test island (12 121 25, looking north), final builds, no recorder:
  | no effects 165 | storm, Puddles = Mirror 142-148 | storm, Puddles = Fast 142-148 | storm, dry 144-149 |
  | rain, mirror 140-146 | rain, fast 144-148 | rain, dry 146-152 | snow 151 | embers 139-140 |
  (storm rows: final builds, seq_verify.log; rain / snow / embers rows: RF c82a7f2, seq_v3.log - not re-run since.)
  (before this pass: storm 128, rain with mirror 124.) Old full-copy mirror for comparison: 128.
  "Mirror the world" now IS the cheap mirror (BF sends wx_wetlite 2), compared in game against the full-copy one: same.
  First storm after a cold launch: the heavy pipelines (19, 20: ~10.7 s to build) are built in the background at world
  load; the storm's pass drew 0.5 s after `on weather` (log 01:20:45 -> 01:20:46).
- The "extra-long bright streak" was NOT the rain shells: it was the Storm living sky's own rain layer (vertical white
  needles from the sky system). BF PR 191 turns the sky's weather particles off while the Weather module draws rain /
  snow / a storm. Gone in 4 of 4 frames after (it was in most frames before). RF PR 189 (drops capped at ~9 degrees,
  near shells a little fainter) is in too.
- Stability, real this time (seq_stab2.log, final RF, BF fedbc37): 6 x /kill within a second of a strike, 6 round trips
  to the Nether and back around strikes: no crash, no GPU loss, storm kept running, only the Nether's own loading
  frames. Earlier run: 50 toggles, 12 mode switches mid-fade, alt-tab at the impact frame: fine.
- Soaks (display kept awake, focus kept): 29 min of storm on BF 1bbeeec / RF 2477586 - 156 strikes, FPS avg 144.1,
  min 138, memory flat (+6 MB), no crash, 18 frames of 51 - 129 ms. Those long frames are NOT the storm's: a run that
  alternates 8 min without effects / 8 min of storm (final builds, seq_alt.log) has them at the same rate in both
  (2 in 7.6 min without, 2 in 7.7 min with, 2 in the next 3.6 min without; 54 - 85 ms). Their cause is not known
  (the game itself, the Claude app or the recorder tools on this PC). logs\hitches.txt does not catch them in these
  runs: it only writes while the cursor is captured, and a scripted session never captures it.
  Two real game-thread stalls were removed on the way anyway: every XAudio2 call is on a sound worker (BF 192), and
  Atmos.txt is written (BF 194) and read (RF 193) off the game / frame threads. Sound checked after: loop and claps
  are in the capture (storm_now.mp4).
- Other effects, island, 4K (no effects 165): aura 147, radiance 144, haze 141, chroma 141, ambience 140, cute world
  124, mist 122, bokeh 114-122, cyberspace 110. Nothing done to them yet. Idea ready to build: mist and haze as one
  coarse draw like the storm (out = dst * m + a through the half-size picture; f(c) = sqrt(c^2 * T + acc)).
  Aura and Radiance show NOTHING in first person in the stills (by design only light on the ground): judge them in
  third person (F5) before calling them done.
- Skies: all 14 Living Skies seen in game at the island (shots\sky_*.jpg), Storm and Mirror included: all hold up,
  162-166 FPS. New: Sky > "More skies (one by one)" lists the other 34 LyricsForge skies (BF PR 190) - NOT yet toured.
  With a Living Sky on, the game's own rain still falls from a clear galaxy sky when the world's weather turns to rain
  (dark blue streaks, blue splashes): decide whether Living Skies should hide it.
- Sent to Novak this pass: puddles_side_by_side.mp4 (he picks Mirror or Fast; both cost the same now),
  chroma_walk.mp4 (he judges the motion), storm_now.mp4 (with sound: he listens for thunder overlap - claps are 9 s
  long and strikes come every 6 - 23 s, so tails do overlap by design).
- bf_demo_work helpers added: bf_win.py list | show ; bf_shot.py <name> ; bf_run.py actions `shot`, keep_focus, the
  display nudge ; soak_sum.py ; seq_smoke.json (72 modules on / off, NOT run yet - back up modules.json first, it
  switches off modules he has on).
- Still open, nothing done: Part 2 perf (Cyberspace, Mist / Bokeh / Cute World, the copy floor), Cyberspace hand +
  hotbar in the TV blackout, sky fade rebuild, Cloud Sea items, the 34 extra skies tour, Part 3 (smoke pass, hand
  tests, main-menu freeze, crash follow-up, lyrics text after O, BedWars bed), Part 4 (six packs), installer on real
  Windows + avatar pack, Blue Lock credits wording (asked Novak), Hive (his Microsoft sign-in).
- The last test run (seq_alt.json) was still going when this was written: it ends with Weather off.

# Next session handoff (2026-12-30 ~01:45 local, STORM PERFORMANCE pass 2 + release audit) - READ FIRST
- STOPPED BECAUSE THE PC DROPPED OFF THE BRIDGE at 01:28 local (mid-test, right after a /tp test command; not known
  whether the game, the Claude desktop app or the PC itself went away - check the game is alive and look for a new dump
  in <instance>\logs\crash and mods\RendererFoundation\logs first).
- INSTALLED: RF c82a7f2 (worldfx-rf-builds b96086d, PR 183), BF 3371de8 (builds 8e0d483). Previous RF kept as
  mods\RendererFoundation\RendererFoundation.db2ebe3.dll. Game was left running in "My World", weather off.
- Merged since the THUNDERSTORM handoff below: RF PRs 178 (rain / storm light without the frame copy, pipelines warmed
  up while playing), 180 + 181 (storm light + rain in one coarse draw), 183 (mirror puddles from the half-size picture,
  the game's own rain hidden under ours, depth-in-place removed: it lost the GPU device in three frames);
  BF PRs 179 (sounds brought up on a worker = no 70 ms hitch, Puddles setting, Storm sky swaps behind the deck),
  182 (release cleanup + ElevenLabs check in CREDITS.md), 184 (PvP Lab test dice fixed).
  RF PR 185 (water-check log line only on change) is merged too; its build is NOT installed (worldfx-rf-builds will move past b96086d).
- MEASURED, 4K, hovering at 12 121 26 (the "island" point), RF db2ebe3 = PR 181, bf_demo_work\seq_v2.log:
  | state                                  | FPS         |
  | baseline, no effects                   | 163         |
  | storm, wet 0, old full pass            | 134         |
  | storm, wet 0, one coarse draw          | 142-145     |
  | storm, wet 1, mirror from a full copy  | 127.5       |
  | storm, wet 1, fast puddles (one draw)  | 141-146     |
  | rain, wet 1, mirror from a full copy   | 124         |
  | rain, wet 1, fast puddles              | 141-145     |
  | rain, wet 0                            | 145-149     |
  | snow                                   | 149         |
  | copies only, no draws                  | 152-158     |
- MEASURED, 4K, ON THE GROUND at spawn (a heavier view: baseline 146), RF c82a7f2 = PR 183, seq_v3.log:
  | baseline 145.6 | storm wet 0 127-130 | storm wet 1 full-copy mirror 114.5 | storm wet 1 HALF-PICTURE mirror
  (wet_lite 2) 124-129 | storm wet 1 fast 126-130 | rain wet 1 full-copy mirror 110-112 | rain wet 1 half mirror
  ~129 | rain wet 1 fast 127-131 | rain wet 0 129-134 | snow 134 | embers 124-134 |
  -> the half-picture mirror costs about the same as fast puddles (within noise) and ~12-15 FPS less than the
  full-copy mirror. NOT YET DONE: (a) the same table at the island point with PR 183 (the player was on the ground:
  after the /kill test it no longer hovers, and /tp to 12 121 26 just drops it - double-tap space to fly, or stand
  on a barrier block, before measuring); (b) look at wet_lite 0 against 2 side by side; if 2 holds up, make the
  module's "Mirror the world" send wx_wetlite 2 (BF Modules.cpp line ~484 sends 0 / 1 today, so the cheap mirror
  is only reachable through config\WfxDev.txt `wet_lite 2`); (c) the puddle side-by-side video for Novak
  (seq_puddles.json is ready: A = mirror, B = fast; change A to `wet_lite 2`).
- 170+ is above his no-effects frame rate at that point (163), so the honest target is "as close to 163 as it gets":
  the storm stands at ~145 there (was 128). What is left of its cost: the depth copy (~0.15 ms), the half-size
  picture, one coarse draw. During a strike the pass still copies the frame for ~1.6 s (log: "colour + depth
  copied"), about -4 FPS in that window; only the 150 ms impact frame of a close strike really needs it.
- Stability (seq_stab.log, RF db2ebe3, on the ground): 50 on/off toggles, 12 mode switches mid-fade, 3 deaths during a
  strike, 3 dimension changes during a strike, alt-tab at the impact frame: no crash, no GPU loss, 1 hitch over 50 ms
  (61 ms, during the toggles), memory flat (7.35-7.42 GB). After the alt-tab the game sits in its pause menu (normal:
  it lost focus) and came back when focused. NOT DONE: the 30 minute soak (seq_soak.json is ready), thunder overlap
  by ear, first-start wait after a cold launch (PR 178 warms the pipelines - not timed yet).
- Seen, not looked into: with the game paused the World FX pass time reads 10-28 ms in pass_ms.txt (1.7-1.9 ms in play).
- Installer: make_release.py + Install-BedrockForge.ps1 run end to end against a made-up LeviLauncher tree
  (PowerShell 7 on Linux): fresh install, second install keeps config + loadouts, -Uninstall moves everything out,
  wrong game version and missing LeviLamina are refused with a clear line. NOT DONE: the same on real Windows with
  the game started from the installed copy (no dev.txt -> test hooks dead), the real shader packs (they come from the
  PC: --shaderpacks <instance>\mods\BedrockForgeCore\shaderpacks). The release has NO avatar pack (FiguraBridge
  avatars live outside the repo) - decide where it comes from and add it to make_release.py.
- PC helpers written this pass (Videos\Captures\bf_demo_work, all run through the Blender MCP run_script):
  bf_ctl.py status | focus | close | install_rf <dll> | install_bf <dll> | launch ; bf_run.py <seq.json> (timeline of
  test / cmd / dev / key / mouse steps, FPS + pass + strike log, optional screen recording WITH the PC's sound through
  WASAPI loopback - it now focuses the game first) ; bf_clip.py <spec.json> (1080p cut, the Claude window covered by a
  caption card). From the main menu: Enter = Play, Esc if "Create new world" opens, Down Down Enter = first world.
  Background computer use cannot act on the game while it is the front window; SendInput from bf_run.py does.
- Sky lab note: tools/LyricsSky/render_sky.js with RF's live_sky.hlsl turned into GLSL takes over two minutes a sky on
  the cloud box (software GL) and times out for most - audit the ~48 lyrics skies in game (the demo "tour").
- Still open, nothing done this pass: Part 2 (Cyberspace, Mist / Bokeh / Cute World cost, Aura, Radiance, Chroma walk
  capture, Storm + Mirror sky in game, lyrics skies, sky fade, Cloud Sea), Part 3 (module smoke pass, hand tests,
  main-menu freeze, crash follow-up, loose ends except the PvP Lab test), Part 4 (the six packs are only on the PC),
  Blue Lock credits wording (ask Novak), Hive (his Microsoft sign-in).
- The repo is PUBLIC: the Blue Lock "personal use only" credits question matters before anything from those packs is
  pushed or released.

# Next session handoff (2026-12-29 night, THUNDERSTORM pass) - READ FIRST
- State: Thunderstorm (Weather mode 3) is approved by Novak for looks ("amazing"); what is left is PERFORMANCE.
  His target: 170+ FPS, as close to vanilla as possible, without losing the look. He plays at 4K.
- Merged: BF main 07eb24f (PRs 170, 171, 174), RF worldfx/rf through PR 176 (166, 167, 169, 172, 173, 175, 176).
  Check both installed DLLs against BUILD_INFO (builds / worldfx-rf-builds) before testing.
- What the storm is now:
  - rain: every drop its own path (offset, tilt, length, dashes), wind turns slowly, no gust flicker
  - lightning every 9-23 s / clamp(sqrt(intensity), 0.8, 1.4); half far (nearK < 0.6: thin bolt, glow, far thunder,
    NO impact frame), half close (black / white impact frame 150 ms, monochrome flash)
  - strikes are dated 1.5 s ahead (wx_strike <wallMs> az near); the thunder starts 25 ms before that moment.
    Measured in capture 4: clap 16-22 ms before the strike time, flash on it within 1-2 frames.
  - sounds are files (resources/client/sounds/weather, ElevenLabs SFX, see CREDITS.md); dev builds log every clap to
    mods/BedrockForgeCore/logs/weather_sounds.txt (used to rebuild a soundtrack for silent captures - the PC's audio
    output cannot be recorded from here: no loopback device, the NVIDIA overlay is hidden during computer use)
  - Sky module on Living Skies: Thunderstorm forces the `storm` sky, the picked sky returns when it ends
  - the storm has an amount (RF gStormK, wx1.z): in over ~9 s once its pass can draw, out over ~6 s
- MEASURED (4K, test island, no recorder, baseline 162 FPS = 6.19 ms):
  | state                      | FPS   | added |
  | rain, wet 0 (overlay only) | 141   | 0.9 ms |
  | storm, wet 0               | 129   | 1.6 ms |
  | storm, wet 1 (his setting) | 123.5 -> 128 after PR 175 (second frame copy skipped) | 1.6 ms |
  | rain, wet 1                | ~120 (before PR 175) | 2.1 ms |
  The floor is the grab: two 4K copies (colour + depth) before any World FX draw, ~0.8 ms.
- NEXT, in this order (performance, nothing else until it is done):
  1. Copy-free storm. The rain veil already needs no frame copy (premultiplied blend, PSWorldFxAtmosSoft returns
     veil.rgb when nothing adds). Make the storm's grade + impact frame the same kind of draw: a dual-source blend
     (out = src0 + dst * src1; dim / cool / fog-to-grey / flash are all "dst * m + a"; the sky deck is dst * 0.16 * grey
     + const). One draw, VRS 2x2 at 4K, NO colour grab. Only desaturation is lost (approximate with the grey fog add).
     Needs: a new PS + pipeline id in tools/gen_worldfx.py and makeWfxPso (blend SRC1_COLOR), and the pass must be
     able to run without the colour grab (depth is still read - check whether the depth copy can go too).
  2. Wet ground is the one part that reads the frame (screen-space reflections). Options to test IN GAME side by
     side: (a) copy-free wet (analytic sky colour, darkening, ripples - no block / player reflections) under the storm,
     where the sky is nearly black anyway; (b) keep the reflections but only grab when wet > 0. Novak decides by eye.
  3. Prewarm pipeline 19 (the full atmos pass) so the storm does not wait ~10 s for it on first use (the same wait
     delays Cyberspace's first start by ~13 s).
  4. Then the same treatment for plain rain (wet 1 costs more than the storm) and re-measure every state above.
  5. Stability: 30 min storm soak (hitches > 50 ms in perf.txt, XAudio2 voices, memory), toggle storm on / off 50
     times, switch modes mid-fade, die / respawn / change dimension during a strike, alt-tab during the impact frame.
  6. Hive: still blocked until he signs in to Microsoft in LeviLauncher; the storm has never been seen on a server.
- Known, not fixed: the living sky swaps to `storm` in under a second when the storm starts (its own sweep), then the
  light takes ~9 s; one extra-long bright near streak now and then; the negative impact beat keeps a faint blue on
  the ground; a push CI run of PvP Lab logic tests failed once and passed on re-run (not investigated).
- Capture method (works): Videos\Captures\bf_demo_work\bf_demo5.py run through the Blender MCP run_script (ffmpeg
  ddagrab + test.txt timeline + strike log); video time = wall - log "REC START" + 1.78 s. The Claude window sits in
  the top-right of every capture - crop or cover it before he posts one.
- Git trap: /home/claude/rf is a worktree of the same repo. NEVER use the same branch name in both checkouts
  (it happened once this session: a BF commit landed on an RF branch and had to be force-reset).

# Next session handoff (2026-12-29 afternoon, RELEASE AUDIT pass 2) - READ FIRST
- INSTALLED: RF 1f02c74 (worldfx-rf-builds, PR 166). PR 167 (Storm + Mirror Sky art) is merged into worldfx/rf; check
  `mods/RendererFoundation/RendererFoundation.dll` against worldfx-rf-builds BUILD_INFO before testing the skies.
  BF unchanged (built from main 1aab17f). Game closed, every world effect off, settings as before
  (backup: mods/BedrockForgeCore/_stage_install/release-pass-20261229b).
- Done this pass (RF):
  - Ambience + Weather particles are their own blended overlay (PSWorldFxAtmosSoft, VRS 2x2 at 4K, Atmos.txt
    `soft_rate` -1 auto / 0 / 1 / 2). The full-rate atmos pass only runs for effects that reshape the picture.
    4K, 165 FPS cap, test island: Ambience 118 -> 143, Weather 110 -> 138.
  - Weather rebuilt (rain / snow are a veil laid over the frame, embers fall as streaks). Seen in game: embers only.
  - Chroma round 4: one flowing field, point 0 = the player every frame (chP.w = floor(grow*1000) + fade*0.999).
    Seen in game as stills (grey beyond, colour round the player); the motion is NOT judged yet - Novak has to.
  - Cute World: candy grade. Haze: denser, carries its own colour. Seen in the lab; Cute World also in game.
  - Storm + Mirror Sky rebuilt (lab frames only, not yet seen in game).
- FPS with each effect on (4K, baseline 162): ambience 143, weather 138, haze 139, chroma 139, radiance 142,
  cute_world 129, mist 122, bokeh 122, cyberspace 110. The floor of ~0.8 ms is the two 4K copies (colour + depth).
- Offline labs that work in a cloud session (no GPU needed):
  - effects: tools/worldfx_lab/atmos_lab.py runs on llvmpipe through wgpu's GL backend (pip install wgpu). dxc: the
    Linux release tarball from github.com/microsoft/DirectXShaderCompiler/releases, unpacked to /opt/dxc.
  - skies: strip the HLSL prelude from RF shaders/live_sky.hlsl, add a GLSL ES prelude (static -> nothing,
    rsqrt -> inversesqrt, skyMain(dir, vec4(info, 1))), render with tools/LyricsSky/render_sky.js (SKY_FSH=...,
    NODE_PATH=/opt/npm-tools/node_modules, google-chrome is installed).
- Test hooks: config/test.txt `on <module>` / `off <module>` / `set <module> <setting> <v>`; command.txt
  `cmd /tp ...`; FPS every 5 s in mods/BedrockForgeCore/logs/perf.txt.
- Computer use on this PC: the game resolves as `minecraft.windows.exe` only while it runs; mouse clicks do not reach
  the menus (keys do: Return = Play, Down then Return opens the first world); alt+F4 closes it. Screenshots while the
  World FX pass runs are often stale or half-drawn (the logs said 163 FPS on the island while the capture showed sky
  only): take several and trust the ones with the HUD.
- Still open: the list in the release notes (memory) - Cyberspace art + cost, Mist / Bokeh / Cute World cost, the copy
  floor, ~34 LyricsForge skies, module smoke pass, packs, Hive (needs his Microsoft sign-in), sky-fade rebuild,
  main-menu freeze, installer end-to-end, credits wording.

# Next session handoff (2026-11-19 overnight, Novak asleep) - READ FIRST
- BUILT, STAGED, NOT INSTALLED (the game was left running and computer use had no grant, so the DLLs stayed locked):
  RF 3436278 (worldfx-rf-builds) + BF ff11b78 (builds) are in mods/BedrockForgeCore/_stage_1118. With the game CLOSED,
  run INSTALL_OVERNIGHT.bat in the version folder (backs both DLLs up to _backups, then copies). The BF Cosmetics dev
  pack IS already updated (old copy in _bfk_off/pre_overnight_1119).
- In those builds (all untested in game):
  - #72 RF config/Test.txt (kill | impact | win | bed) / #71 BF config/test.txt (hit | crit | swing | hitswing | jump).
  - #73 crown seated on the head with points + jewels (lab-checked).
  - #74 motion blur: "one frame ago" steps once per Present (it pulsed when the camera hook ran twice a frame) and a
    fixed dither (a per-frame one shimmered with no TAA).
  - #75 Freelook: third person while orbiting (first person showed only a floating arm), the orbit follows a
    tick-interpolated eye (it shook at 20 Hz), frame-rate independent swing. Still ships with NO key: Freelook's key
    and the knife inspect key are both I (73) if he sets it to I - pick another.
  - #77 flicker: gFxSinceClear also clears at every Present. Log 01:32 showed 123/591 frames with NO World FX pass
    (end-of-world path skipped as "already done" by a flag left from the previous frame) = sky/fog/cosmetics blinking.
    Check rf log "WFX frames ..., frames WITHOUT the pass" is ~0 in world now.
  - #78 glass item trace only with config/GlassTrace.txt (it locked twice per indexed draw).
  - #76 knives: karambit bigger (FP 0.98, TP 1.30), every knife scaled in third person, per-knife size sliders
    (size_k1..3) x "Size (all knives)" 0.5-1.8, edge glint star at the end of the draw / middle of inspects, crit hits
    add a star + second spark burst (bfkopt bit 64).
- Test order: install -> flicker (look at buildings, log) -> knives size/glint/crit (BF test.txt crit/hitswing) ->
  Test.txt kill/impact on Living Skies -> freelook (bind a key with his OK) -> motion blur feel -> glass items look.

# Next session handoff (updated 2026-11-18 ~11:10 local, glass/cosmetics round 2) - READ FIRST
- INSTALLED: RF 88bb983 (worldfx-rf-builds), BF 911e498. Game left running at the menu, Cloud Sea pack on, ink 1.
- Verified IN GAME today (Fancy, Cloud Sea): no crash on join or /tp; wings, cape (centred on the back), glass body,
  halo, Ascension aura (golden shell, crown tongues, blue-white arcs) - the gold beam above the crown is fixed (28a7202).
  World FX pass ~3.0 ms at 3840x2054 with wings + cape + aura (Ascension adds no measurable cost).
- Glass Items STILL does not change the held item. Facts: the first-person sword is ItemInHandColor, S0 (item) vertex
  output, 1140 indices, atlas 1024x512 at t0+t1, same pipeline as the first-person arm (probe
  mods/RendererFoundation/logs/glassarmor/20261118-104943.txt). glass_ms.txt shows "glassed 1-2" per frame, but turning
  Items off changes nothing on screen (with or without the pack) -> the glassed draw is not the visible sword. Next:
  log which draw is glassed (index count, bound texture sizes) and whether the sword's draw reaches drawIdxHook /
  glassPsoFor at all (maybe another list/queue, or drawn twice). The cream sword with Cloud Sea is the PACK's own
  ItemInHand material, not glass.
- 88bb983 also routes ItemInHand draws on Actor-layout pipelines to an Actor-order item shader (kGlassItemActorPs) -
  harmless; keep or drop once the real path is found.
- CI quirk: a worldfx/rf push run is often cancelled within seconds after a REST PR merge; rerun it with
  gh api -X POST repos/Novakify/BedrockForge/actions/runs/<id>/rerun.
- Computer use: "Minecraft.windows" must resolve to ...\levilauncher.exe\versions\1.26.51.01\minecraft.windows.exe;
  "Minecraft for Windows" is the Store copy (no mods).

# Next session handoff (updated 2026-11-18 ~09:50 local, GLASS BODY / ITEMS + COSMETICS crash hunt) - READ FIRST
- INSTALLED on the PC: RF bbe1bb5 (worldfx-rf-builds), BF 911e498 (builds). bbe1bb5 is NOT yet seen in game (Task
  Manager sat always-on-top over LeviLauncher's Launch button; "Minecraft.windows"/"Minecraft for Windows" via
  computer use now opens the plain Store copy - Steve skin, no mods - closed again). RF backups in
  mods/RendererFoundation: RendererFoundation.<hash>.dll for de01230, 3c354ae, b6ccc87, fd01052, cf0cf48.
- Game graphics mode was switched Vibrant Visuals -> Fancy: in VV the world target is R11G11B10 at 68% scale and the
  World FX pass (sky + EVERY cosmetic: wings, cape, aura, halo, trail...) cannot draw ("colour target is not 8-bit").
  Hive doesn't allow VV anyway. Tell Novak; switch back only if he wants VV in single-player.
- Crash hunt (nvoglv64.dll, same game call +23C6, also seen 11-13/11-14/11-17): the driver falls over a GPU fault from
  earlier. Today's cause = Glass Items' atlas GPU copy through a texture pointer tracked from descriptor writes
  (stale after texture reloads/teleport): DRED said device removed DXGI_ERROR_INVALID_CALL. Fixed in cf0cf48: the item
  glass shader samples the atlas from the game's own t1 (no copy, no pointer). With cf0cf48: join + /tp no crash.
- Also fixed: F6 > Glass Armor froze the game's input (nested gMutex lock, bbe1bb5); World FX log lists why the pass
  didn't draw; items name filter knows BF shaderpack materials; opt-in GPU crash report: create
  mods/RendererFoundation/config/Dred.txt -> logs/rf_gpu_crash.txt (currently renamed Dred.txt.off).
- Removed the camera-hook per-frame pose (getFrameAlpha / getInterpolatedBodyRot, virtual): cosmetics use BF v4 pose.
  In game (cf0cf48): wings + cape + glass body draw; cape looked shifted toward the left shoulder - check from a
  clean side/back view whether it's perspective or a yaw offset.
- Glass Items still NOT glassing in game (sword stays normal). bbe1bb5 logs per 5 s in
  mods/RendererFoundation/logs/glassarmor/glass_ms.txt: item pipelines / glassed / pso fails / skipped (other material,
  names pending) -> start there.
- BF's shaderpack crash-safety set 'off' after the crashes; restored CloudSea (backup shaderpack.txt.bak-auto-off).
- Still to test in game: Ascension aura (style 4), other auras, halo, trail, jump circles, hit splash, ripple,
  shockwave, motion blur, block outline; glass_ms / pass_ms audit with toggles off vs on.

# Next session handoff (updated 2026-11-17 ~22:10 local, COSMETICS / KNIVES) - READ FIRST

## Cosmetics / Knives - in-game status (2026-11-18)
- Verified in game (Knives Test world): all three knives render in first person; karambit draw + both swings run off
  Bedrock Forge's click timing; idle tricks run; third person holds the knife.
- Root cause of "animations don't run": an animation with an empty `"bones": {}` made Bedrock drop its WHOLE
  animation file. Generator now omits it; clips are plain animations driven by `anim_time_update` = BF clock x speed
  (no animation controllers). One file per knife + hits + holds.
- First person: `bfk_fix` bone (scale 0.75, +7 y) via `animation.bfk.knife_fp`.
- BF: vars always written (rest values when off - swords no longer vanish), draw also on sword->sword slot change.
  Needs the new DLL installed (game closed).
- Open: strong blue tint in that world (world grading / shader, not the textures); inspect key = I (Novak's pick, setting
  inspect_vk = 73; renamed from inspect_key so the old saved 0 doesn't override it); Knives gear button in the menu did not open settings via computer-use clicks.
- Offline polish (2026-11-18, not yet seen in game): swings bigger (karambit slashes no longer cancel against the
  ring roll; balisong/dagger thrusts ~2x reach with a wrist snap), balisong held 10% smaller in first person
  (FP_SCALE), balisong pocket chamfers toned down (read as a drawn outline in the close-up audit).
- Device commit gotcha: re-committing to the same device path kept the old bytes; use a new file name.

- Knives module + BF Cosmetics pack are on main (docs/COSMETICS.md). DLL from main 07ad8a1 is INSTALLED in
  `<instance>\mods\BedrockForgeCore\BedrockForgeCore.dll`; the previous one is `BedrockForgeCore.pre-knives.orig.dll`
  (rollback = rename back). Caveat: the game was on the title screen and would not close (window X ignored, Alt+F4
  not granted); the DLL was swapped by rename, so the running game still had the old one loaded. Restart needed.
- Pack "BF Cosmetics" copied to development_resource_packs; test world "Knives Test" (folder BFKnivesTest, copy of
  the "test" world, only BF Cosmetics active, no behaviour packs). Novak is away: NO in-game test yet.
- To test: launch, open Knives Test, Right Shift -> COSMETICS -> Knives ON, hold a sword: first + third person,
  draw flip, ContentLog for Molang errors (c.owning_entity->v.bfknife), neon (entity_emissive_alpha alpha 0).
  Inspect key is unbound: ASK Novak which key before binding.
- Newer main (v4 realistic Karambit/Balisong/Dagger, design choice 0-2, Cosmetics.cpp only touches other players
  while Knives is on) is NOT installed as a DLL yet; the dev pack copy on the PC is refreshed to v4.
- Animation/effects proposal waiting for Novak: docs/COSMETICS_REFERENCE.md.

# Next session handoff (updated 2026-10-31 ~12:30 local, cloud + PC computer use) - GLASS CLIENT MENU - READ FIRST
- 10-31 later: wheel camera swing (front view of the player, render origin moved too) + smooth clipped scrolling,
  verified in game. See docs/CLIENT_UI.md "Camera swing" / "Smooth scrolling".
- 10-31 evening: review fixes + polish (perspective restore on world leave, no 1-frame pop, 3rd-person glide,
  ladder/water collision, scrollbar, LyricsFlow page scrolls) BUILT green on clientui-builds / clientui-rf-builds but
  INSTALLED 21:05 (BF fab4658, RF cbd3233) and checked in game: swing at the chest + glide back OK, Visual list scrolls.
  The tan first-person arm shows right after loading a world, before any swing - not caused by the menu camera.
- NEW: Bedrock Forge's menu is now a glass client UI (Blueberry-inspired layout, neon purple + white). Design + how it
  works: docs/CLIENT_UI.md. Verified IN GAME 12:06: Right Shift wheel (glass petals refract the world, world blurred,
  centre sharp), Mods window (tabs, rail, search, grid, toggles), Client page (presets + sliders), Shaderpacks page,
  LyricsFlow page -> "Open the LyricsFlow panel" works, and the LyricsFlow panel is glass with a neon glow.
- LyricsFlow panel bug fixed: Ctx::round never set uv -> every rounded box drew nothing (the "transparent box").
- Branches: BF clientui/bf (= lyricsflow/scaffold 6542d0b + menu), RF clientui/rf (= cinematic aa98552 + glass).
  CI -> clientui-builds / clientui-rf-builds. Merge into lyricsflow/scaffold and cinematic when Novak signs off.
  Another session was pushing LyricsFlow physics to lyricsflow/scaffold on 10-31: merge it into clientui/bf first.
- PC: BedrockForgeCore.dll = clientui build (old: BedrockForgeCore.lyr-2e670f5.dll), RendererFoundation.dll =
  clientui build (old: RendererFoundation.cine-aa98552.dll). resources/client/icons.* added; presets/ground_drop.json
  updated (old .pre-clientui). Rollback = rename the two old DLLs back.
- Computer use: key name for Right Shift is "rshift". The Claude desktop panel pops over the right side of the game.
- Next ideas: wheel camera swing to face the player, HUD drag editor (HUD petal), pixel-smooth scrolling (scissor),
  profiles page.

# Next session handoff (updated 2026-11-01 ~00:55 local, GeckoBridge M4/M5 done) - READ FIRST
- GeckoBridge now does GeckoLib 5 (M4), animated .mcmeta textures (M5) and the earlier M3 items/armor + animation
  cues. Status: PORT_GECKOBRIDGE.md "M3 / M4 / M5 status". Test mods (not committed): testmods/m4/
  santa_dweller-1.21.8-1.9.0-neo.jar (NeoForge 1.21.8) and mochipets-0.23.0+26.3.jar (Fabric 26.3, com.geckolib).
- Wonderland: 95/129 mobs had the WRONG SKIN (fish.png) since the first port - MCreator synced texture names are now
  read. 16 mobs have animated skins (gb_anim material, USE_UV_ANIM). Seen in game: sphere/keeper/watching correct.
- Deployed on the PC: wl7 build (MobAI commit 4e77e75 + this work) into GeckoBridgeProofRP/BP (Wonderland Test).
  NOTE: an earlier wl5 deploy from this session briefly overwrote the MobAI deploy (old paintings.js); wl7 fixes it.
- NOT YET SEEN IN GAME: GB Santa Dweller / GB Mochi Pets RP+BP (dev packs, added to "GeckoBridge Test" world;
  backups world_*_packs.json.bak_gl5). Needs a game restart, then /summon santa_dweller:santa_dweller and
  /summon mochipets:mochi.
- Computer-use lesson: the world list re-sorts after Save & Quit; hover + zoom on the name before clicking. A
  misclick landed in Novak's "My World" (AWJgm..., Dweller/Dread) where `/kill @e[type=!player]` was run (told him).
- Builds: batched javap (uncached Wonderland ~10 min, cached ~3 min), deterministic output (PYTHONHASHSEED=0 re-exec).

# Next session handoff (updated 2026-10-31 ~19:20 local / 00:20 UTC, Wonderland full port) - READ FIRST
- WONDERLAND (the_wonderland 3.0.3, MCreator + GeckoLib, file from its creator, private use only - keep credits,
  ask before sharing) converts end to end: 129/129 mobs, 87 blocks, items, recipes, 44 effects, 44 dimensions with
  structure world-gen + portals, overlays (jumpscares), procedures/events via JavaBridge. Seen in game at ~60 fps,
  ContentLog clean for Wonderland. Status + gaps: PORT_GECKOBRIDGE.md "M2/M3 + full-mod pipeline status".
- FRESH TEST WORLD for Novak: "Wonderland Test" (folder Hw+zI-keu9c=, creative, only the Wonderland packs
  = GeckoBridgeProof BP/RP UUIDs). "GeckoBridge Test" is the messy all-mods test world (ERR66 state, leftovers).
- TEST INSTALL IS A HACK: Wonderland is deployed INTO development_*_packs/GeckoBridgeProofBP|RP with the Proof pack
  UUIDs (mods/the_wonderland.json "pack_uuids") because new dev packs weren't picked up without a game restart.
  Old proof is in <instance>/geckobridge_staging/old_proof. For a normal install drop pack_uuids and rebuild.
- Crash lesson: whole-set vanilla retextures crashed world load -> quarantined copy in geckobridge_staging/vo_quarantine;
  world db backup before the player-dimension edit: geckobridge_staging/world_db_backup_1817.
- Deploy flow that works: build in the cloud -> md5 lists from the PC -> tar only changed files -> device_commit_files
  (<25 MB per file) -> Save & Quit -> cp -rf into the dev packs -> reopen the world. Game relaunch: LeviLauncher Launch.
- Later the same evening: queueServerWork on the Bedrock scheduler, javap string unescape (all concat text was broken),
  mod commands (/the_wonderland:wonderland debug works), mod particles, spawn egg colours, vanilla mob/armor/HUD-icon
  retextures where bedrock-samples has the same file+size (list in /home/claude/tools/vanilla, not committed),
  Naturalist deer locator error fixed (neck bone rename), 3D item icons. Feature table: docs/PORT_WONDERLAND.md.
- Rebuild: python3 -I tools/GeckoBridge/build.py testmods/the_wonderland-3.0.3-1.20.1-forge-MIT-Novak.jar m2/build_wonderland --name Wonderland --tol 0.25
  (needs /home/claude/mappings/srg_1.20.1.json, /home/claude/tools/packconv/textures.json, /home/claude/tools/vanilla/*; none committed).

# Next session handoff (updated 2026-10-31 ~20:15 UTC, GeckoBridge M1) - READ FIRST
- M1 DONE + SEEN IN GAME (details: PORT_GECKOBRIDGE.md "M1 status"): 70 mobs of Naturalist / Sculk Horde / Cave Dweller
  converted by tools/GeckoBridge/build.py, validate.py 0 errors, all spawned together in "GeckoBridge Test" at ~60 fps,
  ContentLog 0 errors (one cosmetic deer locator message). Proof Sculk Enderman checked day + night.
- Installed on the PC: development_resource_packs / development_behavior_packs "GB Naturalist|Sculk Horde|Cave Dweller RP/BP"
  + GeckoBridge Proof RP/BP, all enabled in GeckoBridge Test (world MKKrqc0qT1g=, backups *.pre-gb.bak / *.pre-m1.bak).
  Test functions in GB Cave Dweller BP/functions (gbp, gbn, gbs, gbc, gbe, gbf, gbu, gbk, gbd, gbm) - they register on
  world load. Converted packs are NOT in git (auto-mode guard: no converted mod assets in this repo).
- Computer use on this PC: game app = path c:\users\<you>\appdata\roaming\levilauncher.exe\versions\1.26.51.01\minecraft.windows.exe;
  menus need mouse_down/up with a 0.15 s hold; Esc and "/" via hold_key 0.2 s; the world list reorders by last played
  (screenshot before clicking a tile); click the title bar (y=6) when the Claude window steals focus.
- NEXT (M2): runtime for the reserved v.gb_* conditions + triggered animations (Script API + entity properties), custom
  layers, sound keyframe names, per-mob AI; then M3 (items/armor/blocks/projectiles).

# Next session handoff (updated 2026-10-31 ~18:35 UTC, GeckoBridge kickoff) - READ FIRST
- PROOF INSTALLED, NOT YET SEEN: GeckoBridge Proof RP/BP v2 (gb_glow material) in the instance's
  development_resource_packs / development_behavior_packs (v1 moved to <instance>\geckobridge_staging\old_v1).
  Enabled in world "GeckoBridge Test" (folder MKKrqc0qT1g=, flat creative, cheats on): world_*_packs.json +
  *_pack_history.json written (backups *.pre-gb.bak). Edited while the game ran in My World - safe because that world
  was not opened in this game run.
- IN-GAME CHECK BLOCKED: another Claude session held the computer-use lock (game open in My World, 13:22 local).
  To do: open GeckoBridge Test, `/summon gb:sculk_enderman ~ ~ ~3`, `/summon gb:sculk_enderman_alphaglow ~3 ~ ~3`,
  noon + `/time set midnight`, Fancy first, then VV; grep newest ContentLog for errors.
  Computer use: game resolves as the path `c:\users\<you>\appdata\roaming\levilauncher.exe\versions\1.26.51.01\minecraft.windows.exe`
  (name "Minecraft.windows" only resolves via that path). TikTok Live Studio was running - ask before taking the screen.
- M1 PLAN WRITTEN (PORT_GECKOBRIDGE.md "M1 plan"), ModelCore-aware per PORT_FIGURA.md. Waiting for Novak's OK
  before starting.

# Next session handoff (updated 2026-10-30 ~17:15 UTC, cloud session, GeckoBridge research) - READ FIRST
- BRANCH `research/geckobridge` (from main; never merge without Novak). Newer Cinematic/LyricsFlow handoff
  blocks live on branch `handoff/v0.9-status-2026-10-29` (not merged into main) - read that file there too.
- GECKOBRIDGE RESEARCH DONE (M0): docs/PORT_GECKOBRIDGE.md = format mapping, 1:1/bake/approx/RT/no tables,
  converter + runtime design, milestones M1-M5, risks, licence questions. Verdict: GeckoLib assets ARE Bedrock
  formats; only easing needs converting (baked offline, measured max error 0.06 deg over 534 anims of 3 mods);
  the hard part is Java-side controllers/triggers -> pattern extraction + Script API/property runtime.
- TOOLS: tools/GeckoBridge/ (scan.py, gbanim.py baker + error meter, convert.py M0 converter, preview.py/js).
  Test mods (Modrinth, NOT in repo): Cave Dweller Evolved 1.7.0 (MIT), Naturalist 5.0pre4 (licence unclear),
  Sculk Horde 0.12.7 (Apache-2.0). GeckoLib 5.5.7 jars came from Novak's upload.
- PROOF BUILT, NOT YET SEEN IN GAME: Sculk Enderman (Sculk Horde, Apache-2.0) model + `idle` + `idle.tendrils`
  (concurrent) + glowmask, two entities to compare glow methods: `gb:sculk_enderman` (overlay render controller,
  entity_alphatest + ignore_lighting) and `gb:sculk_enderman_alphaglow` (glowmask baked into alpha,
  entity_emissive_alpha - may show the tendril cutouts wrongly, that's what the test is for). validate.py 0 errors;
  preview render Bedrock == GeckoLib. Packs were sent to Novak in chat as GeckoBridgeProof.zip.
  BLOCKER: folder access to the game instance was refused this session (auto-mode classifier), so nothing was
  installed and computer use was not started. Next: Novak grants access (or copies the two folders himself) ->
  install as dev packs (game CLOSED), add to a test world, `/summon gb:sculk_enderman ~ ~ ~3` and
  `/summon gb:sculk_enderman_alphaglow ~3 ~ ~3`, check day + night, ContentLog 0 errors. Steps: PORT_GECKOBRIDGE.md end.
  Rebuild: python -I tools/GeckoBridge/convert.py tools/GeckoBridge/specs/proof_sculk_enderman.json OUT (fix "jar" path).
- REPO IS PRIVATE since 2026-10-30 18:30 UTC (Novak switched it). Converted proof packs + previews now committed in ports/geckobridge/proof (private personal use only, never share). Test jars stay out (tools/GeckoBridge/fetch_testmods.py re-downloads them). NEXT: pull the PC-only code (private shader src, Downloads ZIP changes, DreadAtmos main.js) into the repo - needs folder access.
- FERNANDO 2026-10-30: glow = whatever is closest to the mod -> overlay (GeckoLib translucent fullbright pass, checked in GL4+GL5 source), alpha mode = fallback. Ports are private personal use only (he has permission), never shared. Repo going PRIVATE -> then all code (incl. PC-only sources) goes on GitHub.

# Next session handoff (updated 2026-10-28 ~18:35 local, cloud session + PC computer use, Novak away) - READ FIRST
- GOAL 1 DONE - Spatial GUI M0.5 -> **VERDICT: METHOD 1 VIABLE**. UI draws straight into the swap-chain back buffer.
  The "unknown" RTV handles were the 3 swap-chain RTVs created before RF hooked; M0.5b learns them at Present. Details:
  PORT_SPATIALGUI.md "M0.5 result". RF branch `spatialgui-m0` b4d9037 -> 2d5ac7a.
- GOAL 2 PARTLY - capture ran on the PAUSE MENU (a.bmp world / b.bmp world+menu / diff = UI). Inventory + chest NOT
  captured: computer use can't open them (inventory = mouse side button -94; injected right clicks never reach the game;
  extra keyboard binds added to options.txt were ignored - options.txt restored from .bak-keybinds). Chest is placed by
  the new /function bfch (BedrockForgeImpactBP, world Jtr3 "My World", sky platform). ASK FERNANDO to add E as inventory
  key in Settings > Keyboard & Mouse (and a keyboard "use" key) before the next capture/M1 test.
- GOAL 3 STARTED - Spatial GUI M1 v0 (RF `spatialgui-m0` 4d7df40): F8 puts the UI on a tilted 3D panel over the
  zoomed/dimmed world (method 2 redirect). Verified: title + pause menu on the panel, title-screen hover/click through the
  panel works. OPEN: in-world menus read the mouse via GameInput (diag: 0 WM_INPUT, GetCursorPos only from RF ImGui) ->
  next step = GameInput hook. Then screen detection (BF) so HUD stays off the panel. See PORT_SPATIALGUI.md "M1 v0".
- NOT STARTED: Cinematic Interactions (waits for M1 input), GeckoBridge (last).
- PC STATE: STABLE RF restored (RendererFoundation.dll = 5246159, `uiCaptureSpike: false`). Kept builds in
  mods\RendererFoundation: .sgm0-a0cd009, .sgm05-b4d9037, .sgm05b-5401c4b, .sgm05c-2d5ac7a, .sgm1-3fe8db8, .sgm1-1a877a6,
  .sgm1-1f6d707, .sgm1-4d7df40 (latest M1). To test M1: copy .sgm1-4d7df40 over RendererFoundation.dll, set
  uiCaptureSpike true, restart, F8. Captures in logs\uicapture\20261028-17* (+ _previews\a/b/diff.png, panel_diag.txt).
  options.txt = original (backup .bak-keybinds). Game closed.
- Build pipeline used: push RF branch spatialgui-m0 -> CI publishes DLL to `spatialgui-m0-builds` -> cloud clone ->
  device_commit_files into mods\RendererFoundation (PC device shell can't clone: no GitHub auth there).
- Computer use notes: the Claude desktop chat panel pops over the game and steals key focus -> click the game's TITLE
  BAR (y~6) before keys (in-world left click = attack). `/` via key "slash", then type "function " + name in chunks.

# Next session handoff (updated 2026-10-28 ~17:00 local, PC session, computer use) - READ FIRST
- GOAL 1 DONE - FANCY IMPACT FRAME FIXED + VERIFIED (Hysteria, Fancy): white world, hurt pig black (bfisky + bfion + punch).
  ROOT CAUSE: "Hysteria VV" had been set as a GLOBAL resource pack (minecraftpe\global_resource_packs.json, 10:26 local).
  Global packs apply to every world and sat ABOVE "Bedrock Forge Impact" in the stack -> the bf:impact fog push no longer
  reached FogColor the same way (symptoms in the block below). Fix: global_resource_packs.json = [] (backup
  .bak-hysvv-global). As a WORLD pack (Impact listed first = above it) Hysteria VV is fine on Fancy - verified.
  RULE: never make a VV RP global; in each world put Bedrock Forge Impact ABOVE the VV RP.
  No shader change was needed for Fancy.
- GOAL 2 DONE - ALL 4 VV PACKS CHECKED IN GAME (world Jtr3 "My World", bfiref camera, Fancy vs VV):
  Every pack's VV pass blew the scene out to near-white: VV auto exposure + the pack's own tonemap. Fix = per-pack
  VV_EXPOSURE_BIAS (+ dehaze/saturation/white balance) in ColorPostProcessing/Fragment.hlsl:
    Insanity (private src) bias 0.12, dehaze 0.35, sat 0.75, WB (1.03,0.97,1.06) + profiles.json: greyer lavender sky, fog 0.05.
      Now close to Fancy (lavender-grey overcast, haze, muted greens). Content log 0 errors.
    Anime bias 0.15 dehaze 0.15 - matches Fancy (vivid blue sky, saturated greens). 4 legacy BiomeRegistry errors only.
    Dread bias 0.2 dehaze 0.2 - same dark grey mood; VV slightly lighter + water paler than Fancy's teal (tune later).
    CursedFog bias 0.16 dehaze 0.2 sat 0.45 WB warm + warmer fog scatter - functional, but still NEUTRAL GREY and lighter
      than Fancy's warm sepia (warmth comes from Fancy's fog colour; cfFinal desaturates any pre-grade tint) -> needs a
      post-grade tint knob in ColorPostVV (e.g. VV_POST_TINT applied after packGradeVV). TODO.
    Hysteria unchanged look; rebuilt with the new hurt test.
  VV IMPACT FRAME on all 5 packs: white world + black pig VERIFIED (bfisky + bfivv). Needed a shared fix: the hurt test
  used h = raw/(raw+1), h.r > 0.02 - with a low exposure bias the pig fell under the floor (only edges went black).
  Now a linear ratio: raw.r > 0.002 && raw.r > VV_HURT_RATIO * max(raw.g, raw.b) (shaders/src/_shared/ColorPostVV).
  All 5 packs' ColorPostProcessing rebuilt + installed (backups *.pre-vvtune / .pre-rawfix / .pre-vvtrim).
- GOAL 3 M0 SPIKE RUN - RESULT: "UI draws seen but their render target is unknown".
  2 captures (in world + pause menu): PSOs 1377, UI-tagged 68 (ui_shaders.txt hashes DO match), UI draws 840, RTVs tracked
  70, but none of the RTV handles bound at OMSetRenderTargets were seen at CreateRenderTargetView -> no snapshot A.
  So tagging works; RT lookup needs a fix before method 1 can be judged (see PORT_SPATIALGUI.md "M0 result").
  Artifact download is blocked on both networks (Azure blob), so spatialgui-m0 CI now ALSO publishes to branch
  spatialgui-m0-builds (commit a0cd009). Installed DLL was restored afterwards: RendererFoundation.dll = 5246159 (stable),
  spike kept as RendererFoundation.sgm0-a0cd009.dll, uiCaptureSpike false. Reports in RF logs\uicapture\20261028-1655*.
  Inventory key on this profile is NOT E (options keyboard_type_0_key.inventory:-94) - computer use couldn't open it.
- NOT STARTED: Cinematic Interactions (blocked on Spatial GUI M1), GeckoBridge (last).
- PC STATE: shaderpack.txt = Hysteria; graphics = VIBRANT VISUALS; "In-game graphics mode switching" turned ON (so Fancy<->VV
  flips work inside a world: Esc > Settings > Video > Mode). World Jtr3 packs = [Bedrock Forge Impact, Hysteria VV]
  (original; backup .bak-vvcheck). Device-shell helpers (lost with the VM): ~/cpp.sh (private pack VV rebuild),
  ~/cpp2.sh (public pack VV rebuild from Downloads copy), ~/setvv.sh, ~/vvgen.
- BUG: BF config\command.txt "vibrant on/off" stores the setting but never switched the graphics mode in game
  (status stayed "command: vibrant on"; first try said "not allowed" because in-game switching was off). Use the settings UI.
- New test function: /function bfisky = noon, sky platform at y200, slowed pig 3 ahead (clean impact-frame view).
- Leftover legacy client-biome files in the VV RPs (mega_spruce_taiga...) still log 4 harmless errors (need delete permission).

# Next session handoff (updated 2026-10-28 ~15:00 local) - READ FIRST
- REGRESSION: FANCY IMPACT FRAME NOT WORKING (Hysteria, both "My World"s). Verified 01:55 today, broken now.
  Symptoms (fog pushed with /function bfion, held 3+ s): noon = screen unchanged, night = screen goes DARK; WHITE appears
  only ~1 s AFTER /function bfioff (during the fog fade-out) - world thumbnails saved right after bfioff are pure white.
  Hurt pig shows solid red (new opaque hurt colour) instead of black.
  Ruled out: VV RP fogs/biomes (moved out -> same), VV post pass (Fancy never loads ColorPostProcessing - shaderpacks.txt),
  modules.json vibrant=false, Hysteria Fancy materials ARE the impact build (06:44 UTC, served per shaderpacks.txt).
  DebugFog (shaderpack.txt=DebugFog, restart): magenta appears in ~0.5 s and stays - but only on SOME fragments (sky
  through leaves / far), near terrain stayed green -> suspicion: RenderChunk/Actor FogColor != the pushed fog colour
  (or is dimmed to ~0 at full fog, failing bfImpactOn's hi > 0.005), while mid-fade values pass the ratio test.
  NEXT: DebugFog with bfion at noon, sample terrain vs sky pixels; log FogColor + FogAndDistanceControl per material;
  check whether the opaque red is_hurt_color (BedrockForgeImpact/render_controllers, HurtColorGen) changed anything
  (move render_controllers out, rejoin, retest). Then re-verify Fancy white world + black pig.
- NOT DONE: turning on Insanity/Anime/Dread/CursedFog VV RPs in a world (built + installed, never seen in game).
- Game left on FANCY, shaderpack.txt = Hysteria, in the "other" My World (+A1sY8g), fog removed.
- Typing via computer use: commands longer than ~16 chars go through the clipboard and paste the user's clipboard ->
  keep function names short (bfion, bfioff, bfivv, bfitest, bfiref). New .mcfunction files only register on world load.
- Port order decided with Novak (after the regression + VV pack check): 1 Spatial GUI (M0 spike: install + test),
  2 Cinematic Interactions (blocked on Spatial GUI M1), 3 GeckoBridge (research branch, last).

# Next session handoff (updated 2026-10-28 ~13:00 local, PC session, computer use)
- VV IMPACT FRAME COMPLETE + VERIFIED (Hysteria, VV, real 4-tick crit timing): whole world white, hit pig black.
  Black target = tools/HurtColorGen (NEW): copies the 211 vanilla render controllers that leave is_hurt_color unset with
  is_hurt_color = opaque red (alpha is clamped to 1; VV's ActorPrepass blends it ~50%: lerp(albedo, OverlayColor.rgb,
  OverlayColor.a), decoded from DXIL) into dev RP BedrockForgeImpact/render_controllers (generated, gitignored).
  ColorPostVV tests the RAW scene (before pack corrections): red > VV_HURT_RATIO (1.8) x max(green, blue) -> black.
  Known: strongly red blocks (red wool, redstone) also go black in the frame; custom-entity RPs (Dweller, Sculk Horde)
  keep their own controllers -> run HurtColorGen-style patch on them if their mobs don't go black. Hurt flash on Fancy is
  now opaque red too (Fancy detection still keys on red OverlayColor - unchanged, but re-verify on Fancy).
  BP: VV marker held 4 ticks past the fog (VV_EXTRA_TICKS; grading overrides fade in) + no double loops on repeat hits.
  Robust alternative if false positives annoy: replace ActorPrepass GeometryPrepass (3 MRT outputs, 36 variants/pass).
- HYSTERIA VV SKY (Novak: "still milky"): measured Fancy sky 90-125 grey vs VV 120-160 cyan. Cause = VV auto exposure
  re-brightening + cyan scatter. Fixed in the VV post pass (new per-pack knobs in ColorPostVV: VV_WHITE_BALANCE,
  VV_SATURATION, VV_DEHAZE; Hysteria: bias 0.32, dehaze 0.45, sat 0.7, WB 1.06/1/0.90) + grey atmosphere (sat 0).
  Now VV sky ~100-130 neutral grey. NOT POSSIBLE with settings: Hysteria's own clouds + sun glow on VV - tested: VV does
  not draw the Sky material on screen (red test sky invisible), and post has no sky mask (scene alpha = 1 everywhere).
  Would need replacing VV's deferred lighting materials (DeferredMixedResolution*) - parked, ask Novak first.
- /function bfiref = noon, clear, fixed camera (6.35 72 -199.87, yaw 161, pitch 8) for Fancy-vs-VV comparison shots.
- Leftover client-biome files for legacy names in the 5 VV RPs (mega_spruce_taiga, mesa_mutated...) log harmless
  BiomeRegistry errors; VVPackGen no longer writes them - delete them when delete permission is granted.

# Next session handoff (updated 2026-10-28 ~12:10 local, PC session, computer use)
- VV LOOK PER PACK: tools/VVPackGen (NEW, see its README) builds a VV resource pack per shaderpack from the game's own
  vanilla VV JSON (brarchive) + profiles.json: atmospherics, volumetric fog, lighting, client biomes, shadows.
  Installed in development_resource_packs: HysteriaVVRP (regenerated, same UUID, active in the beach "My World"),
  InsanityVVRP, AnimeVVRP, DreadVVRP, CursedFogVVRP (built, NOT yet activated in any world / not seen in game).
  Old HysteriaVVRP backed up to com.mojang/_bf_backups/HysteriaVVRP.pre-vvgen.
  Hysteria VERIFIED in game: Fancy reference = grey overcast, sun glow, heavy grey fog, dark greens. VV now matches the mood
  (fog max_density 0.35 to y260, desaturated grey sky, sun x0.4, sky light 0.5) + VV_EXPOSURE_BIAS 0.55 -> 0.42 (private src).
  Still a bit brighter than Fancy; tune profiles.json -> build -> rejoin. Gotchas: fog ids can't be minecraft:*,
  "weather" only under volumetric.density.
- IMPACT FRAMES ON VV: WHITE WORLD WORKS (verified). FogColor never reaches VV's post pass, so the BP now sets the player's
  VV colour grading midtones GAIN to (4, 0.05, 4) for the frame (vanilla gains are always 1; the game blends overrides in, so
  ColorPostVV tests thresholds x,z > 1.6 & y < 0.8). Tiny midtones OFFSET markers did NOT survive (don't retry that).
  Setting vvShader (default true) skips the old posterize grading. All 5 packs' ColorPostProcessing rebuilt + installed
  (backups *.pre-vvimpact). Test: /function bfitest (pig 3 ahead, camera down), /function bfivv (impact, 3 s hold).
- BLACK TARGET ON VV: NOT DONE. VV shows NO red hurt overlay on the pig (checked frame by frame), so the post pass can't find
  the target. NEXT options: (a) ActorPrepass replacement: when FogColor is magenta and OverlayColor red -> write black albedo,
  post then keeps near-black pixels black (needs the GeometryPrepass MRT output decoded); (b) RP render controller override
  making is_hurt_color black (but Fancy's detection keys on red OverlayColor - would need both changed).
- Shaders only reload on a GAME RESTART (VV<->Fancy flip reloaded ColorPostProcessing once, then cached). Restart = Save &
  Quit, window X (closes fully now), then open the instance's Minecraft.windows.exe app (~40 s to menu).
- Debug: #define BF_DEBUG_GRADING in a pack's ColorPostProcessing/Fragment.hlsl draws the grading uniforms as top bars.
- Git: the PC device shell (Linux VM) has git; the cloud session pushed via add_repo. Windows Git installer still in
  Downloads\BedrockForge-Installers (only needed for pushing from Windows).
- Untouched leftovers in the instance BP functions (unregistered, safe to delete): bfivvlong, bfmon, bfmoff.

# Next session handoff (updated 2026-10-28 ~10:50 local)
- VV SHADERS: HOOK PROVEN. Packs can replace VV's final pass (ColorPostProcessing): DebugVV pack turned the world red
  on VV (UI untouched). shaders/src/_shared/ColorPostVV.fragment.hlsli = vanilla exposure path + raster/UI composite
  (decoded 1.26 DXIL) + per-pack packGradeVV(). Installed in ALL 5 packs (Anime ACES+sat, Dread ACES+desat+grain,
  CursedFog cfFinal, Hysteria hysFinal(rec709->2020) bias 0.55, Insanity insFinal). Verified Hysteria on VV in game:
  60 fps, Hysteria grade active, but the scene is too bright/hazy = VV's own atmosphere/fog. NEXT: per-pack VV RP with
  atmospherics + fog (+ lighting) tuned to each pack (HysteriaVVRP from another session has lighting+shadows only,
  and is active in the newest "My World"). Then impact frames on VV (white world possible in ColorPostProcessing via
  @uniform FogColor if bgfx keeps it set; black target needs the Actor*Prepass/ForwardPBR materials).
- Another session made shaderpacks/HysteriaVV (same idea, ColorPostProcessing only) - superseded by Hysteria's own VV pass;
  shaderpack.txt is now "Hysteria" (works on Fancy AND VV). DebugVV + DebugFog are debug packs only.

> (Merged 2026-10-28: the two UTC blocks below came from the cloud/GitHub side; items 1 and 5 of that checklist are done - see the blocks above.)
# Next session handoff (updated 2026-10-28 ~07:45 UTC, PC connected, Novak away - nothing tested in game)
TOMORROW'S CHECKLIST (one at a time, in this order; each line says how to undo it):
1. Hysteria VV (runbook section 2, installed): launch -> settings say Vibrant Visuals; soft sun shadows that move;
   Hysteria colours; amber moon; UI not graded; switch back to Fancy/Hysteria without crash; F3 FPS.
   Logs: shaderpacks.txt "ColorPostProcessing <- HysteriaVV". Undo: shaderpack.txt = Hysteria, options graphics_mode:1,
   modules.json vibrant false (all have .bak-20261028).
2. Dread Atmosphere script (runbook 3b, installed): only in worlds My World AWJgm+UJIEM= / From The Fog Test / test.
   Leaves + dust still fall; /scriptevent bf:amb x prints nothing; ContentLog 0 errors. Undo: rename main.js.debug-bak back.
3. Motion blur (runbook 3a): nothing changed on the PC - stays OFF as Novak asked (all postfx.json 0). Repo CursedFog 0 too.
4. Spatial GUI M0 spike (RF branch spatialgui-m0, commit cb579bb, CI run 40648827763 green, artifact
   RendererFoundation-client-windows-x64-cb579bb... kept until 2027-01-26). NOT installed: this session had no way to
   copy a DLL to the PC. Install = rename RendererFoundation.dll -> RendererFoundation.5246159.dll, copy the artifact's
   RendererFoundation.dll in, set "uiCaptureSpike": true in RendererFoundation.json, inventory open + F7.
   Steps + how to read report.txt: docs/PORT_SPATIALGUI.md "M0 status". ui_shaders.txt already on the PC.
   Undo: rename the 5246159 DLL back (uiCaptureSpike false also makes the new DLL behave like the old one).
5. ZIP-copy sync (from the "PC runbook section 0" chat): Downloads\BedrockForge-main holds VERIFIED sky fix v2
   (shaders/src/_shared/SkyFull.vertex.hlsli) + ShaderForge --impact + Anime/Dread Actor+Sky + Dread/CursedFog Clouds
   (FogColor) - never committed. Folder access was refused while Novak was away -> approve access to
   ~\Downloads\BedrockForge-main next session, then diff those files against main and commit.
6. Cinematic Interactions M1: BLOCKED - needs Spatial GUI M1, which needs the M0 result (item 4). Not started.
Other: impact-frame white/black work from the section-0 chat is still open (DebugFog pack installed for it).

# Next session handoff (updated 2026-10-28 ~07:10 UTC, PC connected)
INSTALLED, NOT YET SEEN IN GAME: GOAL 1 Hysteria-VV real shadows (runbook section 2, findings written there).
- shaderpacks\HysteriaVV\ (renderer/materials/ColorPostProcessing.material.bin, postfx.json = Hysteria's bloom+CAS, src\ PRIVATE).
  Build report: ColorPostProcessing 2 fragment blobs replaced, 0 kept vanilla.
- RP "Hysteria VV" (uuid 09d44b3b..., from tools/HysteriaVV/build.py) in development_resource_packs\HysteriaVVRP, added at the TOP
  of My World (+A1sY8g-qtk=, the one played 10-28) world_resource_packs.json (backup .bak-20261028).
- config\shaderpack.txt = HysteriaVV (old: shaderpack.txt.hysteria.bak). modules.json shaderpacks.settings.vibrant = true
  (backup .bak-20261028). options.txt graphics_mode:2 = Vibrant Visuals (backup options.txt.bak-20261028).
- Rollback: shaderpack.txt = Hysteria, options graphics_mode:1, vibrant false (or restore the .bak-20261028 files).
- FIRST THING after Novak's test: logs\shaderpacks.txt must list "ColorPostProcessing <- HysteriaVV"; ContentLog 0 errors for
  Hysteria VV; check config\shaderpack.crashed (crash guard). Tunables: orbital_offset_degrees sign (40) and moon brightness.
- Not in repo/handoff before: someone installed a Hysteria SKY FIX on 2026-10-28 02:38 UTC (src Sky/Vertex.hlsl, Stars, SunMoon,
  _shared/SkyFull.vertex.hlsli; Sky.material.bin.pre-skyfix kept; BUILD_REPORT.skyfix.txt). Its source is only on the PC.
- ShaderForge works on the PC shell too (lazurite + dxc installed in the device VM; copy of tools/ShaderForge md5-verified).
STILL OPEN: runbook section 3 (motion blur, Dread counters), section 4 sky (check if the 10-28 sky fix solved it).

# Next session handoff (updated 2026-10-28 ~01:55 local) - SUPERSEDES the impact/VV lines of the block below
- IMPACT FRAMES ON FANCY: WORKING, verified in game (Hysteria): whole world white, hurt pig black.
  Why v1 failed: the game FADES fog colour (~0.3 s in, ~0.5 s out; measured with the DebugFog pack), so pure magenta
  was never reached. Detection now = fog heading to magenta: min(r,b) - g > 0.3*max(r,b) (ShaderForge --impact).
  BP: fog held WHITE_FRAME_TICKS=4, overlapping crits extend the same frame (no double push); bfioff removes x3.
  All 5 packs rebuilt + installed. Particles (vanilla Particle material) stay as is (grey specks) - optional later.
  Shaderpack "DebugFog" left installed (debug only; never set it as active for play).
- SHADERS ON VIBRANT VISUALS: NOT DONE - needs its own session. Findings: VV draws with *Prepass (G-buffer),
  Deferred*, *ForwardPBR, then ColorPostProcessing (tonemap + VV colour grading; 24 uniforms, s_ColorTexture,
  s_RasterizedColor, s_AverageLuminance...). Options: (a) port each pack's final grade into a ColorPostProcessing
  replacement (decode vanilla tonemap first - big), (b) grade pass in Renderer Foundation's post-FX at Present (C++/CI,
  works in every mode), (c) per-pack VV resource pack (color_grading/atmospherics/fog JSON) for the look + VV shadows.
  Impact frames on VV still use the old BP posterize (grading API); white/black on VV needs (a) or (b).
- Game left on FANCY graphics (VV -> Fancy for testing). My World.

# Next session handoff (updated 2026-10-28 ~01:35 local, PC session, computer use)
Novak's 2026-10-28 report -> status:
- SKY half missing / grey / no clouds: CAUSE = sky fix v1 folded LOCAL space (sky plane local y=0, height is in u_model)
  -> fold never ran + vertical direction lost. FIXED v2 (_shared/SkyFull.vertex.hlsli folds world space). VERIFIED in game
  (Hysteria, Fancy, y200: one continuous shader sky to the horizon, Hysteria clouds visible, sun drawn).
- Motion blur: "motion_blur": 0 in every postfx.json (backups postfx.json.pre-noblur). Only CursedFog had it on.
- Mob speed: Dweller BP movement 0.53/0.4/0.27 (was 0.6/0.45/0.35, original 0.5/0.35/0.21), chase x1.05 (was 1.35);
  knockback_resistance kept 0.6. Sculk Horde + Dweller RP walk/run anim_time clamp(speed*1.6, 0.6, 1.2) (was *3.0, 0.75..2.5
  -> legs ran up to 2.5x = "too fast"). Boss movement values were never changed. Backups: _backup_animspeed/, ice_bear_2026.json.fast.bak.
- Impact frames checkerboard on Fancy: native overlay texture failed to load -> config.json impact.useFrameTextures=false.
  The B/W part only ever worked on VV because the BP uses VV colour grading.
- NEW white-world / black-target impact frame for Fancy (UNVERIFIED - first in-game test showed NO white):
  BP pushes fog "bf:impact" (#FF00FF, RP fogs/bf_impact.json) for 3 ticks; ShaderForge --impact wraps every fragment that
  sees FogColor: white, actors with red OverlayColor (hurt) black. All 5 packs rebuilt with it (backups renderer_backup_pre_impact/).
  The shader did NOT react -> FogColor uniform is not the raw fog_color (blended/dimmed/transitioned?). NEXT: shaderpack
  "DebugFog" (installed: left half terrain = FogColor, right half = FogAndDistanceControl) -> shaderpack.txt=DebugFog, restart,
  /function bfion vs bfioff, read the colours, then pick the detection (colour ratio or fog distances). If neither is usable:
  native path (RENDERING_PLAN R4: BF sets a uniform from ImpactFrames.cpp) - needs C++ + CI.
  Test helpers in BedrockForgeImpactBP/functions: bfitest (creative/noon/clear/pig), bfihit (damage pig + push fog), bfion, bfioff.
- Shaders on Vibrant Visuals: NOT DONE. BF packs only replace Fancy materials; VV draws with *ForwardPBR / deferred
  materials, so on VV nothing of the pack applies (confirmed: only SunMoonForwardPBR/ActorForwardPBR etc. opened).
  = runbook section 2 (Hysteria-VV mode), a project of its own.
- Computer use notes: typing ":" "@" "~" goes via clipboard and pastes the USER's clipboard -> put commands in .mcfunction
  files and run /function <name>. Game X button closes the window but the process lingers; LeviLauncher then ignores
  Launch (stuck "waiting for game window") - Novak must end Minecraft.Windows.exe in Task Manager.
Repo copy (Downloads ZIP, no git): tools/ShaderForge/build.py (--impact), shaders/src/_shared/SkyFull.vertex.hlsli v2,
  Anime/Dread Actor+Sky, Dread/CursedFog Clouds (FogColor), postfx.json motion_blur 0. Commit these.

# Next session handoff (updated 2026-10-27 evening, PC session via device shell)
DONE: PC_RUNBOOK section 0 verified live (table rewritten - NOTE game data lives in <instance>\Minecraft Bedrock, no repo checkout
on the PC, RF is ENABLED). Section 4 sky fix v1 INSTALLED in all 5 BF packs (Anime, Dread, CursedFog, Hysteria, Insanity):
Sky vertex fold (shader sky now covers below the horizon) + per-pack SunMoon/Stars. Details + rollback: PC_RUNBOOK section 4.
NOT PUSHED: this session had no git access. Changed repo files (in Downloads\BedrockForge-main ZIP copy):
  docs/PC_RUNBOOK.md, docs/NEXT_SESSION.md, shaders/src/_shared/SkyFull.vertex.hlsli,
  shaders/src/{Anime,Dread,CursedFog}/{Sky/Vertex.hlsl, SunMoon/Fragment.hlsl, Stars/Fragment.hlsl}  -> commit these.
  Private (never commit): shaderpacks/{Hysteria,Insanity}/src/{_shared/SkyFull.vertex.hlsli, Sky/Vertex.hlsl, SunMoon/, Stars/}.
NOT DONE: real sun direction / time of day + moving sky clouds -> needs R4 native uniform hook (C++, CI). Untested in game.
FERNANDO TO TEST: restart game, flat world, y 200: horizon / up / down at noon, sunset, night, per pack. Report seams,
  missing terrain below the horizon, or any vanilla band.

# Next session handoff (updated 2026-10-27, cloud-only session - PC was not connected)
DONE + PUSHED: docs/PORT_SPATIALGUI.md (goal 3), docs/PORT_CINEMATIC.md (goal 4), docs/PC_RUNBOOK.md (exact steps
for everything that needs the PC). Nothing installed, no DLL/pack change, PC state same as 2026-10-23 below.
NOT DONE (needs PC): goal 1 Hysteria-VV shadows, goal 2 motion blur check + Dread Atmosphere debug counters,
sky bug. Follow docs/PC_RUNBOOK.md sections 0 -> 4. Start with section 0 (verify PC paths - never confirmed live).
FERNANDO'S TEST 2026-10-27: mob animations good; FPS 15-18 (was 42-47); SKY BROKEN in both shader skies (upper half
shader but stationary, lower half vanilla). His rule: get this mod perfect before starting any other mod port.
Cloud findings: only Sky (+Clouds) material replaced -> sun/moon/stars/lower sky vanilla; no sun-dir/time uniform.
Motion blur: RF math OK; only CursedFog's postfx.json enables it (1.25) -> likely why it was never seen.
Dread Atmosphere: leaves/dust/counters script exists only on the PC (repo builder still fog-only) -> sync back.
GeckoBridge: deferred by Novak; branch geckobridge/compat-audit-20261025, do not merge, test JARs off GitHub.

# Next session handoff (updated 2026-10-23, stopped early: user near weekly usage limit)
INSTALLED + VERIFIED IN GAME: BF 361836d (prev .d3a2759.dll), RF 5246159 (prev .a0f4909 / .ec06850). Active pack Hysteria.
- RF F6 overlay works (D3D12). Clicking it crashed the game once (std::mutex re-entered via SetCapture) -> fixed in 5246159.
- Post effects run (F6 "Post effects": bloom/CA/CAS/motion blur, from shaderpacks/<Pack>/postfx.json via BF_GetPostFx).
  CA + bloom seen in game. Motion blur (camera rotation only) NOT visually checked (could not turn the camera by script).
- Leaves now get the packs' shading + wind (Seasons variants). Hysteria clouds fixed (no streaks), ~42-47 fps.
- Ambient falling leaves + dust: Dread Atmosphere BP/RP (gitignored packs/). Works ("/scriptevent bf:amb x" prints
  counters); My World's trees are mostly non-leaf blocks so few leaves fall there. Debug counters still in main.js.
- Effects run on the swapchain image, so they also touch the HUD; they pause in menus.
TODO: real shadows (Hysteria-VV mode: VV JSON + ColorPostProcessing replacement); verify motion blur; Insanity/CursedFog
  postfx in game; tidy dust density; remove debug counters; FPS of Hysteria; earlier OPEN list below still stands.

# Next session handoff (updated 2026-10-22 20:05 UTC)
VERIFIED IN GAME TODAY: CursedFog, Insanity, Hysteria, Dread shaderpacks on Fancy (previews in chat); Dread Atmosphere on
VV; mob animations (0 content errors; Dweller walks/stalks/attacks); BF+RF coexistence; crash guard.
INSTALLED: BedrockForgeCore d3a2759 (prev .2a13305.dll). Active pack: Hysteria. RF disabled (manifest.json.disabled),
RF DLL 843e0cf; build e2757eb (Present logging) is on rf-builds - install + enable to find why the overlay never inits.
PRIVATE PORTS: Insanity / Hysteria sources only on the PC (shaderpacks/<Pack>/src) + /home/claude/private_ports (cloud,
temporary). Never commit them (AGNYA licence). Cursed Fog is CC BY 4.0 -> in repo (shaders/src/CursedFog).
Switching packs: write mods/BedrockForgeCore/config/shaderpack.txt then RESTART (live reload doesn't re-read materials).
Computer use: chat commands can be typed (/ then type + Return). Close: Save&Quit, title-bar X, then LeviLauncher
Launch -> "Force Launch" (old process lingers). Approvals expire after 30 min idle; ask the user in chat first.
OPEN: real time-of-day/sun direction for shaders; RF overlay; full-screen pass (bloom, chromatic aberration, motion blur,
CAS); Hysteria clouds; Nether/End variants; FPS of Hysteria (~40); live material reload; Fullbright v3 / zoom / hit
colour / impact crit-only / Angel of Reaping still untested by hand; remaining client modules (freelook, block outline,
nametags, hitboxes); leftover .tar files in mods/BedrockForgeCore (need delete permission).

# Next session handoff (updated 2026-10-22 17:00 UTC)
INSTALLED, NOT YET SEEN IN GAME (needs one launch from LeviLauncher):
- BedrockForgeCore 2a13305 (prev: .29f18fc.dll, .b9.dll). New: shaderpack.txt authoritative + watched (live switch),
  config/command.txt (reload | vibrant on|off | rescan), BF keeps serving when RF loaded, CRASH GUARD
  (config/shaderpack.running; if the last run crashed with pack X -> config/shaderpack.fallback = Dread; writes shaderpack.crashed).
- Active pack: CursedFog (shaders/src/CursedFog = port of Cursed Fog V1.0.10, LoLip_p, CC BY 4.0; see PORTING.md).
  Uses ShaderForge's new // @uniform (ViewPositionAndTime, FogAndDistanceControl, LightWorldSpaceDirection, u_viewRect
  appended to the fragment uniform tables). FIRST THING: launch -> My World -> screenshot; check logs/shaderpacks.txt and
  logs/crash. If u_viewRect isn't filled, stripes/CRT use 1920x1080 fallback (would look offset at other sizes).
  Verify: day red tint + desat 45%, black side stripes, CRT/vignette, grain, exp2 fog, no clouds; night very dark/purple.
- Dread Atmosphere BP now CLEARS the Dread fog (Cursed reads the real fog colour). RP stays (VV grade).
- Fancy graphics (graphics_mode:1), fullbright off. RF disabled; its config materialBinLoaderEnabled=false.
CURSED FOG TODO: SunMoon/Stars materials (stage them), water waves (gbuffers_water), Nether/End (world-1/world1),
entity variants with Change_Color/Emissive, chromatic aberration + interlace + motion blur -> RF full-screen pass.
MORE HORROR PACKS (Modrinth, licence checked): Hysteria (3.7M dl, AGNYA: private mods allowed, public needs permission;
Photon-based, 18k lines), Insanity (8M, AGNYA, 11k lines), Somber (MIT, 660 lines), Lost Signal VHS (MIT, ~2k lines),
Ancient Dream (GPL-2.0), Optimism (MIT), HyShaders Horror (MIT). Downloads in /tmp/claude-0/dl/others (cloud, temporary).

# Next session handoff (updated 2026-10-22 16:00 UTC)
STATE ON THE PC (1.26.51.01 instance):
- options.txt graphics_mode:1 (FANCY; was 2 = Vibrant Visuals, backup options.txt.bak-vv). Fullbright module OFF (backup modules.json.bak-fb).
- Custom shaders DO run on Fancy: proven with the DebugRed pack (all terrain red). Dread's blobs replace the same slots.
- Why Dread looked vanilla: (1) the ForgeRender "pack" slider is an INDEX saved in modules.json and wins over shaderpack.txt;
  adding DebugRed shifted Dread 2->3 so slot 2 = DebugRed; (2) with Renderer Foundation loaded BF stopped redirecting
  (yield) and RF's loader served nothing. 9461ee7 fixes both: shaderpack.txt is authoritative + WATCHED (write a name into
  it -> switch + reload), config/command.txt = reload | vibrant on|off | rescan, BF keeps serving with RF loaded.
- Game left RUNNING in My World with DebugRed (red terrain) when Novak left; screen locked -> computer use blocked
  ("desktop shell is frontmost"). Don't call request_access unattended.
- To finish: install the 9461ee7+ DLL (rename the loaded DLL first - renaming works while the game runs), shaderpack.txt=Dread,
  next launch -> verify Dread on Fancy, then test live switching by writing shaderpack.txt / command.txt=reload and reading
  logs/shaderpacks.txt ("cleanReloadMaterials ran", material open counts).
- Dread Atmosphere RP+BP (VV grade + fog) on in My World + From The Fog Test. Content logs: ZERO errors in both worlds.
- Renderer Foundation: manifest.json.disabled; DLL = 843e0cf (init step logging). Overlay init failed on 0b01034 (reason
  truncated in log). Keep disabled until the overlay works.
GOAL (Novak): shaders must look 1:1 like the Java shaderpack, not similar. Assumed Cursed Fog (LoLip_p, CC-BY-4.0, Modrinth);
asked him to confirm + allow modrinth.com / api.modrinth.com / cdn.modrinth.com (blocked in cloud AND on the PC sandbox).
Port plan: gbuffers_* -> RenderDragon materials (RenderChunk/Actor/Sky/Clouds/Weather...), composite/final -> needs a
post-process pass (Fancy has none: inject a full-screen pass at Present or use VV's ColorPostProcessing material).

# Next session handoff (updated 2026-10-22 14:40 UTC)
STATE ON THE PC (1.26.51.01 instance; folder access granted):
- BedrockForgeCore b9 (abd455a). Dread shaderpack v2 active (BF serves it: mods/BedrockForgeCore/shaderpacks/Dread, shaderpack.txt=Dread).
- Renderer Foundation: DLL 0b01034 installed but DISABLED (manifest.json renamed manifest.json.disabled) because 33f2ec1 crashed the
  game in ImGui_ImplDX12_CreateDeviceObjects (legacy init had no command queue). 0b01034 takes the queue from the swapchain, uses
  ImGui 1.91 InitInfo, and wraps the overlay in an SEH guard. To test: rename manifest.json.disabled -> manifest.json, launch, check
  logs/latest.log for "[RF] overlay ready" and logs/crash/. RF config shaderPack=Dread (copy in mods/RendererFoundation/shaderpacks).
- Animations: installed SculkHordeRP fixed in place (GeckoLib keyframe objects + channel-level {"vector"} values -> Bedrock; timeline
  instructions dropped; walk/run anims sped up with movement). generate.py does the same for future ports. NOT YET VERIFIED IN GAME:
  enter My World, then grep the newest Minecraft Bedrock/logs/ContentLog*.txt for "[Animation][error]" (expect 0).
- Dweller faster: movement 0.6/0.45/0.35 (stand/crouch/crawl), chase melee speed x1.35 (installed BP + overlay in repo).
- From The Fog (Bedrock) v1 installed; world "From The Fog Test". content_log_file=1 in options.txt (backup options.txt.bak-contentlog).
- Computer use: the game window is "Minecraft.windows" (minecraft.windows.exe, resolve only while running). Grants expire after 30 min
  idle and a re-request BLOCKS until someone approves -> overnight runs lost 8 h waiting. Don't re-request unattended.

# Next session handoff (written 2026-10-21 ~20:30 UTC)
State: all work committed + pushed to github.com/Novakify/BedrockForge (main). CI build #39 (commit ec1ab0a) green -> DLL on `builds`.
PC instance: C:\Users\<you>\AppData\Roaming\levilauncher.exe\versions\1.26.51.01\mods\BedrockForgeCore
(installed = b9 / commit abd455a, md5 1f9783e6..., backup BedrockForgeCore.b8.dll). Logs: mods/BedrockForgeCore/logs/diag.txt + shaderpacks.txt (rewritten every ~10 s).
Folder access to the instance is now granted (persists for later runs).
See docs/EXPERIMENT_LOG.md E-020.

First thing next session:
0. Get folder access to the instance folder (one prompt), back up BedrockForgeCore.dll (rename to .b8.bak), install the ec1ab0a+ DLL
   from the `builds` branch (unique staged filename), launch once from LeviLauncher.

Renderer Foundation (separate AGPL-3.0 project, Novak's call: private fork, kept separate from Bedrock Forge):
- Branch `renderer-foundation` of this repo (upstream BetterRenderDragon history kept), built DLL -> branch `rf-builds`.
  Cloud worktree: /home/claude/rf (git worktree of this clone). Move to Novakify/RendererFoundation once Novak creates it.
- Install: copy rf-builds/RendererFoundation into <instance>/mods/ next to BedrockForgeCore. Bedrock Forge's ForgeRender then
  stops redirecting materials (it detects RendererFoundation.dll). F6 = overlay (free the mouse first with Esc).
- Test: overlay shows (D3D12 + GPU name), shaderpack combo serves Anime, "Served materials" window, resource-pack shader,
  Reload shaders, Vibrant Visuals toggle. Never copy RF code into Bedrock Forge (licence) - only coexist.

Shine 3.0 -> Bedrock conversion (tapeQ's mod, Novak has permission; credit tapeQ, nothing is ours, keep private):
- Branch `shine-bedrock` (worktree /home/claude/shine): README, PERMISSION.md, CONVERSION.md (133 features -> routes),
  tools/convert_assets.py (jar -> Bedrock RP: 81 particles, 49 sound events, 34 textures; output in build/, gitignored).
- Jar: CurseForge file 8659331 (curseforge/forgecdn domains now allowed in the cloud). Decompiling was blocked by the
  session classifier -> waiting for tapeQ's 3.0 source (Novak asked on Discord). Then: particle motion/spawn rules,
  shaders (bloom/rim/no-shading/post first), config -> RF overlay.

Priority order:
1. Test Fullbright v3 (tessellator light floor + relightAllRenderChunkGeometry). Enable at night / in a cave; diag.txt should show
   "tessellator light" climbing and "relights" > 0. If terrain doesn't change: the 1.26 tessellator may not use BlockTessellatorCache
   -> fall back to a shader path (needs a runtime flag channel into the Anime RenderChunk shader).
2. Test ForgeRender (menu: Visual -> ForgeRender):
   a. shaderpack slider (label shows name), then "Reload materials now" -> does shaderpacks.txt "saw N material opens" grow and
      does the look change? If cleanReloadMaterials does NOT re-open files, find the real 1.26 reload path (needs the exe;
      ideas only from BRD: discard frame + free compiled shader blobs).
   b. put a test resource pack with renderer/materials/<X>.material.bin in the global stack -> shaderpacks.txt lists it
      ("<X> <- pack") and the material is served "rp:<X>". Check that the listed stack order is bottom-to-top.
   c. Vibrant Visuals toggle (assumes GraphicsMode::Advanced == VV); status text in the module description says why if refused.
3. Actor AlphaTest: source now compiles the dither fade out (BF_ACTOR_DITHER). Rebuild Anime with ShaderForge using the PC's
   vanilla materials, rename .hlsl.disabled -> .hlsl, test mobs visible; then re-add dither.
4. Untested: zoom (hold C), hit colour, impact frames (NOW CRIT-ONLY: jump + hit a mob while falling; plain hits must NOT flash), chat compact, The Dweller (/ib:spawn), Angel of Reaping.
   Aim with `/tp @s ~ ~ ~ facing @e[type=pig,c=1]`; attack with left_mouse_down/up (plain clicks don't register).
5. Remaining modules: freelook, block outline, nametags, hitboxes, pack switcher, movable HUD. (Toggle sprint/sneak exist as vanilla
   options in 1.26 - low priority.)
Computer-use notes: close the game with alt+F4 (its X can be under Task Manager); launch ONCE from LeviLauncher; Play -> click + Enter;
world card -> mouse down/up; hold_key rshift or key rshift opens the menu. Game input from computer use is ignored (E-015).

## Status update (2026-10-29, remote run)
- RF branch spatialgui-m0 HEAD 9f16d83 (M1 v0.4 diagnostics), CI success. Builds branch has RendererFoundation.dll (sha e2b858cd…).
- PC: v0.4 DLL installed as mods\RendererFoundation\RendererFoundation.dll, uiCaptureSpike true. Stable backup RendererFoundation.5246159.dll and config backup RendererFoundation.json.bak-stable exist.
- options.txt: inventory rebound -94 -> 73 (I). Backup options.txt.bak-before-I-20261028.
- Game launched via LeviLauncher (Launch on 1.26.51.01). The game window never came forward: the desktop shell and taskbar block clicks, and alt+tab needs systemKeyCombos. The DLL is locked while the game runs, so the stable restore failed.
- NOT DONE: in-world mouse test (panel_diag.txt still shows last session's data), screen detection, inventory/chest/crafting capture.
- Next run: close the game (or have Novak close it), restore the stable DLL and uiCaptureSpike false if needed, then relaunch and read logs\uicapture\panel_diag.txt.

## Status update 2 (remote run, after computer access re-approved)
- Game ran, I key opens inventory (rebind works). F8 puts the inventory on the 3D panel: frame, zoom, dim all render. No crash.
- panel_diag v0.4: GetCursorPos 932 calls, 929 remapped; GetRawInputData 0 reads; ClipCursor 0 calls. So in-world menus read GetCursorPos (the remap runs), not raw input.
- Hover is still wrong at the panel edge: pointer on the top-left inventory slot highlights the slot one row down and right (Gravel). Near the centre the remap barely changes the point, so the centre test looked right.
- Likely cause: the ray-pick in SpatialPanel.cpp remapClient does not match the drawn quad (toClip / computeGeom / aspect). Next: calibrate by drawing a test marker at the remapped point, or compare toClip(corners) with remapClient inverse for the four corners.
- Not done: screen detection (panel for inventory/chest/crafting only), chest and crafting captures, Cinematic prompt.
- PC state: v0.4 DLL active, uiCaptureSpike true, game still running with the panel on. Stable DLL 5246159 on disk for rollback (config backup RendererFoundation.json.bak-stable).
