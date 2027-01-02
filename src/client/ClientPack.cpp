// Bedrock Forge client - the client's own resource files (see ClientPack.h). Original code for Bedrock Forge.
// LeviLamina reads the packs in a mod's own resource_packs folder and puts them under the packs you picked; this file only
// checks that it happened, so a feature that needs them can say so instead of showing nothing.
#include "client/ClientPack.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <string>

#include "ll/api/memory/Hook.h"

#include "mc/client/module/GameModuleClient.h"
#include "mc/module/VanillaGameModuleClient.h"
#include "mc/resources/IResourcePackRepository.h"
#include "mc/resources/PackInstance.h"
#include "mc/resources/ResourcePack.h"
#include "mc/resources/ResourcePackStack.h"

#include "core/HookSafe.h"

namespace bedrock_forge::client::clientpack {
namespace {
constexpr char const* kName = "Bedrock Forge Client"; // tools/Emotes/build_pack.py

std::filesystem::path gLog;
std::atomic<bool>     gLoaded{false};

template <class T> decltype(auto) unwrap(T& v) {
    if constexpr (requires { v.get(); }) return (v.get());
    else return (v);
}
bool isOurs(PackInstance const& p) {
    ResourcePack const& rp = *p.mPack;
    return std::string(unwrap(rp.mImpl->mNameWithVersionForTelemetry)).rfind(kName, 0) == 0;
}
} // namespace

LL_TYPE_INSTANCE_HOOK(BfBaseStackHook, ll::memory::HookPriority::Lowest, VanillaGameModuleClient, &VanillaGameModuleClient::$initializeResourceStack, void,
                      ::Experiments const* experiments, ::Bedrock::NotNullNonOwnerPtr<::IResourcePackRepository> const& repo, ::ResourcePackStack& stack,
                      ::BaseGameVersion const& version, ::GameModuleClient::ResourceLoadingPhase phase, bool editorPacks) {
    origin(experiments, repo, stack, version, phase, editorPacks);
    try {
        auto&      packs = unwrap(stack.mStack);
        bool const here  = std::any_of(packs.begin(), packs.end(), isOurs);
        if (here) gLoaded = true;
        std::ofstream(gLog, std::ios::app) << std::format("base stack of {}: {}\n", packs.size(), here ? "in the game" : "our files are not in it");
    } catch (...) {}
}

bool loaded() { return gLoaded; }

void install(std::filesystem::path const& modDir) {
    std::error_code ec;
    gLog = modDir / "logs" / "clientpack.txt";
    std::ofstream(gLog, std::ios::trunc) << (std::filesystem::exists(modDir / "resource_packs" / "BedrockForge" / "manifest.json", ec) ? "files found\n" : "files missing: resource_packs/BedrockForge\n");
    ::bf::HookHold hold;
    BfBaseStackHook::hook();
}
void uninstall() {
    ::bf::HookHold hold;
    BfBaseStackHook::unhook();
}
} // namespace bedrock_forge::client::clientpack
