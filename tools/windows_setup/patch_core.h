#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace wotw_setup {
using Bytes = std::vector<std::uint8_t>;
struct Result { std::string style, xbe_sha256, font_sha256, nro_sha256; bool verified_only; };
std::string sha256(const Bytes& data);
void validate_xbe_revision(const Bytes& xbe);
void validate_game_revision(const Bytes& xbe, const Bytes& font);
void validate_runtime(const Bytes& runtime);
std::string runtime_layout(const Bytes& runtime);   // "ps2" or "switch" (throws SetupError if not registered)
std::string runtime_version(const Bytes& runtime);  // NACP display version or "unknown"
Result prepare(const std::filesystem::path& folder, const std::string& style,
               bool verify_only = false);
}
