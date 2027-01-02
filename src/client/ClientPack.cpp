// Bedrock Forge client - the client's own resource files (see ClientPack.h). Original code for Bedrock Forge.
//   1. the game sets up the folders it looks for packs in: ours is added as one more
//   2. every time it stacks the active packs, ours goes on the finished stack (not on the list you edit in Settings)
#include "client/ClientPack.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <string>

#include "ll/api/memory/Hook.h"

#include "mc/client/game/MinecraftGame.h"
#include "mc/deps/core/file/Path.h"
#include "mc/deps/core/resource/PackIdVersion.h"
#include "mc/deps/core/resource/PackOrigin.h"
#include "mc/deps/core/resource/PackType.h"
#include "mc/deps/core/sem_ver/SemVersion.h"
#include "mc/platform/UUID.h"
#include "mc/deps/core/utility/NonOwnerPointer.h"
#include "mc/resources/CompositePackSource.h"
#include "mc/resources/DirectoryPackSource.h"
#include "mc/resources/IResourcePackRepository.h"
#include "mc/resources/PackInstance.h"
#include "mc/resources/PackSourceFactory.h"
#include "mc/resources/RepositorySources.h"
#include "mc/resources/ResourcePack.h"
#include "mc/resources/ResourcePackManager.h"
#include "mc/resources/ResourcePackRepository.h"
#include "mc/resources/ResourcePackStack.h"

#include "core/HookSafe.h"

namespace bedrock_forge::client::clientpack {
namespace {
constexpr char const* kName = "Bedrock Forge Client";
constexpr char const* kUuid = "b2f0c9d4-51e7-4c0a-9f6e-7d3a1c8e5b21"; // tools/Emotes/build_pack.py

std::filesystem::path                gDir, gLog;
std::atomic<ResourcePackRepository*> gRepo{nullptr};
std::atomic<bool>                    gLoaded{false};

void note(std::string const& s) {
    static std::mutex m;
    static bool       first = true;
    std::lock_guard   l(m);
    std::ofstream(gLog, first ? std::ios::trunc : std::ios::app) << s << "\n";
    first = false;
}
template <class T> decltype(auto) unwrap(T& v) {
    if constexpr (requires { v.get(); }) return (v.get());
    else return (v);
}
bool isOurs(PackInstance const& p) {
    ResourcePack const& rp = *p.mPack;
    return std::string(unwrap(rp.mImpl->mNameWithVersionForTelemetry)).rfind(kName, 0) == 0;
}
/// our pack as the game read it, null until it did
std::shared_ptr<ResourcePack> ours() {
    auto* repo = gRepo.load();
    if (!repo) return {};
    ::PackIdVersion id(::PackIdVersion::EMPTY());
    unwrap(id.mId) = mce::UUID::fromString(kUuid);
    unwrap(id.mPackType) = ::PackType::Resources;
    ::SemVersion::fromString("1.0.0", unwrap(id.mVersion), ::SemVersion::ParseOption::NoWildcards); // VERSION in build_pack.py
    return repo->$getResourcePackForPackId(id);
}
} // namespace

LL_TYPE_INSTANCE_HOOK(BfPackSourcesHook, ll::memory::HookPriority::Normal, RepositorySources, &RepositorySources::initializePackSource, void,
                      ::PackSourceFactory& factory) {
    origin(factory);
    try {
        auto& src = factory.createDirectoryPackSource(::Core::Path(gDir.string()), ::PackType::Resources, ::PackOrigin::Dev, false);
        mPackSource->mPackSources->push_back(&src);
        note("folder added: " + gDir.string());
    } catch (...) { note("could not add the folder"); }
}

LL_TYPE_INSTANCE_HOOK(BfPackRepoHook, ll::memory::HookPriority::Normal, ResourcePackRepository, &ResourcePackRepository::$getVanillaPack, std::shared_ptr<::ResourcePack>) {
    gRepo = this;
    return origin();
}

LL_TYPE_INSTANCE_HOOK(BfPackRepo2Hook, ll::memory::HookPriority::Normal, ResourcePackRepository, &ResourcePackRepository::$getResourcePacksByPackId, void,
                      std::vector<::PackInstanceId> const& ids, std::vector<::PackInstance>& result) {
    gRepo = this;
    origin(ids, result);
}

namespace {
/// puts our pack on a finished stack (once)
void stackUp(ResourcePackStack& full, char const* where) {
    try {
        auto& stack = unwrap(full.mStack);
        if (std::any_of(stack.begin(), stack.end(), isOurs)) { gLoaded = true; return; }
        auto p = ours();
        if (!p) { note(std::format("{}: stack of {}, our files are not read yet (repository {})", where, stack.size(), gRepo.load() ? "known" : "unknown")); return; }
        ::Bedrock::NonOwnerPointer<::IResourcePackRepository const> repo(static_cast<::IResourcePackRepository const&>(*gRepo.load()));
        full.add(::PackInstance(gsl::not_null<std::shared_ptr<::ResourcePack>>(p), -1, false, nullptr), ::Bedrock::NotNullNonOwnerPtr<::IResourcePackRepository const>(repo), false);
        gLoaded = true;
        note(std::format("{}: in the game (stack of {})", where, stack.size()));
    } catch (...) { note("could not add the pack to the stack"); }
}
} // namespace

// the game has two ways to build the finished stack (one is inlined into its callers on 26.51): both are covered
LL_TYPE_INSTANCE_HOOK(BfPackStackHook, ll::memory::HookPriority::Normal, ResourcePackManager, &ResourcePackManager::_composeFullStack, void) {
    origin();
    if (auto* full = mFullStack.get()) stackUp(*full, "compose");
}
LL_TYPE_INSTANCE_HOOK(BfPackStack2Hook, ll::memory::HookPriority::Normal, ResourcePackManager, &ResourcePackManager::composeFullStack, int,
                      ::ResourcePackStack& output, ::ResourcePackStack const& global, ::ResourcePackStack const& level) {
    int const r = origin(output, global, level);
    stackUp(output, "compose 2");
    return r;
}
// ...and right before the game reads what the packs hold
LL_TYPE_INSTANCE_HOOK(BfPackStack3Hook, ll::memory::HookPriority::High, MinecraftGame, &MinecraftGame::$onActiveResourcePacksChanged, void, ::ResourcePackManager& mgr) {
    if (auto* full = mgr.mFullStack.get()) stackUp(*full, "packs changed");
    origin(mgr);
}

bool loaded() { return gLoaded; }

void install(std::filesystem::path const& modDir) {
    std::error_code ec;
    gDir = std::filesystem::weakly_canonical(std::filesystem::absolute(modDir / "resources" / "packs", ec), ec); // the game gives a relative mod folder
    gLog = modDir / "logs" / "clientpack.txt";
    if (!std::filesystem::exists(gDir / "BedrockForge" / "manifest.json", ec)) { note("missing: " + (gDir / "BedrockForge").string()); return; }
    ::bf::HookHold hold;
    BfPackSourcesHook::hook();
    BfPackRepoHook::hook();
    BfPackRepo2Hook::hook();
    BfPackStackHook::hook();
    BfPackStack2Hook::hook();
    BfPackStack3Hook::hook();
}
void uninstall() {
    ::bf::HookHold hold;
    BfPackSourcesHook::unhook();
    BfPackRepoHook::unhook();
    BfPackRepo2Hook::unhook();
    BfPackStackHook::unhook();
    BfPackStack2Hook::unhook();
    BfPackStack3Hook::unhook();
}
} // namespace bedrock_forge::client::clientpack
