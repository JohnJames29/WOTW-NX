#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <fstream>
#include "installer_core.h"
#include "setup_options.h"

namespace fs = std::filesystem;
namespace {
constexpr int SOURCE_BOX=101, SOURCE_BROWSE=102, PS2=103, SWITCH=104, PREPARE=105,
    STATUS=106, OUTPUT_BOX=107, OUTPUT_BROWSE=108, DESTINATION=109, PROGRESS=110, EXPORT=111, SOURCE_IMAGE=112;
constexpr UINT PROGRESS_MESSAGE=WM_APP+1, FINISHED_MESSAGE=WM_APP+2;
constexpr const wchar_t* TITLE=L"Tom and Jerry War of the Whiskers";
HFONT font=nullptr, heading_font=nullptr;
fs::path initial_source, initial_output;
std::string initial_style="switch";
bool busy=false;
std::thread worker;
struct Update { std::wstring text; int percentage; };
struct Completion { bool success=false; std::wstring text; fs::path folder; std::string report; };
std::string last_report;

void save_report(const fs::path& path, const std::string& report) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if (!out || !out.write(report.data(),static_cast<std::streamsize>(report.size())))
        throw std::runtime_error("Could not save the diagnostic report. Choose a writable folder.");
    out.close();
    if (!out) throw std::runtime_error("Could not finish saving the diagnostic report.");
}
void export_report(HWND window) {
    IFileSaveDialog* dialog=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,
        IID_IFileSaveDialog,reinterpret_cast<void**>(&dialog)))) return;
    dialog->SetTitle(L"Export diagnostic report (no personal folder paths)");
    dialog->SetFileName(L"WOTW-diagnostics.json"); dialog->SetDefaultExtension(L"json");
    COMDLG_FILTERSPEC filter{L"JSON diagnostic report",L"*.json"};
    dialog->SetFileTypes(1,&filter);
    if (SUCCEEDED(dialog->Show(window))) {
        IShellItem* item=nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR name=nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))) {
                try { save_report(fs::path(name),last_report); }
                catch (const std::exception&) { MessageBoxW(window,L"Could not save the report. Choose a writable folder.",L"Export failed",MB_OK|MB_ICONERROR); }
                CoTaskMemFree(name);
            }
            item->Release();
        }
    }
    dialog->Release();
}

std::wstring wide(const std::string& text) {
    int size=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);
    std::wstring result(size,0);
    MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),result.data(),size);
    return result;
}
std::string narrow(const std::wstring& text) {
    int size=WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,0);
    WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),result.data(),size,nullptr,nullptr);
    return result;
}
fs::path executable_folder() {
    std::wstring path(32768,0);
    DWORD length=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if (!length || length>=path.size()) throw std::runtime_error("Cannot locate the setup executable.");
    path.resize(length); return fs::path(path).parent_path();
}
wotw_setup::Bytes resource(int id) {
    auto module=GetModuleHandleW(nullptr);
    auto info=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    if (!info) throw std::runtime_error("Installer payload is missing. Download Setup-WOTW.exe again.");
    auto length=SizeofResource(module,info);
    auto loaded=LoadResource(module,info);
    auto data=static_cast<const std::uint8_t*>(LockResource(loaded));
    if (!data || !length) throw std::runtime_error("Cannot read the embedded installer payload.");
    return {data,data+length};
}
wotw_setup::Bundle bundle() { return {resource(201),resource(202),resource(203)}; }
std::wstring path_text(HWND window,int id) {
    HWND edit=GetDlgItem(window,id); int length=GetWindowTextLengthW(edit);
    std::wstring result(length+1,0);
    GetWindowTextW(edit,result.data(),length+1); result.resize(length); return result;
}
HWND control(HWND parent,const wchar_t* cls,const wchar_t* text,DWORD style,
             int x,int y,int width,int height,int id=0,HFONT use_font=nullptr) {
    HWND child=CreateWindowExW(cls==std::wstring(L"EDIT") ? WS_EX_CLIENTEDGE:0,cls,text,
        WS_CHILD|WS_VISIBLE|style,x,y,width,height,parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    if (child) SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(use_font ? use_font:font),TRUE);
    return child;
}
void destination(HWND window) {
    auto root=path_text(window,OUTPUT_BOX);
    auto text=root.empty() ? std::wstring(L"Choose an output root below."):
        (fs::path(root)/"switch/wotw_nx").wstring();
    SetDlgItemTextW(window,DESTINATION,text.c_str());
}
void choose_folder(HWND window,int id) {
    IFileDialog* dialog=nullptr;
    HRESULT hr=CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,
                                IID_IFileDialog,reinterpret_cast<void**>(&dialog));
    if (FAILED(hr)) { MessageBoxW(window,L"Enter or paste the folder in the path box.",L"Choose folder",MB_OK); return; }
    DWORD options=0; dialog->GetOptions(&options);
    dialog->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    dialog->SetTitle(id==SOURCE_BOX ? L"Choose extracted Xbox files: default.xbe and all three asset folders":
                                     L"Choose an output root or the root of your Switch SD card");
    IShellItem* start=nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(path_text(window,id).c_str(),nullptr,IID_IShellItem,
                                              reinterpret_cast<void**>(&start)))) {
        dialog->SetFolder(start); start->Release();
    }
    if (SUCCEEDED(dialog->Show(window))) {
        IShellItem* item=nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path=nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
                SetDlgItemTextW(window,id,path); CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release(); destination(window);
}
void enabled(HWND window,bool value) {
    for (auto id:{SOURCE_BOX,SOURCE_BROWSE,SOURCE_IMAGE,OUTPUT_BOX,OUTPUT_BROWSE,PS2,SWITCH,PREPARE,IDCANCEL})
        EnableWindow(GetDlgItem(window,id),value);
    EnableWindow(GetDlgItem(window,EXPORT),value && !last_report.empty());
}
void choose_image(HWND window) {
    IFileOpenDialog* dialog=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOpenDialog,reinterpret_cast<void**>(&dialog))))return;
    const COMDLG_FILTERSPEC filter{L"Original Xbox disc images",L"*.iso;*.xiso"};
    dialog->SetFileTypes(1,&filter);dialog->SetTitle(L"Choose your original Xbox ISO or XISO");
    dialog->SetOptions(FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST);
    if(SUCCEEDED(dialog->Show(window))){IShellItem* item=nullptr;if(SUCCEEDED(dialog->GetResult(&item))){PWSTR path=nullptr;
        if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))){SetDlgItemTextW(window,SOURCE_BOX,path);CoTaskMemFree(path);}item->Release();}}
    dialog->Release();
}
LRESULT CALLBACK procedure(HWND window,UINT message,WPARAM wparam,LPARAM lparam) {
    switch (message) {
    case WM_CREATE:
        control(window,L"STATIC",TITLE,0,24,17,650,28,0,heading_font);
        control(window,L"STATIC",L"Prepare your own Xbox files from an extracted folder or compatible ISO/XISO.\r\nThe NRO and recommended settings are included in this EXE.",0,24,55,650,45);
        control(window,L"STATIC",L"Xbox source folder or disc image (.iso / .xiso)",0,24,106,650,20);
        control(window,L"EDIT",initial_source.c_str(),ES_AUTOHSCROLL|WS_TABSTOP,24,132,430,28,SOURCE_BOX);
        SendDlgItemMessageW(window,SOURCE_BOX,EM_SETLIMITTEXT,32767,0);
        control(window,L"BUTTON",L"Folder...",WS_TABSTOP,466,131,96,30,SOURCE_BROWSE);
        control(window,L"BUTTON",L"Image...",WS_TABSTOP,578,131,96,30,SOURCE_IMAGE);
        control(window,L"STATIC",L"Output root (a PC folder or your SD card root; do not choose its switch folder)",0,24,174,650,20);
        control(window,L"EDIT",initial_output.c_str(),ES_AUTOHSCROLL|WS_TABSTOP,24,200,530,28,OUTPUT_BOX);
        SendDlgItemMessageW(window,OUTPUT_BOX,EM_SETLIMITTEXT,32767,0);
        control(window,L"BUTTON",L"Browse...",WS_TABSTOP,568,199,106,30,OUTPUT_BROWSE);
        control(window,L"BUTTON",L"Controls and prompts",BS_GROUPBOX,24,245,650,90);
        control(window,L"BUTTON",L"Switch controls: A selects, B goes back (Switch button artwork)",BS_AUTORADIOBUTTON|WS_GROUP|WS_TABSTOP,40,271,620,22,SWITCH);
        control(window,L"BUTTON",L"PlayStation layout: B selects, A goes back (Switch button artwork)",BS_AUTORADIOBUTTON|WS_TABSTOP,40,301,620,22,PS2);
        CheckRadioButton(window,PS2,SWITCH,initial_style=="switch" ? SWITCH:PS2);
        control(window,L"STATIC",L"Title: A (Switch) / B (PlayStation). Existing saves and settings are preserved.",0,24,348,650,20);
        control(window,L"STATIC",L"Folder that will be created:",0,24,380,650,20);
        control(window,L"EDIT",L"",ES_AUTOHSCROLL|ES_READONLY,24,404,650,27,DESTINATION);
        destination(window);
        control(window,L"STATIC",L"Ready to check and copy GFX, AUDMUSIC and AUDSoundFX.",0,24,443,650,24,STATUS);
        control(window,PROGRESS_CLASSW,L"",PBS_SMOOTH,24,474,650,18,PROGRESS);
        SendDlgItemMessageW(window,PROGRESS,PBM_SETRANGE32,0,100);
        control(window,L"BUTTON",L"Build Switch folder",BS_DEFPUSHBUTTON|WS_TABSTOP,389,514,177,34,PREPARE);
        control(window,L"BUTTON",L"Export diagnostics...",WS_TABSTOP,24,514,190,34,EXPORT);
        EnableWindow(GetDlgItem(window,EXPORT),FALSE);
        control(window,L"BUTTON",L"Close",WS_TABSTOP,582,514,92,34,IDCANCEL);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case OUTPUT_BOX: if (HIWORD(wparam)==EN_CHANGE) destination(window); return 0;
        case SOURCE_BROWSE: if (!busy) choose_folder(window,SOURCE_BOX); return 0;
        case SOURCE_IMAGE: if (!busy) choose_image(window); return 0;
        case OUTPUT_BROWSE: if (!busy) choose_folder(window,OUTPUT_BOX); return 0;
        case PS2: case SWITCH:
            if (!busy) CheckRadioButton(window,PS2,SWITCH,LOWORD(wparam));
            return 0;
        case IDCANCEL: if (!busy) DestroyWindow(window); return 0;
        case EXPORT: if (!busy && !last_report.empty()) export_report(window); return 0;
        case PREPARE: {
            if (busy) return 0;
            auto source=fs::path(path_text(window,SOURCE_BOX)), output=fs::path(path_text(window,OUTPUT_BOX));
            auto style=std::string(IsDlgButtonChecked(window,SWITCH)==BST_CHECKED ? "switch":"ps2");
            busy=true; enabled(window,false); SetDlgItemTextW(window,STATUS,L"Checking required files...");
            try {
                worker=std::thread([window,source,output,style] {
                    auto finished=std::make_unique<Completion>();
                    wotw_setup::Diagnostic diagnostic;
                    try {
                        auto result=wotw_setup::install(source,output,style,bundle(),
                            [window](std::uint64_t done,std::uint64_t total,const std::string& label) {
                                auto update=std::make_unique<Update>(); update->text=wide(label);
                                update->percentage=total ? static_cast<int>(100*done/total):0;
                                if (PostMessageW(window,PROGRESS_MESSAGE,0,reinterpret_cast<LPARAM>(update.get()))) update.release();
                            },&diagnostic);
                        finished->success=true; finished->folder=result.app_folder;
                        finished->text=L"Switch folder is ready.\r\n\r\n"+result.app_folder.wstring()+
                            L"\r\n\r\nIf you chose a PC folder, copy its switch folder to the SD card root.\r\nLaunch the game with full memory (title override).\r\n\r\n"+
                            (style=="switch" ? L"A selects; B goes back; + is Start.":L"B selects; A goes back; + is Start.");
                    } catch (const std::exception& error) { finished->text=wide(error.what()); }
                    finished->report=diagnostic.json();
                    if (PostMessageW(window,FINISHED_MESSAGE,0,reinterpret_cast<LPARAM>(finished.get()))) finished.release();
                });
            } catch (const std::exception& error) {
                busy=false; enabled(window,true);
                MessageBoxW(window,wide(error.what()).c_str(),L"Setup failed",MB_OK|MB_ICONERROR);
            }
            return 0;
        }
        }
        break;
    case PROGRESS_MESSAGE: {
        std::unique_ptr<Update> update(reinterpret_cast<Update*>(lparam));
        SetDlgItemTextW(window,STATUS,update->text.c_str());
        SendDlgItemMessageW(window,PROGRESS,PBM_SETPOS,update->percentage,0); return 0;
    }
    case FINISHED_MESSAGE: {
        std::unique_ptr<Completion> result(reinterpret_cast<Completion*>(lparam));
        if (worker.joinable()) worker.join();
        last_report=result->report;
        busy=false; enabled(window,true);
        SetDlgItemTextW(window,STATUS,result->success ? L"Complete. The switch folder is ready for your SD card.":L"Setup failed. Export diagnostics for the complete file inventory.");
        if (result->success) SendDlgItemMessageW(window,PROGRESS,PBM_SETPOS,100,0);
        MessageBoxW(window,result->text.c_str(),result->success ? L"Setup complete":L"Setup failed",
                    MB_OK|(result->success ? MB_ICONINFORMATION:MB_ICONERROR)); return 0;
    }
    case WM_CLOSE:
        if (busy) { SetDlgItemTextW(window,STATUS,L"Please wait for installation to finish before closing."); return 0; }
        DestroyWindow(window); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window,message,wparam,lparam);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    bool quiet=false, verify=false, cli=false, ui_smoke=false;
    fs::path old_folder;
    fs::path diagnostic_path;
    wotw_setup::Diagnostic diagnostic;
    for (int i=0;i<__argc;++i) if (std::wstring(__wargv[i])==L"--quiet") quiet=true;
    try {
        auto here=executable_folder(); initial_style=wotw_setup::default_style(here);
        initial_output=here/"Switch-ready"; old_folder=here;
        for (int i=1;i<__argc;++i) {
            std::wstring arg=__wargv[i];
            if (arg==L"--quiet") { cli=true; continue; }
            if (arg==L"--verify-only") { verify=true; cli=true; continue; }
            if (arg==L"--ui-smoke-test") { ui_smoke=true; continue; }
            if ((arg==L"--game-dir" || arg==L"--source-dir" || arg==L"--output-dir" || arg==L"--style" || arg==L"--diagnostics") && i+1<__argc) {
                std::wstring value=__wargv[++i]; cli=true;
                if (arg==L"--game-dir") old_folder=fs::path(value);
                else if (arg==L"--source-dir") initial_source=fs::path(value);
                else if (arg==L"--output-dir") initial_output=fs::path(value);
                else if (arg==L"--diagnostics") diagnostic_path=fs::path(value);
                else initial_style=narrow(value);
                continue;
            }
            throw std::runtime_error("Use --source-dir <Xbox folder> --output-dir <root> --style ps2|switch [--verify-only] [--diagnostics <report.json>]. --game-dir supports existing prepared folders.");
        }
        if (cli) {
            std::string result;
            if (initial_source.empty()) {
                auto r=wotw_setup::prepare(old_folder,initial_style,verify);
                result=(verify ? "Verified ":"Prepared ")+r.style+" files.";
                diagnostic.outcome=verify ? "verified_only":"prepared"; diagnostic.phase="complete"; diagnostic.code="success";
                diagnostic.message="Prepared-folder controls and font verified (not a complete asset inventory)";
            } else {
                auto r=wotw_setup::install(initial_source,initial_output,initial_style,bundle(),{},&diagnostic,verify);
                result=verify ? "All required source files and conversions verified. No files installed." : "Switch folder ready: "+r.app_folder.u8string();
            }
            if (!diagnostic_path.empty()) save_report(diagnostic_path,diagnostic.json());
            std::cout<<result<<'\n';
            if (!quiet) MessageBoxW(nullptr,wide(result).c_str(),L"Setup complete",MB_OK|MB_ICONINFORMATION);
            return 0;
        }
        HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        INITCOMMONCONTROLSEX common{sizeof(common),ICC_STANDARD_CLASSES|ICC_PROGRESS_CLASS}; InitCommonControlsEx(&common);
        font=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        heading_font=CreateFontW(-23,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        WNDCLASSW cls{}; cls.lpfnWndProc=procedure; cls.hInstance=instance;
        cls.lpszClassName=L"WOTWNXSetup"; cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        cls.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1)); cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        if (!RegisterClassW(&cls)) throw std::runtime_error("Cannot initialize the setup window.");
        DWORD flags=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
        RECT bounds{0,0,700,568}; AdjustWindowRectEx(&bounds,flags,FALSE,0);
        HWND window=CreateWindowExW(0,cls.lpszClassName,L"Tom and Jerry War of the Whiskers Setup",flags,CW_USEDEFAULT,CW_USEDEFAULT,
            bounds.right-bounds.left,bounds.bottom-bounds.top,nullptr,nullptr,instance,nullptr);
        if (!window) throw std::runtime_error("Cannot open the setup window.");
        ShowWindow(window,show); UpdateWindow(window);
        if (ui_smoke) {
            bool ok=path_text(window,OUTPUT_BOX)==initial_output.wstring() &&
                IsDlgButtonChecked(window,initial_style=="switch" ? SWITCH:PS2)==BST_CHECKED &&
                GetDlgItem(window,PREPARE) && GetDlgItem(window,SOURCE_BROWSE) && GetDlgItem(window,SOURCE_IMAGE) && GetDlgItem(window,OUTPUT_BROWSE) && GetDlgItem(window,EXPORT);
            DestroyWindow(window); DeleteObject(font); DeleteObject(heading_font);
            if (SUCCEEDED(com)) CoUninitialize();
            return ok ? 0:2;
        }
        MSG message{};
        while (GetMessageW(&message,nullptr,0,0)>0) {
            if (!IsDialogMessageW(window,&message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
        if (worker.joinable()) worker.join();
        DeleteObject(font); DeleteObject(heading_font); if (SUCCEEDED(com)) CoUninitialize();
        return static_cast<int>(message.wParam);
    } catch (const std::exception& error) {
        if (diagnostic.outcome=="not_run") {
            diagnostic.outcome="failed"; diagnostic.code="setup_failure";
            diagnostic.message="Setup could not start or prepare the selected folder. Check the selected files and arguments.";
        }
        if (diagnostic.error.empty()) diagnostic.error=error.what();
        if (auto* e=dynamic_cast<const wotw_setup::SetupError*>(&error); e && diagnostic.check.empty()) {
            diagnostic.code=e->code; diagnostic.check=e->check; diagnostic.expected=e->expected; diagnostic.actual=e->actual;
        }
        if (!diagnostic_path.empty()) {
            try { save_report(diagnostic_path,diagnostic.json()); }
            catch (const std::exception&) { std::cerr<<"Could not export diagnostics.\n"; }
        }
        std::cerr<<"Setup failed: "<<error.what()<<'\n';
        if (!quiet) MessageBoxW(nullptr,wide(error.what()).c_str(),L"Setup failed",MB_OK|MB_ICONERROR);
        return 1;
    }
}
