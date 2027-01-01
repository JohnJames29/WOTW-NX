#pragma once
#include "patch_core.h"
#include "diagnostics.h"
#include <functional>

namespace wotw_setup {
struct Bundle { Bytes runtime, settings, guide; };
struct InstallResult { std::filesystem::path app_folder; std::uint64_t asset_files, asset_bytes; };
using Progress = std::function<void(std::uint64_t, std::uint64_t, const std::string&)>;
InstallResult install(const std::filesystem::path& source_folder,
                      const std::filesystem::path& output_root, const std::string& style,
                      const Bundle& bundle, const Progress& progress = {},
                      Diagnostic* diagnostic = nullptr, bool verify_only = false);
}
