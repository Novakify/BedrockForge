#pragma once
// Developer mode: config/dev.txt exists in the mod's folder (looked at once, at the first call).
// Only then do the file-polled test hooks run (config/test.txt, command.txt, bench.txt: one-line commands that swing,
// toggle modules, reload shaders or send a chat command - made for testing the client without hands on the PC).
// A release install has no dev.txt, so none of them can be triggered there.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>
#include "ll/api/mod/NativeMod.h"

namespace bf::dev {
inline bool on() {
    static bool const yes = [] {
        std::error_code ec;
        return std::filesystem::exists(ll::mod::NativeMod::current()->getModDir() / "config" / "dev.txt", ec);
    }();
    return yes;
}
// The diagnostics logs (logs/*.txt) are appended to for as long as the mod is installed: 130 MB was found on one PC
// after two months. Once at start-up every log over `maxBytes` keeps its newest `keepBytes` (from a line start).
inline void trimLogs(std::filesystem::path const& logs, std::uintmax_t maxBytes = 3u << 20, std::uintmax_t keepBytes = 512u << 10) {
    std::error_code ec;
    if (!std::filesystem::is_directory(logs, ec)) return;
    for (auto it = std::filesystem::recursive_directory_iterator(logs, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 2) { it.disable_recursion_pending(); continue; }
        auto const& p = it->path();
        if (!it->is_regular_file(ec) || p.extension() != ".txt") continue;
        auto const size = it->file_size(ec);
        if (ec || size <= maxBytes) continue;
        std::vector<char> tail(static_cast<size_t>(keepBytes));
        {
            std::ifstream in(p, std::ios::binary);
            in.seekg(static_cast<std::streamoff>(size - keepBytes));
            in.read(tail.data(), static_cast<std::streamsize>(tail.size()));
            tail.resize(static_cast<size_t>(in.gcount()));
        }
        size_t from = 0;
        while (from < tail.size() && tail[from] != '\n') ++from;      // start at a whole line
        from = from < tail.size() ? from + 1 : 0;
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out << "---- older lines removed (the log had grown to " << size / (1u << 20) << " MB)\n";
        out.write(tail.data() + from, static_cast<std::streamsize>(tail.size() - from));
    }
}
} // namespace bf::dev
