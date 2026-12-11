#include <windows.h>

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

constexpr char kMagic[] = "OPBAI001";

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

int fail(const wchar_t* message) {
    wchar_t tempBuffer[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempBuffer);
    if (length > 0 && length < MAX_PATH) {
        std::wofstream log(fs::path(tempBuffer) / L"opb-ai-launcher-error.txt",
                           std::ios::out | std::ios::trunc);
        if (log) log << message;
    }
    MessageBoxW(nullptr, message, L"OpenIPC Phone Bridge AI", MB_ICONERROR | MB_OK);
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

    wchar_t tempBuffer[MAX_PATH]{};
    const DWORD tempLength = GetTempPathW(MAX_PATH, tempBuffer);
    if (tempLength == 0 || tempLength >= MAX_PATH) return fail(L"Không tạo được thư mục tạm.");
    const fs::path tempRoot = fs::path(tempBuffer) / (L"opb-ai-" + std::to_wstring(GetCurrentProcessId()));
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
        const fs::path target = fs::path(localAppData) / L"OpenIPCPhoneBridge" / L"ai-v1.0.8";
        fs::create_directories(target);
        for (const auto& entry : fs::directory_iterator(extracted)) {
            fs::copy(entry.path(), target / entry.path().filename(),
                     fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        }

        const fs::path application = target / L"OpenIPCPhoneBridge.exe";
        if (!fs::exists(application)) return fail(L"Bản AI giải nén thiếu OpenIPCPhoneBridge.exe.");
        if (!runProcess(application, L"", target, false, nullptr)) {
            return fail(L"Không khởi động được OpenIPC Phone Bridge AI.");
        }
        fs::remove_all(tempRoot);
        return 0;
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(tempRoot, ignored);
        return fail(L"Có lỗi khi cài bản AI vào LOCALAPPDATA.");
    }
}
