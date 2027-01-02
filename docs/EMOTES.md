# Emotes

Status 2027-01-01: built on `test/emotes`, compiles in CI, core test passes, wheel checked with an offline rasteriser.
**Not yet loaded in the game.** Needs: DLL + `resources/emotes` + BF Cosmetics pack 0.2.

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
- **To check in game**: skin sides (left / right not swapped), slice turn directions, wide-arm skins, armour hidden, FPS,
  view restored after an emote, Hive.
