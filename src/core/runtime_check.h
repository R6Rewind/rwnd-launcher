#pragma once
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/util.h"

namespace rwnd::runtime_check {

enum class Runtime { DirectX, VisualCpp, Vulkan, VisualCpp2012, VisualCpp2010 };

inline constexpr uint32_t DllNotFound = 0xC0000135u;
inline constexpr const char* DirectXMessage =
    "Windows is missing DirectX files the game needs. Install them, then press Play.";
inline constexpr const char* VisualCppMessage =
    "Windows is missing Visual C++ files the game needs. Install them, then press Play.";
inline constexpr const char* VisualCpp2012Message =
    "Windows is missing Visual C++ 2012 files the game needs. Install the x64 version, then press Play.";
inline constexpr const char* VisualCpp2010Message =
    "Windows is missing Visual C++ 2010 files the game needs. Install the x64 version, then press Play.";
inline constexpr const char* OtherMessage = "Windows is missing a file the game needs.";
inline constexpr const char* VulkanMessage =
    "Windows is missing Vulkan files. Update your graphics driver, or turn off Vulkan.";
inline constexpr const wchar_t* DirectXPage = L"https://www.microsoft.com/download/details.aspx?id=35";
inline constexpr const wchar_t* VisualCppPage = L"https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist";
inline constexpr const wchar_t* VisualCpp2012Page = L"https://www.microsoft.com/download/details.aspx?id=30679";
inline constexpr const wchar_t* VisualCpp2010Page = L"https://www.microsoft.com/download/details.aspx?id=26999";

struct Need {
    const wchar_t* dll;
    Runtime runtime;
};
inline constexpr Need Needs[] = {
    {L"d3dcompiler_43.dll", Runtime::DirectX},
    {L"msvcp140.dll", Runtime::VisualCpp},
    {L"vcruntime140.dll", Runtime::VisualCpp},
};
inline constexpr Need WhiteNoiseNeeds[] = {
    {L"d3dcompiler_43.dll", Runtime::DirectX}, {L"vcruntime140.dll", Runtime::VisualCpp},
    {L"msvcp110.dll", Runtime::VisualCpp2012}, {L"msvcr110.dll", Runtime::VisualCpp2012},
    {L"msvcr100.dll", Runtime::VisualCpp2010},
};
inline constexpr Need VulkanNeeds[] = {
    {L"vulkan-1.dll", Runtime::Vulkan},
    {L"msvcp140.dll", Runtime::VisualCpp},
    {L"vcruntime140.dll", Runtime::VisualCpp},
};

std::vector<fs::path> SearchFolders();
std::optional<Runtime> Missing(const fs::path& gameRoot, std::span<const fs::path> folders,
                               std::span<const Need> needs);
inline std::optional<Runtime> Missing(const fs::path& gameRoot, std::span<const fs::path> folders,
                                      bool vulkan = false) {
    return Missing(gameRoot, folders, vulkan ? std::span<const Need>(VulkanNeeds) : std::span<const Need>(Needs));
}
inline std::optional<Runtime> MissingForWhiteNoise(const fs::path& gameRoot) {
    auto f = SearchFolders();
    return Missing(gameRoot, f, std::span<const Need>(WhiteNoiseNeeds));
}
inline std::optional<Runtime> Missing(const fs::path& gameRoot, bool vulkan = false) {
    auto f = SearchFolders();
    return Missing(gameRoot, f, vulkan);
}
const char* Message(Runtime runtime);
const wchar_t* Page(Runtime runtime);
const char* Name(Runtime runtime);
std::optional<Runtime> Parse(const std::string& name);

}
