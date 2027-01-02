#pragma once
// Bedrock Forge client - the client's own resource files (models, animations, entities its features need), brought along in
// mods/BedrockForgeCore/resources/packs and put into the game by the client itself: nothing to install or switch on, it
// is there in every world and on every server, and no pack list shows it.
#include <filesystem>

namespace bedrock_forge::client::clientpack {
void install(std::filesystem::path const& modDir); // in Core::load: before the game looks for its packs
void uninstall();
bool loaded(); // the files are in the stack the game draws with
} // namespace bedrock_forge::client::clientpack
