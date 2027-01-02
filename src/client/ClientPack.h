#pragma once
// Bedrock Forge client - the client's own resource files (models, animations, entities its features need), brought along in
// mods/BedrockForgeCore/resource_packs (repo: resources/resource_packs). LeviLamina puts a mod's packs into the game by
// itself: nothing to install or switch on, in every world and on every server, under the packs the player picked.
#include <filesystem>

namespace bedrock_forge::client::clientpack {
void install(std::filesystem::path const& modDir);
void uninstall();
bool loaded(); // the files are in the game
} // namespace bedrock_forge::client::clientpack
