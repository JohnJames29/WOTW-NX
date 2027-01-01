// Hold the font open without delete sharing to exercise setup's rollback path.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    std::wstring font = std::wstring(argv[2]) + L"\\game\\GFX\\SFX\\FONT.xmf";
    HANDLE lock = CreateFileW(font.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock == INVALID_HANDLE_VALUE) return 3;
    std::wstring command = L"\"" + std::wstring(argv[1]) + L"\" --quiet --style switch --game-dir \"" + argv[2] + L"\"";
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                       nullptr, &startup, &process)) { CloseHandle(lock); return 4; }
    DWORD wait = WaitForSingleObject(process.hProcess, 30000), code = 0;
    bool ok = wait == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &code) && code == 1;
    if (wait != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 10);
    CloseHandle(process.hThread); CloseHandle(process.hProcess); CloseHandle(lock);
    return ok ? 0 : 5;
}
