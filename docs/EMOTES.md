# Emotes

Status 2027-01-01 (BF 1aa3e18, test/emotes): works with no pack switched on. In the test world at 4K with Event Horizon and BF Cosmetics
off, five pairs: standing 258-263 FPS, dancing 266-271, no gap over 5 ms when a dance starts (opening the wheel: one ~39 ms gap).
Open before merging to main: the same run with BF Cosmetics on (an older build lost ~5% there), a Character Creator face seen in game
(fixed, checked offline with a real look's data only). Not tried: Hive, worn armour.

- **Use**: key G (Emotes module, Cosmetics tab). Tap = wheel stays open; hold, point, let go = play. 1-8, scroll / arrows = page,
  Q / E = section, Tab = grid of all, right click = favorite (config/emotes.json). Ends on move, jump, sneak, click, a push
  (0.35 block) or death. Camera goes to third person and back.
- **Only on your screen.** Nothing is sent to the server.
- **How it draws**: the local player alone is switched to the client entity `bf:emote_player` (`setActorRendererId`, the
  way FiguraBridge does it; FiguraBridge stands down while `emotes::active()`). 73 one-pixel slices = 73 bones, pivot 0,
  written straight into the pose (`ActorSkeletalAnimationPlayer::$applyToPose`, only for `animation.bf_emote.drive`): no Molang. Third person only. Worn armour and held items are shrunk away.
- **The client brings its own files**: `resources/resource_packs/BedrockForge` -> `mods/BedrockForgeCore/resource_packs`; LeviLamina puts a
  mod's packs into the game by itself. `logs/clientpack.txt` says "in the game". BF Cosmetics is not needed.
- **Skins**: `SkinBake.h` turns any look (64-4096 px, 64x32, skin-pack models, Character Creator with its face) into one plain skin.
- **Files**: `src/client/EmoteCore.h` (clips, bone maths, wheel figures; no game headers), `Emotes.cpp` (player),
  `EmoteMenu.inl` (wheel + grid, included by Menu.cpp), `tools/Emotes/build_pack.py` (writes the pack side),
  `tests/emotes/EmoteTests.cpp`.
- **Add an emote**: drop `<id>.bfemote` in `resources/emotes`, add it to `index.json` (name, section). New section names appear
  as tabs by themselves. Format: see `Clip` in EmoteCore.h. Bone order: `tools/Emotes/bones.json`.
- **Licence**: the 14 dances in the Dances section were tracked with GVHMR, which is non-commercial. Sort that out before a public
  release. Twerk and Tube Man are hand-made.
- **Learned in game**: a player with a custom skin has a renderer id of its own (`minecraft:player.0.<uuid>.<n>`). Going back to plain
  `minecraft:player` shows Steve until you rejoin, so the id from before is kept and put back (logs/emotes.txt). On our own
  client entity the texture is the file it names, not your skin: the DLL paints your skin over the pack's 128 x 128
  placeholder `textures/entity/bf_emote_skin`.
