// Test driver for the exact patch core; this is not distributed as a player app.
#include "../tools/windows_setup/patch_core.h"
#include "../tools/windows_setup/setup_options.h"
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    try {
        auto folder = std::filesystem::absolute(argv[0]).parent_path();
        auto style = wotw_setup::default_style(folder);
        bool verify = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--quiet") continue;
            if (arg == "--verify-only") { verify = true; continue; }
            if ((arg == "--game-dir" || arg == "--style") && i + 1 < argc) {
                if (arg == "--game-dir") folder = std::filesystem::u8path(argv[++i]);
                else style = argv[++i];
                continue;
            }
            throw std::runtime_error("Invalid test-driver arguments.");
        }
        auto result = wotw_setup::prepare(folder, style, verify);
        std::cout << (verify ? "Verified " : "Prepared ") << result.style << " prompts.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Setup failed: " << error.what() << '\n';
        return 1;
    }
}
