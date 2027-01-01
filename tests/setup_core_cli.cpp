// Linux driver for the Windows setup's installer core (tools/windows_setup), used to
// run the same install logic Setup-WOTW.exe runs, with its embedded payload, on a
// prepared source folder: setup_core_cli <source> <output-root> <ps2|switch> <runtime> <wotw.ini> <INSTALL.md> [verify]
#include "../tools/windows_setup/installer_core.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
static wotw_setup::Bytes slurp(const char* p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
int main(int argc, char** argv) {
    if (argc < 7) { std::fprintf(stderr, "usage\n"); return 2; }
    wotw_setup::Bundle b{slurp(argv[4]), slurp(argv[5]), slurp(argv[6])};
    wotw_setup::Diagnostic d;
    try {
        auto r = wotw_setup::install(argv[1], argv[2], argv[3], b, [](std::uint64_t, std::uint64_t, const std::string&) {}, &d, argc > 7);
        std::cout << "OK " << r.app_folder << " files=" << r.asset_files << " bytes=" << r.asset_bytes << "\n";
    } catch (const std::exception& e) { std::cout << "FAILED " << e.what() << "\n"; std::cout << d.json(); return 1; }
    std::cout << "outcome=" << d.outcome << " code=" << d.code << " conversions=" << d.conversions << "\n";
    return 0;
}
