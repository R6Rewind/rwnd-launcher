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

std::optional<Runtime> Missing(const fs::path& gameRoot, std::span<const fs::path> folders,
                               std::span<const Need> needs) {
    for (const auto& need : needs) {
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
    if (runtime == Runtime::VisualCpp2012) return VisualCpp2012Message;
    if (runtime == Runtime::VisualCpp2010) return VisualCpp2010Message;
    return runtime == Runtime::DirectX ? DirectXMessage : runtime == Runtime::Vulkan ? VulkanMessage : VisualCppMessage;
}
const wchar_t* Page(Runtime runtime) {
    if (runtime == Runtime::VisualCpp2012) return VisualCpp2012Page;
    if (runtime == Runtime::VisualCpp2010) return VisualCpp2010Page;
    return runtime == Runtime::DirectX ? DirectXPage : runtime == Runtime::Vulkan ? nullptr : VisualCppPage;
}
const char* Name(Runtime runtime) {
    if (runtime == Runtime::VisualCpp2012) return "vcredist2012";
    if (runtime == Runtime::VisualCpp2010) return "vcredist2010";
    return runtime == Runtime::DirectX ? "directx" : runtime == Runtime::Vulkan ? "vulkan" : "vcredist";
}
std::optional<Runtime> Parse(const std::string& name) {
    if (name == "directx") return Runtime::DirectX;
    if (name == "vcredist") return Runtime::VisualCpp;
    if (name == "vcredist2012") return Runtime::VisualCpp2012;
    if (name == "vcredist2010") return Runtime::VisualCpp2010;
    return std::nullopt;
}

}
