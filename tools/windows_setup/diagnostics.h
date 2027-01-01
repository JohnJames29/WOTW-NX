#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
namespace wotw_setup {
// A setup failure with the exact check that failed. `check` names the validation or
// operation, `expected` / `actual` describe the values compared (never game bytes
// or absolute paths).
struct SetupError : std::runtime_error {
    std::string code, relative, check, expected, actual;
    SetupError(std::string c, std::string message, std::string path = {},
               std::string check_name = {}, std::string expected_value = {}, std::string actual_value = {})
        : std::runtime_error(message), code(std::move(c)), relative(std::move(path)),
          check(std::move(check_name)), expected(std::move(expected_value)), actual(std::move(actual_value)) {}
};
struct FileDiagnostic {
    std::string path, status, detail, sha256, expected_sha256;
    std::uint64_t bytes = 0, expected_bytes = 0;
};
// One embedded installer payload item (runtime NRO, settings, guide).
struct PayloadDiagnostic {
    std::string name, status, detail, sha256, expected_sha256;
    std::uint64_t bytes = 0;
};
struct Diagnostic {
    std::string phase = "input", outcome = "not_run", code, message, style;
    // the precise failure: operation in progress, failing check, compared values and
    // the original error text (absolute paths replaced by <source>, <output>, <user>)
    std::string operation, check, expected, actual, error;
    std::vector<PayloadDiagnostic> payload;
    std::vector<FileDiagnostic> files;
    unsigned conversions = 0;
    std::vector<std::string> private_roots;   // replaced in exported text, never exported
    std::string scrub(const std::string& text) const;
    std::string json() const;
};
}
