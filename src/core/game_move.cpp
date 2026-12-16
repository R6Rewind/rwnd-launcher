#include "core/game_move.h"

#include <windows.h>

#include <algorithm>

#include "core/first_run.h"
#include "core/instance_folders.h"

namespace rwnd::game_move {

namespace {

bool IsRoot(const fs::path& path) {
    return IEquals(TrimEndSeparator(path.wstring()), TrimEndSeparator(PathRoot(path).wstring()));
}

bool LinkOnTheWay(const fs::path& path) {
    for (fs::path current = path;; current = current.parent_path()) {
        try {
            if (PathExists(current) && IsReparsePoint(current)) return true;
        } catch (const Error&) {
            return true;
        }
        if (current == current.parent_path()) return false;
    }
}

struct CopyState {
    const CancelToken* cancel;
    const std::function<void(uint64_t)>* onBytes;
};

DWORD CALLBACK CopyProgress(LARGE_INTEGER, LARGE_INTEGER transferred, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD,
                            HANDLE, HANDLE, LPVOID data) {
    auto* state = static_cast<CopyState*>(data);
    if (state->cancel->IsCanceled()) return PROGRESS_CANCEL;
    (*state->onBytes)(static_cast<uint64_t>(transferred.QuadPart));
    return PROGRESS_CONTINUE;
}

void CopyOne(const fs::path& from, const fs::path& to, const std::wstring& relative, uint64_t size,
             const CancelToken& cancel, const std::function<void(uint64_t)>& onBytes) {
    CopyState state{&cancel, &onBytes};
    BOOL stop = FALSE;
    const DWORD flags = COPY_FILE_FAIL_IF_EXISTS | (size >= (256ull << 20) ? COPY_FILE_NO_BUFFERING : 0);
    if (CopyFileExW(LongPath(from).c_str(), LongPath(to).c_str(), CopyProgress, &state, &stop, flags)) return;
    const DWORD error = GetLastError();
    cancel.ThrowIfCanceled();
    if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL)
        Throw(ErrorKind::IO, "The drive is full.", static_cast<int>(error));
    Throw(ErrorKind::IO, "Couldn't copy " + Narrow(relative) + " (Windows code " + std::to_string(error) + ").",
          static_cast<int>(error));
}

}

std::string GbText(uint64_t bytes) {
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024 * 1024);
    char buffer[32];
    if (gb >= 10)
        snprintf(buffer, sizeof buffer, "%.0f GB", gb);
    else
        snprintf(buffer, sizeof buffer, "%.1f GB", gb);
    return buffer;
}

fs::path ResolveTarget(const season_game::Target& target, const std::wstring& chosen) {
    std::wstring trimmed = TrimW(chosen);
    if (trimmed.empty()) Throw(ErrorKind::Argument, EmptyText);
    fs::path full = FullPath(trimmed);
    if (FileExists(full)) Throw(ErrorKind::IO, FileText);
    const bool usable = !IsRoot(full) && (!DirExists(full) || IsDirectoryEmpty(full));
    return usable ? full : full / target.folderName;
}

std::string SpaceProblem(const fs::path& to, uint64_t needed, std::optional<uint64_t> free) {
    if (!free || needed <= *free) return "";
    std::string drive = Narrow(TrimEndSeparator(InstanceFolders::VolumeOf(to).wstring()));
    return "Not enough space on " + drive + ". The game needs " + GbText(needed) + " and " + GbText(*free) +
           " is free.";
}

Plan Check(const season_game::Target& target, const fs::path& from, const std::wstring& chosen,
           const uninstall_pick::Guard& guard, const std::vector<fs::path>& avoid) {
    Plan plan;
    if (target.files.empty()) {
        plan.problem = NoListText;
        return plan;
    }
    try {
        if (!from.empty()) plan.from = FullPath(from);
    } catch (const Error&) {
    }
    if (plan.from.empty() || !DirExists(plan.from)) {
        plan.problem = NotInstalledText;
        return plan;
    }
    if (TrimW(chosen).empty()) {
        plan.problem = EmptyText;
        return plan;
    }
    try {
        if (IEquals(TrimEndSeparator(FullPath(TrimW(chosen)).wstring()), TrimEndSeparator(plan.from.wstring()))) {
            plan.problem = SameText;
            return plan;
        }
        plan.to = ResolveTarget(target, chosen);
    } catch (const Error& e) {
        plan.problem = e.kind == ErrorKind::IO ? FileText : "Check the folder path and try again.";
        return plan;
    }
    plan.sameDrive = InstanceFolders::SameVolume(plan.from, plan.to);
    plan.free = InstanceFolders::FreeBytes(plan.to);
    const std::wstring f = TrimEndSeparator(plan.from.wstring()), t = TrimEndSeparator(plan.to.wstring());
    if (IEquals(f, t)) {
        plan.problem = SameText;
        return plan;
    }
    if (InstanceFolders::Within(t, f) || InstanceFolders::Within(f, t)) {
        plan.problem = InsideText;
        return plan;
    }
    if (LinkOnTheWay(plan.from)) {
        plan.problem = SourceText;
        return plan;
    }
    const std::string refusal = uninstall_pick::Refusal(plan.to, guard);
    if ((!refusal.empty() && refusal != uninstall_pick::SteamText) || LinkOnTheWay(plan.to)) {
        plan.problem = RefusedText;
        return plan;
    }
    for (auto& folder : avoid)
        if (!folder.empty() && (InstanceFolders::Within(t, FullPath(folder).wstring()) ||
                                InstanceFolders::Within(FullPath(folder).wstring(), t))) {
            plan.problem = RefusedText;
            return plan;
        }
    if (DirExists(plan.to) && !IsDirectoryEmpty(plan.to)) {
        plan.problem = NotEmptyText;
        return plan;
    }
    if (std::string drive = InstanceFolders::DriveProblem(plan.to); !drive.empty()) {
        plan.problem = drive;
        return plan;
    }
    for (auto& file : season_game::UninstallFiles(target, plan.from).files) {
        uint64_t size = 0;
        try {
            size = FileLength(file);
        } catch (const Error&) {
            continue;
        }
        plan.files.push_back({file.lexically_relative(plan.from), size});
        plan.bytes += size;
    }
    if (plan.files.empty()) {
        plan.problem = NotInstalledText;
        return plan;
    }
    if (!plan.sameDrive) plan.problem = SpaceProblem(plan.to, plan.bytes, plan.free);
    return plan;
}

void Move(const Plan& plan, const ProgressFn& progress, const VerifyFn& verify, const CancelToken& cancel) {
    if (!plan.problem.empty()) Throw(ErrorKind::InvalidOperation, plan.problem);
    Require(!plan.from.empty() && !plan.to.empty() && !plan.files.empty(), "Nothing to move.");
    fs::path created;
    for (fs::path p = plan.to.parent_path(); !p.empty() && !DirExists(p) && p != p.parent_path(); p = p.parent_path())
        created = p;
    const fs::path staging =
        plan.to.parent_path() / (plan.to.filename().wstring() + L".rwnd-moving-" + Widen(Guid::New().N().substr(0, 8)));
    std::vector<fs::path> moved;
    auto undo = [&] {
        if (plan.sameDrive) {
            for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
                fs::path back = plan.from / *it;
                try {
                    CreateDirectories(back.parent_path());
                } catch (...) {
                }
                MoveFileExW(LongPath(staging / *it).c_str(), LongPath(back).c_str(), 0);
            }
            for (auto& folder : first_run::WholeFolder(staging).folders) RemoveDirectoryW(LongPath(folder).c_str());
        } else {
            first_run::Uninstall(first_run::WholeFolder(staging));
        }
        if (!created.empty())
            for (fs::path p = plan.to.parent_path(); InstanceFolders::Within(p.wstring(), created.wstring());
                 p = p.parent_path())
                if (!RemoveDirectoryW(LongPath(p).c_str()) || p == created) break;
    };
    const std::string stage = plan.sameDrive ? "Moving files" : "Copying files";
    const uint64_t total = std::max<uint64_t>(plan.bytes, 1);
    uint64_t done = 0, shownAt = 0;
    auto report = [&](uint64_t bytes, const std::wstring& relative, bool force) {
        const uint64_t now = GetTickCount64();
        if (!force && now - shownAt < 200) return;
        shownAt = now;
        if (progress)
            progress(stage, std::min(1.0, static_cast<double>(bytes) / static_cast<double>(total)),
                     plan.sameDrive ? Narrow(relative) : GbText(bytes) + " of " + GbText(plan.bytes));
    };
    try {
        CreateDirectories(staging);
        for (auto& item : plan.files) {
            cancel.ThrowIfCanceled();
            const fs::path source = plan.from / item.relative, destination = staging / item.relative;
            CreateDirectories(destination.parent_path());
            report(done, item.relative.wstring(), true);
            if (plan.sameDrive) {
                if (!MoveFileExW(LongPath(source).c_str(), LongPath(destination).c_str(), 0)) {
                    const DWORD error = GetLastError();
                    Throw(ErrorKind::IO,
                          "Couldn't move " + Narrow(item.relative.wstring()) + " (Windows code " +
                              std::to_string(error) + ").",
                          static_cast<int>(error));
                }
                moved.push_back(item.relative);
            } else {
                std::function<void(uint64_t)> onBytes = [&](uint64_t bytes) {
                    report(done + bytes, item.relative.wstring(), false);
                };
                CopyOne(source, destination, item.relative.wstring(), item.size, cancel, onBytes);
                if (FileLength(destination) != item.size)
                    Throw(ErrorKind::IO,
                          "The copy of " + Narrow(item.relative.wstring()) + " has the wrong size. Try again.");
            }
            done += item.size;
        }
        report(done, L"", true);
        cancel.ThrowIfCanceled();
        if (progress) progress("Checking the game", std::nullopt, "");
        if (verify) {
            std::string bad = verify(staging);
            if (!bad.empty())
                Throw(ErrorKind::InvalidData,
                      "The moved game didn't pass the check: " + bad + " The game stays where it was.");
        }
        cancel.ThrowIfCanceled();
        if (DirExists(plan.to)) RemoveDirectoryW(LongPath(plan.to).c_str());
        MoveNoReplace(staging, plan.to);
    } catch (...) {
        try {
            undo();
        } catch (...) {
        }
        throw;
    }
}

int RemoveOld(const season_game::Target& target, const fs::path& from) {
    auto plan = season_game::UninstallFiles(target, from);
    first_run::Uninstall(plan);
    int left = 0;
    for (auto& file : plan.files)
        if (FileExists(file)) left++;
    return left;
}

}
