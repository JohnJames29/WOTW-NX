#pragma once
#include "patch_core.h"
#include "diagnostics.h"
#include "game_manifest.h"
namespace wotw_setup {
FileDiagnostic check_asset(const GameFile& entry, const Bytes& data);
// Classification only: an unknown well-formed file is never silently accepted.
std::string unknown_structure(const Bytes& data, bool xbe = false);
}
