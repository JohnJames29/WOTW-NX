// Runs the exact shared installer on a host; does not emulate Windows APIs or UI.
#include "../tools/windows_setup/installer_core.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <iterator>

namespace fs = std::filesystem;
wotw_setup::Bytes read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Cannot open test payload.");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
int run(int argc, char** argv) {
    try {
        fs::path source, output, payload;
        std::string style = "switch";
        unsigned fail_after = 0, copied = 0;
        bool bad_payload = false, tamper_prepare = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--bad-payload") { bad_payload = true; continue; }
            if (arg == "--tamper-staged-xbe") { tamper_prepare = true; continue; }
            if (i + 1 >= argc) throw std::runtime_error("Missing test argument.");
            auto value = argv[++i];
            if (arg == "--source-dir") source = fs::u8path(value);
            else if (arg == "--output-dir") output = fs::u8path(value);
            else if (arg == "--payload-dir") payload = fs::u8path(value);
            else if (arg == "--style") style = value;
            else if (arg == "--fail-after-copy") fail_after = static_cast<unsigned>(std::stoul(value));
            else throw std::runtime_error("Invalid test argument.");
        }
        wotw_setup::Bundle bundle{read(payload / "runtime.nro"), read(payload / "wotw.ini"), read(payload / "INSTALL.md")};
        if (bad_payload) bundle.runtime.at(1024) ^= 1;
        auto result = wotw_setup::install(source, output, style, bundle,
            [&](std::uint64_t, std::uint64_t, const std::string& label) {
                if (tamper_prepare && label.rfind("Preparing controls",0)==0) {
                    for (const auto& item:fs::directory_iterator(output/"switch"))
                        if (item.is_directory() && item.path().filename().u8string().rfind(".wotw-install-",0)==0)
                            std::ofstream(item.path()/"default.xbe",std::ios::binary|std::ios::trunc)<<"damaged staged executable";
                }
                if (label.rfind("Copying ", 0) == 0 || label.rfind("Preserving ", 0) == 0)
                    if (fail_after && ++copied == fail_after) throw std::runtime_error("Simulated copy failure.");
            });
        std::cout << result.app_folder.u8string() << '\n' << result.asset_files << " assets, " << result.asset_bytes << " bytes\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> words;
    std::vector<char*> pointers;
    for (int i=0;i<argc;++i) {
        int n=WideCharToMultiByte(CP_UTF8,0,argv[i],-1,nullptr,0,nullptr,nullptr);
        std::string s(n,0); WideCharToMultiByte(CP_UTF8,0,argv[i],-1,s.data(),n,nullptr,nullptr);
        s.pop_back(); words.push_back(s);
    }
    for (auto& s:words) pointers.push_back(s.data());
    return run(argc,pointers.data());
}
#else
int main(int argc,char** argv) { return run(argc,argv); }
#endif
