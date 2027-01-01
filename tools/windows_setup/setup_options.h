#pragma once
#include <filesystem>
#include <fstream>
#include <string>

namespace wotw_setup {
inline std::string default_style(const std::filesystem::path& folder) {
    auto config = folder / "control_style.json";
    if (!std::filesystem::is_regular_file(config) || std::filesystem::file_size(config) > 4096) return "switch";
    std::ifstream file(config, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return text.find("\"switch\"") != std::string::npos ? "switch" : "ps2";
}
}
