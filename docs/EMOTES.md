# Emotes

Status 2027-01-01: seen in game (test world, BF 711d5d5): wheel, grid, several dances, switching between them, your own skin, view
and skin restored after. About 140 FPS dancing, 190 standing (4K, Event Horizon G2). Not tried: Hive, worn armour, wide-arm skins.

- **Use**: key G (Emotes module, Cosmetics tab). Tap = wheel stays open; hold, point, let go = play. 1-8, scroll / arrows = page,
  Q / E = section, Tab = grid of all, right click = favorite (config/emotes.json). Ends on move, jump, sneak, click, a push
  (0.35 block) or death. Camera goes to third person and back.
- **Only on your screen.** Nothing is sent to the server.
- **How it draws**: the local player alone is switched to the client entity `bf:emote_player` (`setActorRendererId`, the
  way FiguraBridge does it; FiguraBridge stands down while `emotes::active()`). 73 one-pixel slices = 73 bones, pivot 0,
  driven by `v.bfe<i>rx..sz`, written every frame. Third person only. Worn armour and held items are shrunk away.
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
