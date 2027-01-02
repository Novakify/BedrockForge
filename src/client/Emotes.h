#pragma once
// Bedrock Forge client - emotes: your player dances as a rubber body on your own screen (docs/EMOTES.md).
//
// A clip (resources/emotes/*.bfemote) holds the place, turn and size of 73 one-pixel slices of the player for every
// frame. While an emote plays, the local player - and only it - is drawn through the BF Cosmetics pack's own client
// entity bf:emote_player, whose 73 bones read v.bfe<i>rx.. ; this file writes them every frame. Nothing is sent to the
// server. The wheel and the grid that pick an emote are in Menu.cpp / EmoteMenu.inl.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "client/EmoteCore.h"

class IClientInstance;

namespace bedrock_forge::client {
class Registry;
namespace emotes {

struct Info {
    std::string id, name, section;
    bool        favorite = false;
};

void registerModules(Registry& r);
void install(std::filesystem::path const& modDir, std::filesystem::path const& configDir);
void uninstall();

/// true while the local player is drawn by the emote player (FiguraBridge leaves the renderer alone meanwhile)
bool active();
/// the emote on now, -1 = none
int  playing();
void play(int index);  // from any thread; starts on the next frame
void stop();

std::vector<Info> const&        list();     // fixed once install() ran
std::vector<std::string> const& sections();
void setFavorite(int index, bool on);
bool isFavorite(int index);
/// the emote's live figure at time t, for the wheel (false = not loaded yet)
bool preview(int index, double t, float yawDeg, bool fine, std::vector<Quad>& out);
bool packOn();                              // the BF Cosmetics pack (0.2+) is switched on
void grabSkin(IClientInstance& client);     // the wheel opened: read your skin for the figures
int  wheelKey();                            // Windows key code, 0 = none or the module is off

} // namespace emotes
} // namespace bedrock_forge::client
