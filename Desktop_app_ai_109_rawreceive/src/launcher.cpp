#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

#pragma pack(push, 1)
struct PackageFooter {
    char magic[8];
    std::uint64_t launcherSize;
    std::uint64_t sfxSize;
    std::uint64_t payloadSize;
};
#pragma pack(pop)

constexpr char kMagic[] = "OPBRW001";

std::wstring modulePath() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) return {};
        if (length < buffer.size() - 1) return std::wstring(buffer.data(), length);
        buffer.resize(buffer.size() * 2);
    }
}

bool copyRange(std::ifstream& source, std::ofstream& destination, std::uint64_t offset, std::uint64_t size) {
    source.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!source) return false;
    std::vector<char> buffer(1024 * 1024);
    while (size > 0) {
        const auto chunk = static_cast<std::streamsize>(std::min<std::uint64_t>(size, buffer.size()));
        source.read(buffer.data(), chunk);
        if (source.gcount() != chunk) return false;
        destination.write(buffer.data(), chunk);
        if (!destination) return false;
        size -= static_cast<std::uint64_t>(chunk);
    }
    return true;
}

bool runProcess(const fs::path& executable, const std::wstring& arguments,
                const fs::path& workingDirectory, bool waitForExit, DWORD* exitCode) {
    std::wstring command = L"\"" + executable.wstring() + L"\"" + arguments;
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, workingDirectory.c_str(), &startup, &process)) {
        return false;
    }
    bool success = true;
    if (waitForExit) {
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        if (exitCode) *exitCode = code;
        success = code == 0;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return success;
}

bool copyFileWithRetry(const fs::path& source, const fs::path& destination, bool force) {
    std::error_code directoryError;
    fs::create_directories(destination.parent_path(), directoryError);
    if (directoryError) return false;
    if (!force) {
        std::error_code sourceSizeError;
        std::error_code destinationSizeError;
        const auto sourceSize = fs::file_size(source, sourceSizeError);
        const auto destinationSize = fs::file_size(destination, destinationSizeError);
        if (!sourceSizeError && !destinationSizeError && sourceSize == destinationSize) return true;
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (CopyFileW(source.c_str(), destination.c_str(), FALSE) != 0) return true;
        Sleep(250);
    }
    return false;
}

bool installLauncherCopy(const fs::path& source, const fs::path& destination) {
    std::error_code sameFileError;
    if (fs::equivalent(source, destination, sameFileError) && !sameFileError) return true;
    return copyFileWithRetry(source, destination, true);
}

bool copyDirectoryContents(const fs::path& source, const fs::path& destination,
                           bool strict, bool force) {
    if (!fs::exists(source)) return true;
    std::error_code directoryError;
    fs::create_directories(destination, directoryError);
    if (directoryError) return !strict;
    try {
        for (const auto& entry : fs::recursive_directory_iterator(source)) {
            const fs::path relative = fs::relative(entry.path(), source);
            const fs::path target = destination / relative;
            if (entry.is_directory()) {
                std::error_code createError;
                fs::create_directories(target, createError);
                if (createError && strict) return false;
            } else if (entry.is_regular_file() &&
                       !copyFileWithRetry(entry.path(), target, force) && strict) {
                return false;
            }
        }
    } catch (...) {
        return !strict;
    }
    return true;
}

bool payloadMatches(const fs::path& source, const fs::path& destination) {
    if (!fs::exists(source) || !fs::exists(destination)) return false;
    try {
        for (const auto& entry : fs::recursive_directory_iterator(source)) {
            const fs::path relative = fs::relative(entry.path(), source);
            const fs::path target = destination / relative;
            if (entry.is_directory()) {
                if (!fs::is_directory(target)) return false;
            } else if (entry.is_regular_file()) {
                std::error_code sourceSizeError;
                std::error_code targetSizeError;
                const auto sourceSize = fs::file_size(entry.path(), sourceSizeError);
                const auto targetSize = fs::file_size(target, targetSizeError);
                if (sourceSizeError || targetSizeError || sourceSize != targetSize) return false;
            }
        }
    } catch (...) {
        return false;
    }
    return true;
}

bool createDesktopShortcut(const fs::path& shortcutTarget, const fs::path& workingDirectory,
                           const fs::path& iconPath) {
    PWSTR desktopPath = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &desktopPath))) {
        return false;
    }
    const fs::path shortcutPath = fs::path(desktopPath) / L"OpenIPC Phone Bridge RAW 1.9.0.lnk";
    CoTaskMemFree(desktopPath);

    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;

    IShellLinkW* shellLink = nullptr;
    IPersistFile* persistFile = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&shellLink));
    if (SUCCEEDED(result)) result = shellLink->SetPath(shortcutTarget.c_str());
    if (SUCCEEDED(result)) result = shellLink->SetWorkingDirectory(workingDirectory.c_str());
    if (SUCCEEDED(result)) result = shellLink->SetDescription(L"OpenIPC Phone Bridge RAW Receive 1.9.0");
    if (SUCCEEDED(result)) {
        const fs::path icon = fs::exists(iconPath) ? iconPath : shortcutTarget;
        result = shellLink->SetIconLocation(icon.c_str(), 0);
    }
    if (SUCCEEDED(result)) result = shellLink->QueryInterface(IID_PPV_ARGS(&persistFile));
    if (SUCCEEDED(result)) result = persistFile->Save(shortcutPath.c_str(), TRUE);

    if (persistFile) persistFile->Release();
    if (shellLink) shellLink->Release();
    if (SUCCEEDED(initialized)) CoUninitialize();
    return SUCCEEDED(result);
}

std::wstring packageStamp(std::uint64_t fileSize, const PackageFooter& footer) {
    return std::to_wstring(fileSize) + L":" + std::to_wstring(footer.launcherSize) + L":" +
           std::to_wstring(footer.sfxSize) + L":" + std::to_wstring(footer.payloadSize);
}

bool markerMatches(const fs::path& markerPath, const std::wstring& expected) {
    std::wifstream marker(markerPath);
    std::wstring installed;
    return marker && std::getline(marker, installed) && installed == expected;
}

int fail(const wchar_t* message) {
    wchar_t tempBuffer[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempBuffer);
    if (length > 0 && length < MAX_PATH) {
        std::wofstream log(fs::path(tempBuffer) / L"opb-raw-launcher-error.txt",
                           std::ios::out | std::ios::trunc);
        if (log) log << message;
    }
    MessageBoxW(nullptr, message, L"OpenIPC Phone Bridge RAW Receive", MB_ICONERROR | MB_OK);
    return 1;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const fs::path self = modulePath();
    if (self.empty()) return fail(L"Không xác định được đường dẫn bộ cài AI.");

    std::ifstream source(self, std::ios::binary);
    if (!source) return fail(L"Không mở được bộ cài AI.");
    source.seekg(0, std::ios::end);
    const auto fileSize = static_cast<std::uint64_t>(source.tellg());
    if (fileSize < sizeof(PackageFooter)) return fail(L"Bộ cài AI bị thiếu payload.");
    PackageFooter footer{};
    source.seekg(static_cast<std::streamoff>(fileSize - sizeof(PackageFooter)), std::ios::beg);
    source.read(reinterpret_cast<char*>(&footer), sizeof(footer));
    if (!source || std::memcmp(footer.magic, kMagic, sizeof(kMagic) - 1) != 0 ||
        footer.launcherSize + footer.sfxSize + footer.payloadSize + sizeof(PackageFooter) != fileSize) {
        return fail(L"Bộ cài AI bị hỏng hoặc sai phiên bản.");
    }
    const std::wstring currentPackageStamp = packageStamp(fileSize, footer);

    wchar_t tempBuffer[MAX_PATH]{};
    const DWORD tempLength = GetTempPathW(MAX_PATH, tempBuffer);
    if (tempLength == 0 || tempLength >= MAX_PATH) return fail(L"Không tạo được thư mục tạm.");
    const fs::path tempRoot = fs::path(tempBuffer) / (L"opb-raw-" + std::to_wstring(GetCurrentProcessId()));
    const fs::path extractor = tempRoot / L"extractor.exe";
    const fs::path extracted = tempRoot / L"payload";
    try {
        fs::create_directories(extracted);
        std::ofstream helper(extractor, std::ios::binary);
        if (!helper || !copyRange(source, helper, footer.launcherSize, footer.sfxSize + footer.payloadSize)) {
            return fail(L"Không tạo được bộ giải nén tạm.");
        }
        helper.close();
        DWORD extractorExit = 1;
        const std::wstring extractArgs = L" -y -o\"" + extracted.wstring() + L"\"";
        if (!runProcess(extractor, extractArgs, tempRoot, true, &extractorExit) || extractorExit != 0) {
            return fail(L"Không giải nén được bộ cài AI.");
        }

        wchar_t localAppData[MAX_PATH]{};
        const DWORD localLength = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
        if (localLength == 0 || localLength >= MAX_PATH) return fail(L"Không xác định được LOCALAPPDATA.");
        const fs::path installRoot = fs::path(localAppData) / L"OpenIPCPhoneBridge";
        const fs::path target = installRoot / L"raw-v1.9.0";
        const fs::path application = target / L"OpenIPCPhoneBridge.exe";
        const fs::path installedLauncher = target / L"OPB-win-1.9.0AIO-rawreceive.exe";
        const fs::path extractedApplication = extracted / L"OpenIPCPhoneBridge.exe";
        const fs::path icon = target / L"hihihihi.jpg_77001275.ico";
        const fs::path completeMarker = target / L".opb-raw-v1.9.0.complete";

        std::error_code payloadSizeError;
        const auto payloadApplicationSize = fs::file_size(extractedApplication, payloadSizeError);
        std::error_code installedSizeError;
        const auto installedApplicationSize = fs::file_size(application, installedSizeError);
        const bool installedPayloadMatches = !payloadSizeError && !installedSizeError &&
                                              payloadApplicationSize == installedApplicationSize;
        const bool markerIsCurrent = fs::exists(completeMarker) &&
                                     markerMatches(completeMarker, currentPackageStamp);

        // A second click on the 1.9.0 installer opens the installed app and
        // leaves the existing runtime/cache untouched.
        if (fs::exists(application) && fs::exists(completeMarker) &&
            markerIsCurrent && installedPayloadMatches &&
            payloadMatches(extracted, target)) {
            if (!installLauncherCopy(self, installedLauncher)) {
                return fail(L"Could not update the installed AIO bootstrap.");
            }
            createDesktopShortcut(installedLauncher, target, icon);
            if (!runProcess(application, L"", target, false, nullptr)) {
                return fail(L"Could not start OpenIPC Phone Bridge RAW Receive 1.9.0.");
            }
            std::error_code cleanupError;
            fs::remove_all(tempRoot, cleanupError);
            return 0;
        }

        // Migrate the previous AIO runtime before overlaying the new payload.
        // This preserves user-side caches and files unknown to the installer.
        const fs::path legacyTarget = installRoot / L"raw-v1.8.0";
        if (!fs::exists(target) && fs::exists(legacyTarget)) {
            copyDirectoryContents(legacyTarget, target, false, true);
        } else {
            fs::create_directories(target);
        }
        if (!copyDirectoryContents(extracted, target, true, !markerIsCurrent)) {
            return fail(L"The AI payload could not be synchronized. Close the app and run the AIO installer again.");
        }
        if (!payloadMatches(extracted, target)) {
            return fail(L"The AI payload is incomplete after synchronization. Run the AIO installer again.");
        }

        std::error_code finalSizeError;
        const auto finalApplicationSize = fs::file_size(application, finalSizeError);
        if (finalSizeError || finalApplicationSize != payloadApplicationSize) {
            return fail(L"The AI executable could not be updated completely. Close the app and run the AIO installer again.");
        }
        if (!installLauncherCopy(self, installedLauncher)) {
            return fail(L"Could not save the AIO bootstrap for the desktop shortcut.");
        }
        {
            std::wofstream complete(completeMarker, std::ios::out | std::ios::trunc);
            if (!complete) return fail(L"Could not write the AI installation marker.");
            complete << currentPackageStamp;
        }
        createDesktopShortcut(installedLauncher, target, icon);
        if (!runProcess(application, L"", target, false, nullptr)) {
            return fail(L"Không khởi động được OpenIPC Phone Bridge AI.");
        }
        std::error_code cleanupError;
        fs::remove_all(tempRoot, cleanupError);
        return 0;
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(tempRoot, ignored);
        return fail(L"Có lỗi khi cài bản AI vào LOCALAPPDATA.");
    }
}
