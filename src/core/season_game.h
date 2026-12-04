#pragma once
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/first_run.h"
#include "core/game.h"
#include "core/steam_download.h"
#include "core/util.h"

namespace rwnd::season_game {

struct Target {
    const char* id;
    const char* name;
    const wchar_t* folderName;
    uint32_t app;
    std::vector<std::pair<uint32_t, uint64_t>> depots;
    int64_t steamBytes;
    const char* exeSha256;
    std::span<const game_files::Entry> files;
};

const Target* Find(const std::string& id);
const Target& ShadowLegacy();

bool LeftOut(std::wstring_view relativePath, first_run::Size size);
int64_t Bytes(const Target& target, first_run::Size size);
std::string FileList(first_run::Size size);
SteamJob Job(const Target& target, const std::optional<fs::path>& fileList);

fs::path DefaultFolder(const Target& target);
fs::path ResolveDownloadTarget(const Target& target, const std::wstring& chosen);

BuildCheck Check(const Target& target, const std::wstring& folder, const CancelToken& cancel = CancelToken::None());

std::vector<game_files::Problem> Verify(const Target& target, const fs::path& root, first_run::Size size,
                                        const game_files::ProgressFn& progress, const CancelToken& cancel);
std::vector<game_files::Entry> Missing(const Target& target, const fs::path& root, first_run::Size size);
std::string MissingFileList(std::span<const game_files::Entry> missing);
std::vector<fs::path> SwitchDownFiles(const Target& target, const fs::path& root, first_run::Size size);
first_run::UninstallPlan UninstallFiles(const Target& target, const fs::path& root);

}
