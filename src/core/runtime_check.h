#pragma once
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/util.h"

namespace rwnd::runtime_check {

enum class Runtime { DirectX, VisualCpp, Vulkan };

inline constexpr uint32_t DllNotFound = 0xC0000135u;
inline constexpr const char* DirectXMessage =
    "Windows is missing DirectX files the game needs. Install them, then press Play.";
inline constexpr const char* VisualCppMessage =
    "Windows is missing Visual C++ files the game needs. Install them, then press Play.";
inline constexpr const char* OtherMessage = "Windows is missing a file the game needs.";
inline constexpr const char* VulkanMessage =
    "Windows is missing Vulkan files. Update your graphics driver, or turn off Vulkan.";
inline constexpr const wchar_t* DirectXPage = L"https://www.microsoft.com/download/details.aspx?id=35";
inline constexpr const wchar_t* VisualCppPage = L"https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist";

struct Need {
    const wchar_t* dll;
    Runtime runtime;
};
inline constexpr Need Needs[] = {
    {L"d3dcompiler_43.dll", Runtime::DirectX},
    {L"msvcp140.dll", Runtime::VisualCpp},
    {L"vcruntime140.dll", Runtime::VisualCpp},
};
inline constexpr Need VulkanNeeds[] = {
    {L"vulkan-1.dll", Runtime::Vulkan},
    {L"msvcp140.dll", Runtime::VisualCpp},
    {L"vcruntime140.dll", Runtime::VisualCpp},
};

std::vector<fs::path> SearchFolders();
std::optional<Runtime> Missing(const fs::path& gameRoot, std::span<const fs::path> folders, bool vulkan = false);
inline std::optional<Runtime> Missing(const fs::path& gameRoot, bool vulkan = false) {
    auto f = SearchFolders();
    return Missing(gameRoot, f, vulkan);
}
const char* Message(Runtime runtime);
const wchar_t* Page(Runtime runtime);
const char* Name(Runtime runtime);
std::optional<Runtime> Parse(const std::string& name);

}
