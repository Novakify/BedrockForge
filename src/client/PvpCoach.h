#pragma once
// PvP Coach: the client half of PvP Lab (resources/pvplab). The lab's script sends coach events as chat lines that
// start with "PVPLAB|"; we hide them and draw them as a HUD. It only ever shows what the lab measured about YOUR
// play (range, combos, jump-reset timing, hit selects, drill reps). It never aims, clicks or moves for you, and it has
// nothing to show on servers (no lab events there), so it's inert on Hive.
#include <string>

namespace bedrock_forge::client { struct Frame; }

namespace bedrock_forge::client::pvpcoach {
/// a chat line arrived; returns true if it was a PvP Lab event (and must be hidden)
bool onChat(std::string const& message);
/// draw the coach HUD (called by the "pvp_coach" module)
void draw(bedrock_forge::client::Frame& f);
/// PvP Lab clean view is on right now: every other client visual is held off (Renderer Foundation hears it via Atmos.txt)
bool cleanActive();
/// you are in the PvP Lab right now (its world, or its events are coming in), whatever the clean-view setting
bool inLab();
/// keep the clean view in step with the lab (call every client frame, in or out of the lab)
void tickClean();
} // namespace bedrock_forge::client::pvpcoach
