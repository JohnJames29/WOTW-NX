#include "installer_core.h"
#include "installer_payload.h"
#include "game_manifest.h"
#include "asset_validation.h"
#include "xmf_compat.h"
#include "disc_image.h"
#include <memory>
#include <map>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <cstdlib>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace wotw_setup {
namespace fs = std::filesystem;
namespace {
constexpr const char* FONT = "GFX/SFX/FONT.xmf";
constexpr const char* PATCHED_FONT = "e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e";
std::string lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}
void plain(const fs::path& path) {
    if (fs::is_symlink(fs::symlink_status(path)))
        throw std::runtime_error("A selected folder contains a symbolic link: " + path.u8string());
#ifdef _WIN32
    auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Cannot use a linked or inaccessible path: " + path.u8string());
#endif
}
fs::path child(const fs::path& folder, const std::string& name, bool required = true) {
    fs::path found;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (lower(entry.path().filename().u8string()) != lower(name)) continue;
        if (!found.empty()) throw std::runtime_error("Duplicate names in game folder: " + name);
        found = entry.path();
    }
    if (found.empty() && required) throw SetupError("missing_file", "Missing required file or folder: " + name, name);
    if (!found.empty()) plain(found);
    return found;
}
fs::path resolve(const fs::path& root, const std::string& relative) {
    auto path = root;
    for (const auto& part : fs::u8path(relative)) {
        if (!fs::is_directory(path)) throw SetupError("missing_file", "Missing required folder for " + relative, relative);
        try { path = child(path, part.u8string()); }
        catch (const SetupError&) { throw SetupError("missing_file", "Missing required file: " + relative, relative); }
    }
    if (!fs::is_regular_file(path)) throw SetupError("missing_file", "Missing game file: " + relative, relative);
    return path;
}
Bytes read(const fs::path& path) {
    auto size = fs::file_size(path);
    if (size > 16 * 1024 * 1024) throw std::runtime_error("Unexpected file size: " + path.u8string());
    Bytes bytes(static_cast<std::size_t>(size));
    std::ifstream file(path, std::ios::binary);
    if (!file || !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
        throw std::runtime_error("Cannot read " + path.u8string());
    return bytes;
}
void write(const fs::path& path, const Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out || !out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot write " + path.u8string());
    out.close();
    if (!out) throw std::runtime_error("Could not finish writing " + path.u8string());
}
bool inside(const fs::path& a, const fs::path& b) {
    auto ai = a.begin(), bi = b.begin();
    for (; bi != b.end(); ++bi, ++ai) {
        if (ai == a.end()) return false;
#ifdef _WIN32
        if (lower(ai->u8string()) != lower(bi->u8string())) return false;
#else
        if (*ai != *bi) return false;
#endif
    }
    return true;
}
struct Copy { fs::path from, relative; std::uint64_t bytes; std::string source_sha; };
std::vector<Copy> saved_files(const fs::path& target) {
    std::vector<Copy> copies;
    for (const auto& entry : fs::recursive_directory_iterator(target)) {
        plain(entry.path());
        // Replace the legacy launcher on a successful staged upgrade; preserve every other user file.
        if (entry.path().parent_path()==target&&(entry.path().filename()=="wotw_switch_full_r16.nro"||entry.path().filename()=="WOTW-NX-v0.80.0.nro"||entry.path().filename()=="wotw_nx.nro")) continue;
        if (entry.is_regular_file()) copies.push_back({entry.path(), entry.path().lexically_relative(target), entry.file_size(), {}});
        else if (!entry.is_directory()) throw std::runtime_error("Unsupported item in existing installation.");
    }
    return copies;
}
void copy_file(const Copy& copy, const fs::path& stage) {
    auto dest = stage / copy.relative;
    fs::create_directories(dest.parent_path());
    plain(copy.from);
    if (!fs::copy_file(copy.from, dest, fs::copy_options::overwrite_existing))
        throw std::runtime_error("Could not copy " + copy.from.u8string());
    if (fs::file_size(dest) != copy.bytes) throw std::runtime_error("Incomplete copy: " + copy.from.u8string());
    // Verify preservation byte for byte, including saves larger than the asset reader's limit.
    std::ifstream source(copy.from,std::ios::binary), verify(dest,std::ios::binary);
    std::array<char,65536> a{},b{};std::uint64_t remaining=copy.bytes;
    while(remaining){auto n=static_cast<std::streamsize>(std::min<std::uint64_t>(remaining,a.size()));
        if(!source.read(a.data(),n)||!verify.read(b.data(),n)||!std::equal(a.begin(),a.begin()+n,b.begin()))
            throw std::runtime_error("Copied data verification failed; the original is preserved.");
        remaining-=n;
    }
    if(source.peek()!=std::char_traits<char>::eof()||fs::file_size(copy.from)!=copy.bytes)
        throw std::runtime_error("Source changed during copy; retry with the game closed.");
    // Extracted discs may mark files read-only. Only the staged copy becomes writable.
#ifdef _WIN32
    auto attributes = GetFileAttributesW(dest.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !SetFileAttributesW(dest.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY))
        throw std::runtime_error("Cannot prepare copied file: " + dest.u8string());
#else
    fs::permissions(dest, fs::perms::owner_write, fs::perm_options::add);
#endif
}
#ifdef _WIN32
struct TargetLock {
    HANDLE handle = nullptr;
    explicit TargetLock(const fs::path& target) {
        auto text = lower(target.u8string()); Bytes bytes(text.begin(), text.end());
        auto hash = sha256(bytes); std::wstring name = L"Local\\WOTW-NX-Install-" + std::wstring(hash.begin(), hash.end());
        handle = CreateMutexW(nullptr, FALSE, name.c_str());
        if (!handle) throw std::runtime_error("Cannot lock the destination folder.");
        auto status = WaitForSingleObject(handle, 0);
        if (status != WAIT_OBJECT_0 && status != WAIT_ABANDONED) {
            CloseHandle(handle); handle = nullptr;
            throw std::runtime_error("Another installer is using this destination.");
        }
    }
    ~TargetLock() { if (handle) { ReleaseMutex(handle); CloseHandle(handle); } }
};
#endif
}

static InstallResult install_impl(const fs::path& source_folder, const fs::path& output_root,
                      const std::string& style, const Bundle& bundle, const Progress& progress,
                      Diagnostic& diagnostic, bool verify_only) {
    (void)bundle;
    diagnostic.operation="check the selected folders";
    auto source = fs::weakly_canonical(fs::absolute(source_folder));
    auto root = fs::weakly_canonical(fs::absolute(output_root));
    auto target = root / "switch/wotw_nx";
    if (!fs::is_directory(source)) throw SetupError("incorrect_folder", "Choose an extracted Xbox game folder containing default.xbe, not an archive or ISO.");
    plain(source);
    if (!verify_only && (inside(target, source) || inside(source, target)))
        throw std::runtime_error("Choose an output outside your source game folder. Original files must stay separate.");
    auto xp = child(source, "default.xbe", false);
    if (xp.empty()) {
        bool assets=!child(source,"GFX",false).empty() || !child(source,"game",false).empty();
        throw SetupError(assets ? "missing_file":"incorrect_folder",
            "default.xbe is absent. Select the extracted game's root folder, one level above GFX (or game/), and ensure the Xbox executable was extracted.", "default.xbe");
    }
    if (!fs::is_regular_file(xp)) throw std::runtime_error("default.xbe must be a file.");
    auto game = source;
    if (child(source, "GFX", false).empty()) {
        game = child(source, "game", false);
        if (game.empty()) throw SetupError("incorrect_folder", "No GFX or game folder. Select the extracted Xbox game root containing default.xbe and all three asset folders.");
        if (!fs::is_directory(game)) throw std::runtime_error("game must be a folder.");
    }
    diagnostic.operation="validate default.xbe";
    auto xbe = read(xp);
    FileDiagnostic xd; xd.path="default.xbe"; xd.bytes=xbe.size(); xd.sha256=sha256(xbe);
    xd.expected_bytes=1572864; xd.expected_sha256="af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9";
    try { validate_xbe_revision(xbe); xd.status="supported"; xd.detail="Verified executable revision"; }
    catch (const std::exception&) {
        xd.detail=unknown_structure(xbe, true);
        xd.status=xd.detail.rfind("corrupt:",0)==0 ? "corrupted_or_incomplete" : "unsupported_revision";
    }
    diagnostic.files.push_back(xd);
    std::uint64_t total = xbe.size(), done = 0;
    for (const auto& entry : GAME_FILES) total += entry.bytes;
    std::vector<Copy> imports;
    std::vector<std::pair<fs::path, GameFile>> retail;
    std::map<std::string, Bytes> converted;
    unsigned problems = xd.status=="supported" ? 0 : 1;
    diagnostic.phase="validation"; diagnostic.operation="validate GFX, AUDMUSIC and AUDSoundFX";
    if (progress) progress(0, total, "Checking GFX, AUDMUSIC and AUDSoundFX...");
    for (const auto& entry : GAME_FILES) {
        FileDiagnostic check; check.path=entry.path; check.expected_bytes=entry.bytes; check.expected_sha256=entry.sha256;
        try {
            auto path = resolve(game, entry.path);
            check=check_asset(entry, read(path));
            if (check.status=="supported" || check.status=="retail_needs_conversion") {
                imports.push_back({path, fs::path("game") / fs::u8path(entry.path), check.bytes, check.sha256});
                if (check.status=="retail_needs_conversion") retail.push_back({path,entry});
            } else ++problems;
        } catch (const SetupError& e) { check.status=e.code; check.detail=e.what(); ++problems; }
        catch (const std::exception&) { check.status="read_failure"; check.detail="File could not be read safely; check permissions, links and available storage"; ++problems; }
        diagnostic.files.push_back(check);
        done += entry.bytes;
        if (progress) progress(done, total, "Checking " + std::string(entry.path));
    }
    if (problems) {
        const auto& first=*std::find_if(diagnostic.files.begin(),diagnostic.files.end(),[](const auto& f) {
            return f.status!="supported" && f.status!="retail_needs_conversion";
        });
        throw SetupError(first.status, std::to_string(problems)+" required file(s) failed validation.\nFirst: "+first.path+"\n"+first.detail+
            "\nExport diagnostics for the complete inventory. No installation files were changed.", first.path,
            "asset_inventory", first.expected_sha256.empty()?std::string("supported file"):std::to_string(first.expected_bytes)+" bytes, sha256 "+first.expected_sha256,
            first.status+(first.sha256.empty()?std::string():", "+std::to_string(first.bytes)+" bytes, sha256 "+first.sha256));
    }
    diagnostic.phase="conversion"; diagnostic.operation="convert retail arena files";
    if (!retail.empty()) {
        auto kitchen=read(resolve(game,"GFX/KITCHEN/OBJECTS.xmf"));
        auto entry=std::find_if(std::begin(GAME_FILES),std::end(GAME_FILES),[](const auto& e) { return std::string(e.path)=="GFX/KITCHEN/OBJECTS.xmf"; });
        auto donor=check_asset(*entry,kitchen);
        if (donor.status!="supported" && donor.status!="retail_needs_conversion")
            throw SetupError("conversion_failure","Kitchen donor changed after validation. Please try again.","GFX/KITCHEN/OBJECTS.xmf");
        for (const auto& item:retail) {
            auto original=read(item.first);
            auto status=check_asset(item.second,original);
            if (status.status!="retail_needs_conversion") throw SetupError("conversion_failure","Retail asset changed after validation.",item.second.path);
            Bytes result;
            try { result=convert_retail_arena(original,kitchen); }
            catch (const std::exception&) { throw SetupError("conversion_failure","Arena conversion or structural verification failed.",item.second.path); }
            if (result.size()!=item.second.bytes || sha256(result)!=item.second.sha256)
                throw SetupError("conversion_failure","Converted arena does not exactly match the known working asset.",item.second.path);
            converted[item.second.path]=std::move(result); ++diagnostic.conversions;
        }
    }
    if (verify_only) return {target,std::size(GAME_FILES),total-xbe.size()};
    diagnostic.phase="output"; diagnostic.operation="check the output folder and existing installation";
    imports.push_back({xp, "default.xbe", static_cast<std::uint64_t>(xbe.size()), sha256(xbe)});
    auto ancestor = root;
    while (!fs::exists(ancestor)) ancestor = ancestor.parent_path();
    if (!fs::is_directory(ancestor)) throw std::runtime_error("The output path is not a folder.");
    for (auto p = target; !p.empty(); p = p.parent_path()) {
        if (fs::exists(p)) plain(p);
        if (p == p.parent_path()) break;
    }
#ifdef _WIN32
    TargetLock lock(target);
#endif
    bool old = fs::exists(target);
    auto legacy=root/"switch/Tom-and-Jerry-War-of-the-Whiskers";
    const bool complete_target=fs::is_regular_file(target/"default.xbe")&&fs::is_directory(target/"game/GFX")&&fs::is_directory(target/"game/AUDMUSIC")&&fs::is_directory(target/"game/AUDSoundFX");
    bool migration=!complete_target&&fs::is_directory(legacy)&&!fs::is_empty(legacy);
    if(migration&&old&&(fs::exists(target/"_SAVES")||fs::exists(target/"_PROFILES")||fs::exists(target/"wotw.ini")))
        throw SetupError("migration_conflict","The incomplete wotw_nx folder and legacy installation both contain user state. Back up both folders and resolve the duplicate before upgrading; neither was changed.");
    auto preserved_source=migration?legacy:target;
    std::vector<Copy> preserved;
    if (old||migration) {
        plain(preserved_source);
        if (!fs::is_directory(preserved_source)) throw std::runtime_error("Destination is not a folder.");
        if (!fs::is_empty(preserved_source)) {
            auto np = preserved_source / "wotw_nx.nro";
            if (!fs::exists(np)) np = preserved_source / "WOTW-NX-v0.80.0.nro";
            if (!fs::exists(np)) np = preserved_source / "wotw_switch_full_r16.nro";
            if (!fs::is_regular_file(np)) throw SetupError("unrelated_destination","Destination contains unrelated files. Choose another output root.",{},
                "existing_installation","switch/wotw_nx with wotw_nx.nro (or an empty folder)","folder without a WOTW-NX runtime");
            diagnostic.operation="validate the runtime of the existing installation ("+np.filename().u8string()+")";
            validate_runtime(read(np));
            diagnostic.operation="list files to preserve";
            preserved = saved_files(preserved_source);
        }
    }
    std::uint64_t needed = total + bundle.runtime.size() * 2 + bundle.settings.size() + bundle.guide.size() + 32 * 1024 * 1024;
    for (const auto& c : preserved) needed += c.bytes;
    diagnostic.operation="check free space";
    if (fs::space(ancestor).available < needed) throw SetupError("not_enough_space","Not enough free space for a complete staged installation.",{},
        "free_space",std::to_string(needed)+" bytes",std::to_string(fs::space(ancestor).available)+" bytes available");
    fs::create_directories(target.parent_path());
    fs::path stage, backup;
    auto token = std::chrono::steady_clock::now().time_since_epoch().count();
    for (unsigned n = 0; n < 100; ++n) {
        auto name = std::string(".wotw-install-") + std::to_string(token) + "-" + std::to_string(n);
        stage = target.parent_path() / name;
        backup = target.parent_path() / (name + "-previous");
        if (!fs::exists(backup) && fs::create_directory(stage)) break;
        stage.clear();
    }
    if (stage.empty()) throw std::runtime_error("Cannot create a staging folder.");
    bool moved_old = false;
    try {
        diagnostic.operation="copy files into the staging folder";
        done = 0; auto copy_total = total;
        for (const auto& c : preserved) copy_total += c.bytes;
        for (const auto& c : preserved) {
            copy_file(c, stage); done += c.bytes;
            if (progress) progress(done, copy_total, "Preserving " + c.relative.u8string());
        }
        for (const auto& c : imports) {
            copy_file(c, stage); done += c.bytes;
            if (progress) progress(done, copy_total, "Copying " + c.relative.u8string());
        }
        if (read(stage / "default.xbe") != xbe) throw std::runtime_error("default.xbe changed while it was being copied.");
        // Validate the actual source bytes copied, then normalize only staged copies.
        for (const auto& c:imports)
            if (sha256(read(stage/c.relative))!=c.source_sha)
                throw SetupError("copy_failure","Source changed during copy: "+c.relative.generic_u8string(),c.relative.generic_u8string());
        for (const auto& c:converted) write(stage/"game"/fs::u8path(c.first),c.second);
        // Every accepted input profile must produce the original canonical assets.
        for (const auto& entry : GAME_FILES) {
            auto hash = sha256(read(stage / "game" / fs::u8path(entry.path)));
            if (hash != entry.sha256 && !(std::string(entry.path) == FONT && hash == PATCHED_FONT))
                throw std::runtime_error(std::string("File changed during copy: ") + entry.path);
        }
        diagnostic.operation="write the runtime, settings and guide";
        write(stage / "wotw_nx.nro", bundle.runtime);
        if (!fs::exists(stage / "wotw.ini")) write(stage / "wotw.ini", bundle.settings);
        write(stage / "INSTALL.md", bundle.guide);
        auto config = std::string("{\"style\":\"") + style + "\"}\n";
        write(stage / "control_style.json", Bytes(config.begin(), config.end()));
        fs::create_directories(stage / "_SAVES");
        if (progress) progress(copy_total, copy_total, "Preparing controls and Nintendo Switch messages...");
        diagnostic.phase="conversion"; diagnostic.operation="prepare the executable, font and controls ("+style+")";
        try { prepare(stage, style); }
        catch (const SetupError& e) { throw SetupError("conversion_failure",std::string("Preparing executable, font or controls failed. Previous installation was preserved.\n")+e.what(),{},e.check,e.expected,e.actual); }
        catch (const std::exception& e) { throw SetupError("conversion_failure",std::string("Preparing executable, font or controls failed. Previous installation was preserved.\n")+e.what(),{},"prepare_"+style); }
        diagnostic.phase="commit"; diagnostic.operation="replace the installation folder";
        // Directory rename stays on the selected volume; keep the old folder until commit succeeds.
        if (old) { fs::rename(target, backup); moved_old = true; }
        try { fs::rename(stage, target); }
        catch (...) {
            if (moved_old) { fs::rename(backup, target); moved_old = false; }
            throw;
        }
    } catch (...) {
        std::error_code ec; fs::remove_all(stage, ec); throw;
    }
    if (migration) {
        validate_runtime(read(target/"wotw_nx.nro"));
        // Only retire known old launchers after the new directory committed. The
        // original binary is kept byte-for-byte with a non-NRO backup extension.
        for(const auto* name:{"wotw_nx.nro","WOTW-NX-v0.80.0.nro","wotw_switch_full_r16.nro"}){
            auto from=legacy/name;if(!fs::is_regular_file(from))continue;
            auto data=read(from);validate_runtime(data);bool retired=false;
            for(unsigned i=0;i<100;++i){auto retained=from;retained+=".v080-backup-"+std::to_string(i);
                if(fs::exists(retained))continue;fs::rename(from,retained);
                if(read(retained)!=data)throw SetupError("migration_failure","Retained launcher could not be verified; restore the previous version before continuing.");retired=true;break;}
            if(!retired)throw SetupError("migration_failure","New installation is ready, but all legacy launcher backup names are occupied. Preserve and move the old launcher outside switch/ before launching.");
        }
    }
    if (moved_old) { std::error_code ec; fs::remove_all(backup, ec); }
    return {target, std::size(GAME_FILES), total - xbe.size()};
}
InstallResult install(const fs::path& source, const fs::path& root, const std::string& style,
                      const Bundle& bundle, const Progress& progress, Diagnostic* diagnostic, bool verify_only) {
    Diagnostic local;
    auto& d=diagnostic ? *diagnostic : local; d=Diagnostic{}; d.style=style=="switch" || style=="ps2" ? style : "invalid";
    {   std::error_code ec;
        auto add=[&](const fs::path& p){auto a=fs::absolute(p,ec);if(!ec)d.private_roots.push_back(a.lexically_normal().u8string());else d.private_roots.push_back(p.u8string());};
        add(source.has_filename()||!source.has_parent_path()?source:source.parent_path()); add(root);
        if(const char* home=std::getenv("USERPROFILE"))d.private_roots.push_back(home);else if(const char* h=std::getenv("HOME"))d.private_roots.push_back(h);
        if(fs::is_regular_file(source,ec))d.private_roots[0]=fs::absolute(source,ec).parent_path().lexically_normal().u8string(); }
    try {
        if (style != "ps2" && style != "switch") throw SetupError("invalid_style","Choose PlayStation layout or Switch controls.",{},"style","ps2 or switch",style);
        if (source.empty() || root.empty()) throw SetupError("missing_selection","Choose your Xbox files folder and an output root.",{},"selection","source and output root",source.empty()?"no source":"no output root");
        // The embedded payload: what is about to be installed, checked before anything else.
        d.phase="payload"; d.operation="verify the embedded payload";
        struct Item { const char* name; const Bytes* data; const char* expected; };
        const Item items[]={{"wotw_nx.nro",&bundle.runtime,BUNDLE_RUNTIME_SHA},{"wotw.ini",&bundle.settings,BUNDLE_SETTINGS_SHA},{"INSTALL.md",&bundle.guide,BUNDLE_GUIDE_SHA}};
        for(const auto& item:items){PayloadDiagnostic p;p.name=item.name;p.bytes=item.data->size();p.sha256=sha256(*item.data);p.expected_sha256=item.expected;
            p.status=p.sha256==p.expected_sha256?"intact":"damaged";d.payload.push_back(p);}
        for(const auto& p:d.payload)if(p.status!="intact")
            throw SetupError("payload_damaged","Installer payload is damaged. Download Setup-WOTW.exe again.",{},"payload_sha256:"+p.name,p.expected_sha256,p.sha256+" ("+std::to_string(p.bytes)+" bytes)");
        d.operation="validate the embedded runtime (wotw_nx.nro)";
        try{validate_runtime(bundle.runtime);d.payload[0].detail="registered runtime, "+runtime_layout(bundle.runtime)+" layout, version "+runtime_version(bundle.runtime);}
        catch(const SetupError&){d.payload[0].status="rejected";throw;}
        std::unique_ptr<DiscImageSource> image;auto extracted=source;
        if(fs::is_regular_file(source)){
            auto extension=lower(source.extension().u8string());
            if(extension!=".iso"&&extension!=".xiso")throw SetupError("unsupported_image","Select a compatible .iso/.xiso or extracted Xbox game folder.",{},"source_type",".iso, .xiso or a folder",extension.empty()?"file without extension":extension+" file");
            d.phase="extraction";d.operation="read the Xbox disc image";if(progress)progress(0,1,"Extracting the original Xbox disc image...");
            image=std::make_unique<DiscImageSource>(source);extracted=image->Folder();
            d.private_roots.push_back(fs::absolute(extracted).lexically_normal().u8string());
        }
        d.phase="input";
        auto r=install_impl(extracted,root,style,bundle,progress,d,verify_only);
        d.outcome=verify_only ? "verified_only" : "installed"; d.code="success";
        d.message=verify_only ? "All required files and conversions verified; no files installed" : "Complete canonical Switch package generated";
        d.phase="complete"; d.operation.clear(); return r;
    } catch (const SetupError& e) {
        d.outcome="failed"; d.code=e.code; d.message=e.what(); d.error=e.what();
        d.check=e.check; d.expected=e.expected; d.actual=e.actual;
        if (!e.relative.empty() && d.message.find(e.relative)==std::string::npos)
            d.message+="\nFile: "+e.relative;
        throw SetupError(e.code,d.message,e.relative,e.check,e.expected,e.actual);
    } catch (const fs::filesystem_error& e) {
        d.outcome="failed"; d.code=d.phase=="validation" ? "read_failure" : "filesystem_failure";
        d.error=e.what(); d.check="filesystem"; d.actual="error "+std::to_string(e.code().value())+": "+e.code().message();
        d.message="Filesystem operation failed while trying to "+d.operation+" (error "+std::to_string(e.code().value())+": "+e.code().message()+"). Check permissions, free space and files in use.";
        throw SetupError(d.code,d.scrub(d.message),{},d.check,{},d.actual);
    } catch (const std::exception& e) {
        d.outcome="failed"; d.code=d.phase=="conversion" ? "conversion_failure" : "setup_failure";
        d.error=e.what(); if(d.check.empty())d.check=d.operation;
        d.message="Setup failed during "+d.phase+" ("+d.operation+"): "+e.what();
        throw;
    }
}
}
