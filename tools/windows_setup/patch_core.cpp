#include "patch_core.h"
#include "diagnostics.h"
#include "prompt_assets.h"
#include "runtime_controls.h"
#include "platform_text.h"
#include <algorithm>
#include <array>
#include <cwctype>
#include <fstream>
#include <stdexcept>
#include <string_view>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/sha.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace wotw_setup {
namespace fs = std::filesystem;
namespace {
constexpr const char* ORIGINAL_XBE = "af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9";
constexpr const char* LEGACY_PS2_XBE = "597940d7fb2f003d24dc46a1b56d2d577e5fb0f94c5002d97d5e5704ea9db412";
constexpr const char* OLD_PS2_XBE = "757717d75367a4a6bd145902c98c56e971ebd1db9ec4d6bf901730d36bba8745";
constexpr const char* OLD_SWITCH_XBE = "681b99b19240f2992a10eee20d8338a25c571fd07f9996fa7239b6a56a53b008";
constexpr const char* PS2_XBE = "2959b19e35f924335ea881704d4dabb8c5a82ed71f849557ca4c75720642ab7c";
constexpr const char* SWITCH_XBE = "629f51c06d1c3a30ae5966641c1b2b67ede48e04c981efcd60a38667050730a2";
constexpr const char* ORIGINAL_FONT = "7888a1b49eccd1c2ee7f45ec7759b8f3bb443b4e21be1710254b10c6cb383489";
constexpr const char* SWITCH_FONT = "e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e";
struct NamePatch { std::size_t offset; const char *before, *after; };
constexpr NamePatch PATCHES[] = {
    {0xDD844, "BUTC", "BUTX"}, {0xDD84C, "BUTS", "BUTT"},
    {0xDD854, "BUTX", "BUTC"}, {0xDD85C, "BUTT", "BUTS"}
};

Bytes read(const fs::path& path) {
    std::error_code ec;
    auto length = fs::file_size(path, ec);
    if (ec || length > 16 * 1024 * 1024)
        throw std::runtime_error("Cannot read " + path.filename().u8string() + ". Check the file and folder permissions.");
    Bytes data(static_cast<std::size_t>(length));
    std::ifstream file(path, std::ios::binary);
    if (!file || !file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
        throw std::runtime_error("Could not completely read " + path.filename().u8string() + ".");
    return data;
}

void atomic_write(const fs::path& path, const Bytes& data, bool replace = true) {
    fs::create_directories(path.parent_path());
#ifdef _WIN32
    fs::path temp;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (unsigned i = 0; i < 100 && file == INVALID_HANDLE_VALUE; ++i) {
        temp = path;
        temp += L".wotw-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(i) + L".tmp";
        file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            throw std::runtime_error("Cannot create a temporary file beside " + path.filename().u8string() + ".");
    }
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create a unique temporary file.");
    DWORD written = 0;
    bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr)
              && written == data.size() && FlushFileBuffers(file);
    bool closed = CloseHandle(file) != 0;
    DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!ok || !closed || !MoveFileExW(temp.c_str(), path.c_str(), flags)) {
        DWORD error = GetLastError();
        DeleteFileW(temp.c_str());
        throw std::runtime_error("Cannot save " + path.filename().u8string() + " (Windows error " +
                                std::to_string(error) + "). Close programs using the files and try again.");
    }
#else
    std::string pattern = path.string() + ".wotw-XXXXXX";
    std::vector<char> name(pattern.begin(), pattern.end()); name.push_back(0);
    int fd = mkstemp(name.data());
    if (fd < 0) throw std::runtime_error("Cannot create a temporary file.");
    std::size_t done = 0;
    while (done < data.size()) {
        auto n = ::write(fd, data.data() + done, data.size() - done);
        if (n <= 0) break;
        done += static_cast<std::size_t>(n);
    }
    bool ok = done == data.size() && fsync(fd) == 0;
    if (::close(fd) != 0) ok = false;
    if (ok) ok = replace ? ::rename(name.data(), path.c_str()) == 0
                        : ::link(name.data(), path.c_str()) == 0;
    ::unlink(name.data());
    if (!ok) throw std::runtime_error("Cannot save " + path.filename().string() + ".");
#endif
}

Bytes plus_wording(Bytes data, bool reverse = false) {
    constexpr std::size_t table = 0x1072F2, stride = 255, records = 227;
    constexpr unsigned selected[] = {0, 110, 132, 144, 175, 180};
    unsigned changed = 0;
    const std::string needle = reverse ? "+" : "START", replacement = reverse ? "START" : "+";
    for (unsigned language = 0; language < 6; ++language) {
        for (unsigned record : selected) {
            auto offset = table + (language * records + record) * stride;
            if (offset + stride > data.size()) throw std::runtime_error("Unsupported message table.");
            auto end = std::find(data.begin() + offset, data.begin() + offset + stride, 0);
            std::string text(data.begin() + offset, end);
            if (text.rfind("TEMP ", 0) == 0 || text.find(needle) == std::string::npos) continue;
            for (std::size_t pos = 0; (pos = text.find(needle, pos)) != std::string::npos; pos += replacement.size())
                text.replace(pos, needle.size(), replacement);
            if (text.size() >= stride) throw std::runtime_error("Unexpected message length.");
            std::fill(data.begin() + offset, data.begin() + offset + stride, 0);
            std::copy(text.begin(), text.end(), data.begin() + offset);
            ++changed;
        }
    }
    if (changed != 30) throw std::runtime_error("Unsupported localized message revision.");
    return data;
}

void replace_all(std::string& text, const std::string& before, const std::string& after) {
    for (std::size_t pos = 0; (pos = text.find(before, pos)) != std::string::npos; pos += after.size())
        text.replace(pos, before.size(), after);
}
Bytes platform_wording(Bytes data, bool reverse = false) {
    constexpr std::size_t table = 0x1072F2, stride = 255, records = 227;
    unsigned changed = 0;
    for (unsigned language = 0; language < 6; ++language) for (unsigned record = 0; record < records; ++record) {
        auto offset = table + (language * records + record) * stride;
        if (offset + stride > data.size()) throw std::runtime_error("Unsupported message table.");
        auto end = std::find(data.begin() + offset, data.begin() + offset + stride, 0);
        std::string text(data.begin() + offset, end);
        if (text.find(reverse ? "Nintendo Switch" : "Xbox") == std::string::npos) continue;
        for (const auto& rule : PLATFORM_TEXT) if (language == rule.language &&
                (rule.record == -1 || record == static_cast<unsigned>(rule.record)))
            replace_all(text, reverse ? rule.after : rule.before, reverse ? rule.before : rule.after);
        replace_all(text, reverse ? "Nintendo Switch" : "Xbox", reverse ? "Xbox" : "Nintendo Switch");
        if (text.size() >= stride) throw std::runtime_error("Nintendo Switch message exceeds its reserved space.");
        std::fill(data.begin() + offset, data.begin() + offset + stride, 0);
        std::copy(text.begin(), text.end(), data.begin() + offset); ++changed;
    }
    if (changed != 29) throw std::runtime_error("Unsupported console-message revision.");
    return data;
}

Bytes original_xbe(Bytes data) {
    auto hash = sha256(data);
    if (hash == ORIGINAL_XBE) return data;
    if (hash != LEGACY_PS2_XBE && hash != OLD_PS2_XBE && hash != OLD_SWITCH_XBE && hash != PS2_XBE && hash != SWITCH_XBE)
        throw std::runtime_error("Unsupported default.xbe. Use the matching Xbox revision listed in SUPPORTED_FILES.md.");
    if (hash == PS2_XBE || hash == SWITCH_XBE) data = platform_wording(std::move(data), true);
    if (hash != LEGACY_PS2_XBE) data = plus_wording(std::move(data), true);
    if (hash == LEGACY_PS2_XBE || hash == OLD_PS2_XBE || hash == PS2_XBE) for (auto p : PATCHES) {
        if (!std::equal(p.after, p.after + 5, data.begin() + p.offset))
            throw std::runtime_error("Unexpected button lookup names.");
        std::copy(p.before, p.before + 5, data.begin() + p.offset);
    }
    if (sha256(data) != ORIGINAL_XBE) throw std::runtime_error("Cannot restore the matching original executable.");
    return data;
}

Bytes patch_xbe(Bytes original, const std::string& style) {
    if (style == "ps2") for (auto p : PATCHES) {
        if (!std::equal(p.before, p.before + 5, original.begin() + p.offset))
            throw std::runtime_error("Unexpected original button lookup names.");
        std::copy(p.after, p.after + 5, original.begin() + p.offset);
    }
    original = platform_wording(plus_wording(std::move(original)));
    if (sha256(original) != (style == "switch" ? SWITCH_XBE : PS2_XBE))
        throw std::runtime_error("Prepared executable checksum mismatch.");
    return original;
}

std::uint32_t u32(const Bytes& data, std::size_t offset) {
    if (offset > data.size() || data.size() - offset < 4) throw std::runtime_error("Unexpected font structure.");
    return data[offset] | (std::uint32_t(data[offset + 1]) << 8) |
           (std::uint32_t(data[offset + 2]) << 16) | (std::uint32_t(data[offset + 3]) << 24);
}
bool marker(const Bytes& data, std::size_t offset, const char* name) {
    return offset <= data.size() && data.size() - offset >= 4 &&
           std::equal(name, name + 4, data.begin() + offset);
}

std::string hex_size(std::uint64_t value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text;
    do { text.insert(text.begin(), digits[value & 15]); value >>= 4; } while (value);
    return "0x" + text;
}
// The registered runtimes (runtime_controls.h): an NRO is accepted only when its
// program part (the first `size` bytes, size from the NRO header) has the exact
// size and SHA-256 of one registered runtime in either controller layout.
static const RuntimeProfile& runtime_profile(const Bytes& data,std::string* style=nullptr) {
    if (data.size() < 0x80 || !marker(data, 0x10, "NRO0"))
        throw SetupError("invalid_runtime","The NRO is missing or damaged. Extract the complete player ZIP again.",{},
            "runtime_header","an NRO of at least 128 bytes with NRO0 at 0x10","file of "+std::to_string(data.size())+" bytes"+
            (data.size()>=0x14?std::string(", magic ")+char(data[0x10])+char(data[0x11])+char(data[0x12])+char(data[0x13]):std::string()));
    const auto size=u32(data,0x18);
    std::string sizes;for(const auto& p:RUNTIME_PROFILES){const auto s=hex_size(p.size);if(sizes.find(s)==std::string::npos)sizes+=(sizes.empty()?"":", ")+s;}
    bool supportedSize=false;for(const auto& p:RUNTIME_PROFILES)if(p.size==size)supportedSize=true;
    if(!supportedSize)
        throw SetupError("unsupported_runtime","Unsupported or incomplete NRO: its program size is not one of the registered WOTW-NX runtimes.",{},
            "runtime_program_size","one of "+std::to_string(std::size(RUNTIME_PROFILES))+" registered program sizes ("+sizes+")","program size "+hex_size(size));
    if(data.size()<size+56ull)
        throw SetupError("incomplete_runtime","Unsupported or incomplete NRO: the file ends before its launcher assets.",{},
            "runtime_file_length","at least "+std::to_string(size+56ull)+" bytes (program "+hex_size(size)+" + asset header)",std::to_string(data.size())+" bytes");
    auto hash = sha256(Bytes(data.begin(), data.begin() + size));
    for(const auto& p:RUNTIME_PROFILES)if(p.size==size){
        if(hash==p.ps2Sha){if(style)*style="ps2";return p;}
        if(hash==p.switchSha){if(style)*style="switch";return p;}
    }
    std::string known;for(const auto& p:RUNTIME_PROFILES)if(p.size==size)known+=std::string(known.empty()?"":"; ")+"ps2 "+p.ps2Sha+" / switch "+p.switchSha;
    throw SetupError("modified_runtime","Unsupported or modified NRO. Extract the complete player ZIP again.",{},
        "runtime_program_sha256","program SHA-256 "+known,"program SHA-256 "+hash+" (size "+hex_size(size)+")");
}
std::string runtime_style(const Bytes& data) {
    std::string style;runtime_profile(data,&style);return style;
}

Bytes mapped_runtime(Bytes data, const std::string& style) {
    if(style!="ps2"&&style!="switch")throw std::runtime_error("Choose ps2 or switch.");
    std::string current;const auto& profile=runtime_profile(data,&current);
    const FacePatch* patches=profile.patches;
    for (unsigned index=0;index<4;++index) {
        const auto& p=patches[index];
        if (u32(data, p.offset) != (current == "ps2" ? p.ps2 : p.nintendo))
            throw SetupError("runtime_layout","Unexpected controller instruction.",{},"runtime_face_patch",
                hex_size(current == "ps2" ? p.ps2 : p.nintendo)+" at "+hex_size(p.offset),hex_size(u32(data, p.offset)));
        auto word = style == "ps2" ? p.ps2 : p.nintendo;
        for (unsigned i = 0; i < 4; ++i) data[p.offset + i] = static_cast<std::uint8_t>(word >> (i * 8));
    }
    if (runtime_style(data) != style) throw SetupError("runtime_layout","Controller patch verification failed.",{},"runtime_layout_style",style,runtime_style(data));
    return data;
}

Bytes patch_font(Bytes original) {
    auto count = u32(original, 12);
    std::size_t tx = 56ull + u32(original, 36), ids = tx + u32(original, 40);
    std::size_t pixels = ids + 4ull + count * 8ull;
    if (!marker(original, 0, "XMF1") || !marker(original, tx, "TXMF") || !marker(original, pixels, "FXMF"))
        throw std::runtime_error("Unexpected font container structure.");
    std::array<bool, 5> changed{};
    for (std::uint32_t i = 0; i < count; ++i) {
        auto entry = tx + 4ull + i * 16ull;
        for (std::size_t t = 0; t < EMBEDDED_TEXTURES.size(); ++t) {
            const auto& asset = EMBEDDED_TEXTURES[t];
            if (!marker(original, entry + 12, asset.name)) continue;
            auto header = tx + u32(original, entry + 4);
            auto offset = pixels + u32(original, header + 4);
            auto fmt = u32(original, header + 12);
            if (((fmt >> 8) & 255) != 15 || ((fmt >> 16) & 15) != 3 ||
                ((fmt >> 20) & 15) != 5 || ((fmt >> 24) & 15) != 5 ||
                offset > original.size() || original.size() - offset < asset.pixels.size())
                throw std::runtime_error("Unexpected control texture format.");
            std::copy(asset.pixels.begin(), asset.pixels.end(), original.begin() + offset);
            changed[t] = true;
        }
    }
    if (!std::all_of(changed.begin(), changed.end(), [](bool b){return b;}) || sha256(original) != SWITCH_FONT)
        throw std::runtime_error("Prepared font checksum mismatch.");
    return original;
}

#ifdef _WIN32
class FolderLock {
    HANDLE handle = nullptr;
public:
    explicit FolderLock(const fs::path& folder) {
        auto full = fs::absolute(folder).lexically_normal().wstring();
        std::transform(full.begin(), full.end(), full.begin(), [](wchar_t c){return std::towlower(c);});
        Bytes key(reinterpret_cast<const std::uint8_t*>(full.data()),
                  reinterpret_cast<const std::uint8_t*>(full.data()) + full.size() * sizeof(wchar_t));
        auto hash = sha256(key);
        std::wstring name = L"Local\\WOTW-NX-Setup-" + std::wstring(hash.begin(), hash.end());
        handle = CreateMutexW(nullptr, FALSE, name.c_str());
        if (!handle) throw std::runtime_error("Cannot acquire the setup folder lock.");
        DWORD wait = WaitForSingleObject(handle, 0);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
            CloseHandle(handle); handle = nullptr;
            throw std::runtime_error("Another setup is using this folder. Close it and try again.");
        }
    }
    ~FolderLock() { if (handle) { ReleaseMutex(handle); CloseHandle(handle); } }
};
#endif
} // namespace

std::string sha256(const Bytes& data) {
    std::array<unsigned char, 32> digest{};
#ifdef _WIN32
    BCRYPT_ALG_HANDLE provider = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD object_size = 0, copied = 0;
    if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Cannot initialize Windows SHA256.");
    auto property_status = BCryptGetProperty(provider, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size), &copied, 0);
    std::vector<unsigned char> object(object_size);
    bool ok = property_status >= 0 && BCryptCreateHash(provider, &hash, object.data(), object_size, nullptr, 0, 0) >= 0;
    if (ok) ok = BCryptHashData(hash, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0) >= 0 &&
                 BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(provider, 0);
    if (!ok) throw std::runtime_error("Windows SHA256 verification failed.");
#else
    if (!SHA256(data.data(), data.size(), digest.data())) throw std::runtime_error("SHA256 verification failed.");
#endif
    static constexpr char hex[] = "0123456789abcdef";
    std::string result; result.reserve(64);
    for (auto b : digest) { result.push_back(hex[b >> 4]); result.push_back(hex[b & 15]); }
    return result;
}

void validate_xbe_revision(const Bytes& xbe) { original_xbe(xbe); }
void validate_game_revision(const Bytes& xbe, const Bytes& font) {
    original_xbe(xbe);
    auto hash = sha256(font);
    if (hash != ORIGINAL_FONT && hash != SWITCH_FONT)
        throw std::runtime_error("Unsupported FONT.xmf. See SUPPORTED_FILES.md for the matching revision.");
}
void validate_runtime(const Bytes& runtime) { runtime_style(runtime); }
std::string runtime_layout(const Bytes& runtime) { return runtime_style(runtime); }
// NACP display version of an NRO (launcher assets: ASET header after the program).
std::string runtime_version(const Bytes& runtime) {
    if (runtime.size() < 0x80) return "unknown";
    const std::uint64_t end = u32(runtime, 0x18);
    if (end + 56 > runtime.size() || !marker(runtime, static_cast<std::size_t>(end), "ASET")) return "unknown";
    auto q = [&](std::size_t at) { return std::uint64_t(u32(runtime, at)) | (std::uint64_t(u32(runtime, at + 4)) << 32); };
    const std::uint64_t off = q(static_cast<std::size_t>(end) + 24), size = q(static_cast<std::size_t>(end) + 32);
    if (size < 0x3070 || end + off + size > runtime.size()) return "unknown";
    std::string v;
    for (std::size_t i = 0; i < 16; ++i) { const char c = static_cast<char>(runtime[end + off + 0x3060 + i]); if (!c) break; v += c; }
    return v.empty() ? "unknown" : v;
}

Result prepare(const fs::path& folder, const std::string& style, bool verify_only) {
    if (style != "ps2" && style != "switch") throw std::runtime_error("Choose PlayStation layout or Switch controls.");
#ifdef _WIN32
    FolderLock lock(folder);
#endif
    auto xp = folder / "default.xbe", fp = folder / "game/GFX/SFX/FONT.xmf";
    auto np = folder / "wotw_nx.nro";
    if (!fs::exists(np)) np = folder / "WOTW-NX-v0.80.0.nro";
    if (!fs::exists(np)) np = folder / "wotw_switch_full_r16.nro";
    if (!fs::is_regular_file(xp) || !fs::is_regular_file(fp) || !fs::is_regular_file(np))
        throw std::runtime_error("Add your own default.xbe beside the NRO and your game files inside game/.\nThe font must be game\\GFX\\SFX\\FONT.xmf.");
    auto current_xbe = read(xp), current_font = read(fp);
    auto current_nro = read(np), result_nro = mapped_runtime(current_nro, style);
    auto original = original_xbe(current_xbe), result_xbe = patch_xbe(original, style);
    auto bx = folder / ".wotw-originals/default.xbe", bf = folder / ".wotw-originals/FONT.xmf";
    auto bn = folder / ".wotw-originals/runtime-ps2.nro";
    if (fs::exists(bn) && runtime_style(read(bn)) != "ps2")
        throw std::runtime_error("The runtime backup is damaged. Extract the complete player ZIP again.");
    if (fs::exists(bx) && sha256(read(bx)) != ORIGINAL_XBE)
        throw std::runtime_error("The original executable backup is damaged. Restore it from your own game copy.");
    if (fs::exists(bf) && sha256(read(bf)) != ORIGINAL_FONT)
        throw std::runtime_error("The original font backup is damaged. Restore it from your own game copy.");
    auto font_hash = sha256(current_font);
    if (font_hash != ORIGINAL_FONT && font_hash != SWITCH_FONT)
        throw std::runtime_error("Unsupported FONT.xmf. Use the matching Xbox font listed in SUPPORTED_FILES.md.");
    Bytes font_original;
    if (font_hash == ORIGINAL_FONT) font_original = current_font;
    else if (fs::exists(bf)) font_original = read(bf);
    Bytes result_font = font_original.empty() ? current_font : patch_font(font_original);
    Result result{style, sha256(result_xbe), sha256(result_font), sha256(result_nro), verify_only};
    // Verify the complete inputs and outputs before creating backups or replacing files.
    if (verify_only) return result;
    if (!fs::exists(bx)) atomic_write(bx, original, false);
    if (!font_original.empty() && !fs::exists(bf)) atomic_write(bf, font_original, false);
    if (!fs::exists(bn)) atomic_write(bn, mapped_runtime(current_nro, "ps2"), false);
    if (read(xp) != current_xbe || read(fp) != current_font || read(np) != current_nro)
        throw std::runtime_error("A game file changed during setup. Close other programs and try again.");
    const auto cp=folder/"control_style.json";
    const bool config_existed=fs::exists(cp);
    const Bytes current_config=config_existed?read(cp):Bytes{};
    const std::string config="{\"style\":\""+style+"\"}\n";
    const Bytes result_config(config.begin(),config.end());
    struct Change { fs::path path; const Bytes *before, *after; };
    const Change changes[] = {{xp, &current_xbe, &result_xbe}, {fp, &current_font, &result_font},
                              {np, &current_nro, &result_nro}, {cp, &current_config, &result_config}};
    std::vector<Change> written;
    try {
        for (auto change : changes) {
            if (*change.before != *change.after) {
                atomic_write(change.path, *change.after);
                written.push_back(change);
            }
        }
    } catch (const std::exception& error) {
        for (auto it = written.rbegin(); it != written.rend(); ++it) {
            try { if(it->path==cp&&!config_existed)fs::remove(cp);else atomic_write(it->path, *it->before); }
            catch (...) { throw std::runtime_error("Setup could not finish or restore the files. Backups are in .wotw-originals; restore your files before trying again."); }
        }
        throw std::runtime_error(std::string("Setup did not finish. ") + error.what());
    }
    return result;
}
} // namespace wotw_setup
