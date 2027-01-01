#include "diagnostics.h"
#include "installer_payload.h"
#include <cctype>
#include <sstream>
namespace wotw_setup {
namespace {
std::string quote(const std::string& text) {
    std::string out = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += char(c);
    }
    return out + "\"";
}
bool same_char(char a, char b) {
    if (a == '/' ) a = '\\';
    if (b == '/') b = '\\';
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
}
// Case-insensitive, slash-insensitive replace of every occurrence of `what`.
std::string replace_all(std::string text, const std::string& what, const std::string& with) {
    if (what.size() < 3) return text;
    for (std::size_t i = 0; i + what.size() <= text.size();) {
        bool match = true;
        for (std::size_t k = 0; k < what.size() && match; ++k) match = same_char(text[i + k], what[k]);
        if (match) { text.replace(i, what.size(), with); i += with.size(); } else ++i;
    }
    return text;
}
}
std::string Diagnostic::scrub(const std::string& text) const {
    std::string out = text;
    static const char* tokens[] = {"<source>", "<output>", "<user>", "<setup>"};
    for (std::size_t i = 0; i < private_roots.size(); ++i)
        out = replace_all(out, private_roots[i], tokens[i < 4 ? i : 3]);
    // Any remaining user profile folder (C:\Users\name\...) is reduced to <user>.
    for (std::size_t at = 0; (at = out.find(":\\Users\\", at)) != std::string::npos;) {
        const auto start = at >= 1 ? at - 1 : at, name = at + 8, end = out.find('\\', name);
        out.replace(start, (end == std::string::npos ? out.size() : end) - start, "<user>");
        at = start + 6;
    }
    return out;
}
std::string Diagnostic::json() const {
    std::ostringstream out;
    out << "{\n  \"schema\": 2, \"installer\": " << quote(std::string("WOTW-NX setup ") + SETUP_VERSION) << ",\n"
        << "  \"privacy\": \"No absolute paths, usernames, saves or game bytes included\",\n"
        << "  \"phase\": " << quote(phase) << ", \"outcome\": " << quote(outcome)
        << ",\n  \"code\": " << quote(code) << ", \"message\": " << quote(scrub(message))
        << ",\n  \"operation\": " << quote(operation) << ", \"check\": " << quote(check)
        << ",\n  \"expected\": " << quote(scrub(expected)) << ", \"actual\": " << quote(scrub(actual))
        << ",\n  \"error\": " << quote(scrub(error))
        << ",\n  \"style\": " << quote(style) << ", \"converted_arena_files\": " << conversions
        << ",\n  \"payload\": [";
    for (std::size_t i = 0; i < payload.size(); ++i) {
        const auto& p = payload[i];
        out << (i ? ",\n" : "\n") << "    {\"name\": " << quote(p.name) << ", \"status\": " << quote(p.status)
            << ", \"bytes\": " << p.bytes << ", \"sha256\": " << quote(p.sha256)
            << ", \"expected_sha256\": " << quote(p.expected_sha256) << ", \"detail\": " << quote(p.detail) << "}";
    }
    out << (payload.empty() ? "]" : "\n  ]") << ",\n  \"files\": [";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto& f = files[i];
        out << (i ? ",\n" : "\n") << "    {\"path\": " << quote(f.path)
            << ", \"status\": " << quote(f.status) << ", \"detail\": " << quote(scrub(f.detail))
            << ", \"bytes\": " << f.bytes << ", \"sha256\": " << quote(f.sha256)
            << ", \"canonical_bytes\": " << f.expected_bytes
            << ", \"canonical_sha256\": " << quote(f.expected_sha256) << "}";
    }
    out << "\n  ]\n}\n";
    return out.str();
}
}
