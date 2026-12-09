#include "core/runtime_check.h"

#include <windows.h>

namespace rwnd::runtime_check {

std::vector<fs::path> SearchFolders() {
    std::vector<fs::path> folders;
    wchar_t buffer[MAX_PATH]{};
    if (UINT n = GetSystemDirectoryW(buffer, MAX_PATH); n > 0 && n < MAX_PATH) folders.emplace_back(buffer);
    if (UINT n = GetWindowsDirectoryW(buffer, MAX_PATH); n > 0 && n < MAX_PATH) folders.emplace_back(buffer);
    DWORD size = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (size > 0) {
        std::wstring path(size, L'\0');
        DWORD got = GetEnvironmentVariableW(L"PATH", path.data(), size);
        path.resize(got < size ? got : 0);
        size_t at = 0;
        while (at <= path.size()) {
            size_t end = path.find(L';', at);
            if (end == std::wstring::npos) end = path.size();
            std::wstring item = path.substr(at, end - at);
            if (!item.empty() && item.front() == L'"' && item.back() == L'"' && item.size() >= 2)
                item = item.substr(1, item.size() - 2);
            if (!item.empty()) folders.emplace_back(item);
            at = end + 1;
        }
    }
    return folders;
}

std::optional<Runtime> Missing(const fs::path& gameRoot, std::span<const fs::path> folders, bool vulkan) {
    for (const auto& need : vulkan ? std::span<const Need>(VulkanNeeds) : std::span<const Need>(Needs)) {
        bool found = false;
        try {
            found = FileExists(gameRoot / need.dll);
            for (size_t i = 0; !found && i < folders.size(); i++) found = FileExists(folders[i] / need.dll);
        } catch (...) {
            found = true;
        }
        if (!found) return need.runtime;
    }
    return std::nullopt;
}

const char* Message(Runtime runtime) {
    return runtime == Runtime::DirectX ? DirectXMessage : runtime == Runtime::Vulkan ? VulkanMessage : VisualCppMessage;
}
const wchar_t* Page(Runtime runtime) {
    return runtime == Runtime::DirectX ? DirectXPage : runtime == Runtime::Vulkan ? nullptr : VisualCppPage;
}
const char* Name(Runtime runtime) {
    return runtime == Runtime::DirectX ? "directx" : runtime == Runtime::Vulkan ? "vulkan" : "vcredist";
}
std::optional<Runtime> Parse(const std::string& name) {
    if (name == "directx") return Runtime::DirectX;
    if (name == "vcredist") return Runtime::VisualCpp;
    return std::nullopt;
}

}
