// GUI driver for Setup-WOTW.exe (Windows / Wine): starts the real executable, finds
// its window, fills the source and output boxes, picks the controller layout, presses
// "Build Switch folder" exactly as a click does (BM_CLICK -> WM_COMMAND), waits for the
// result message box, reads it, optionally exports the diagnostics through the real
// save dialog, captures screenshots (BMP) and closes the window.
// usage: setup_gui_driver <Setup-WOTW.exe> <source> <output root> <ps2|switch> <shot prefix> [diagnostics.json]
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cstdio>
#include <string>
#include <vector>

namespace {
constexpr int SOURCE_BOX = 101, SOURCE_BROWSE = 102, PS2 = 103, SWITCH = 104, PREPARE = 105, STATUS = 106,
              OUTPUT_BOX = 107, OUTPUT_BROWSE = 108, DESTINATION = 109, EXPORT = 111, SOURCE_IMAGE = 112;
DWORD gPid = 0;
std::string utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr); return s;
}
std::wstring wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0); std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n); w.resize(n ? n - 1 : 0); return w;
}
std::wstring text(HWND h) {
    int n = GetWindowTextLengthW(h); std::wstring w(n + 1, 0); GetWindowTextW(h, w.data(), n + 1); w.resize(n); return w;
}
std::string json(const std::wstring& w) {
    std::string s = utf8(w), o;
    for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c == '\r') {} else if (c == '\n') o += "\\n"; else o += c; }
    return o;
}
struct Find { const wchar_t* title; const wchar_t* cls; HWND found; };
BOOL CALLBACK each(HWND h, LPARAM p) {
    auto* f = reinterpret_cast<Find*>(p); DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != gPid || !IsWindowVisible(h)) return TRUE;
    wchar_t cls[64] = {}; GetClassNameW(h, cls, 64);
    if (f->cls && wcscmp(cls, f->cls) != 0) return TRUE;
    if (f->title && text(h).find(f->title) == std::wstring::npos) return TRUE;
    f->found = h; return FALSE;
}
HWND wait_window(const wchar_t* title, const wchar_t* cls, int ms) {
    for (int t = 0; t < ms; t += 100) { Find f{title, cls, nullptr}; EnumWindows(each, (LPARAM)&f); if (f.found) return f.found; Sleep(100); }
    return nullptr;
}
// Saves the screen area of a window as a 24-bit BMP.
void shot(HWND h, const std::string& path) {
    RECT r; if (!GetWindowRect(h, &r)) return; const int w = r.right - r.left, ht = r.bottom - r.top; if (w <= 0 || ht <= 0) return;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen); HBITMAP bmp = CreateCompatibleBitmap(screen, w, ht);
    HGDIOBJ old = SelectObject(mem, bmp); BitBlt(mem, 0, 0, w, ht, screen, r.left, r.top, SRCCOPY); SelectObject(mem, old);
    BITMAPINFOHEADER bi{sizeof bi, w, ht, 1, 24, BI_RGB}; const int stride = (w * 3 + 3) & ~3; std::vector<char> px((size_t)stride * ht);
    GetDIBits(mem, bmp, 0, ht, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, (DWORD)(sizeof fh + sizeof bi + px.size()), 0, 0, (DWORD)(sizeof fh + sizeof bi)};
    if (FILE* f = fopen(path.c_str(), "wb")) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px.data(), 1, px.size(), f); fclose(f); }
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen);
}
void click(HWND h) { PostMessageW(h, BM_CLICK, 0, 0); }
}

int main(int argc, char** argv) {
    if (argc < 6) { std::fprintf(stderr, "usage: setup_gui_driver <setup> <source> <output> <ps2|switch> <shot prefix> [diagnostics.json]\n"); return 2; }
    const std::string prefix = argv[5]; const bool sw = std::string(argv[4]) == "switch";
    std::wstring cmd = L"\"" + wide(argv[1]) + L"\"";
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("{\"step\":\"start\",\"ok\":false}\n"); return 3; }
    gPid = pi.dwProcessId;
    HWND main = wait_window(L"Tom and Jerry War of the Whiskers Setup", nullptr, 60000);
    if (!main) { std::printf("{\"step\":\"window\",\"ok\":false}\n"); TerminateProcess(pi.hProcess, 9); return 4; }
    RECT rc; GetClientRect(main, &rc);
    std::printf("{\"step\":\"window\",\"ok\":true,\"title\":\"%s\",\"client\":[%ld,%ld]}\n", json(text(main)).c_str(), rc.right, rc.bottom);
    struct C { int id; const char* name; } controls[] = {{SOURCE_BOX, "source box"}, {SOURCE_BROWSE, "Folder..."}, {SOURCE_IMAGE, "Image..."},
        {OUTPUT_BOX, "output box"}, {OUTPUT_BROWSE, "Browse..."}, {SWITCH, "Switch radio"}, {PS2, "PlayStation radio"}, {DESTINATION, "destination"},
        {STATUS, "status"}, {PREPARE, "Build Switch folder"}, {EXPORT, "Export diagnostics..."}, {IDCANCEL, "Close"}};
    bool all = true;
    for (auto& c : controls) { HWND h = GetDlgItem(main, c.id); all &= h != nullptr;
        std::printf("{\"step\":\"control\",\"name\":\"%s\",\"present\":%s,\"text\":\"%s\",\"enabled\":%s}\n", c.name, h ? "true" : "false",
                    h ? json(text(h)).c_str() : "", h && IsWindowEnabled(h) ? "true" : "false"); }
    SetWindowTextW(GetDlgItem(main, SOURCE_BOX), wide(argv[2]).c_str());
    SetWindowTextW(GetDlgItem(main, OUTPUT_BOX), wide(argv[3]).c_str());
    SendMessageW(main, WM_COMMAND, MAKEWPARAM(OUTPUT_BOX, EN_CHANGE), (LPARAM)GetDlgItem(main, OUTPUT_BOX));
    click(GetDlgItem(main, sw ? SWITCH : PS2)); Sleep(500);
    const bool radio = IsDlgButtonChecked(main, sw ? SWITCH : PS2) == BST_CHECKED;
    std::printf("{\"step\":\"filled\",\"layout_checked\":%s,\"destination\":\"%s\"}\n", radio ? "true" : "false", json(text(GetDlgItem(main, DESTINATION))).c_str());
    shot(main, prefix + "_ready.bmp");
    click(GetDlgItem(main, PREPARE));
    Sleep(300);
    std::printf("{\"step\":\"build_clicked\",\"status\":\"%s\",\"build_enabled_while_busy\":%s}\n", json(text(GetDlgItem(main, STATUS))).c_str(),
                IsWindowEnabled(GetDlgItem(main, PREPARE)) ? "true" : "false");
    HWND box = nullptr; std::wstring boxTitle;
    for (int t = 0; t < 900000 && !box; t += 500) {
        Find f{nullptr, L"#32770", nullptr}; EnumWindows(each, (LPARAM)&f);
        if (f.found) { box = f.found; boxTitle = text(box); }
        else Sleep(500);
    }
    if (!box) { std::printf("{\"step\":\"result\",\"ok\":false,\"reason\":\"no result message box\"}\n"); shot(main, prefix + "_timeout.bmp"); TerminateProcess(pi.hProcess, 9); return 5; }
    Sleep(500); shot(box, prefix + "_result.bmp");
    std::wstring message = text(GetDlgItem(box, 0xFFFF));
    std::printf("{\"step\":\"result\",\"ok\":true,\"title\":\"%s\",\"message\":\"%s\",\"status\":\"%s\",\"progress\":%ld}\n", json(boxTitle).c_str(), json(message).c_str(),
                json(text(GetDlgItem(main, STATUS))).c_str(), (long)SendDlgItemMessageW(main, 110, PBM_GETPOS, 0, 0));
    click(GetDlgItem(box, IDOK)); Sleep(800);
    const bool exportEnabled = IsWindowEnabled(GetDlgItem(main, EXPORT)) != FALSE;
    std::printf("{\"step\":\"after_result\",\"export_enabled\":%s,\"build_enabled\":%s}\n", exportEnabled ? "true" : "false", IsWindowEnabled(GetDlgItem(main, PREPARE)) ? "true" : "false");
    shot(main, prefix + "_done.bmp");
    if (argc > 6 && exportEnabled) {   // the real save dialog: type the file name and press Save
        click(GetDlgItem(main, EXPORT));
        HWND dlg = wait_window(L"Export diagnostic report", nullptr, 30000);
        bool saved = false;
        if (dlg) {
            Sleep(800); shot(dlg, prefix + "_export.bmp");
            HWND edit = nullptr;
            for (int id : {0x47C, 0x480, 1148, 1152}) { HWND h = GetDlgItem(dlg, id); if (h) { wchar_t cls[32] = {}; GetClassNameW(h, cls, 32);
                if (!wcscmp(cls, L"Edit")) { edit = h; break; } if (!wcscmp(cls, L"ComboBox")) { edit = FindWindowExW(h, nullptr, L"Edit", nullptr); if (edit) break; } } }
            if (edit) { SetWindowTextW(edit, wide(argv[6]).c_str()); Sleep(300); click(GetDlgItem(dlg, IDOK));
                for (int t = 0; t < 20000; t += 200) { if (GetFileAttributesW(wide(argv[6]).c_str()) != INVALID_FILE_ATTRIBUTES) { saved = true; break; } Sleep(200); } }
        }
        std::printf("{\"step\":\"export\",\"dialog\":%s,\"saved\":%s}\n", dlg ? "true" : "false", saved ? "true" : "false");
        Sleep(500);
    }
    click(GetDlgItem(main, IDCANCEL));
    DWORD code = 259;
    if (WaitForSingleObject(pi.hProcess, 20000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code); else TerminateProcess(pi.hProcess, 9);
    std::printf("{\"step\":\"closed\",\"exit_code\":%lu,\"controls_present\":%s}\n", code, all ? "true" : "false");
    return 0;
}
