#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace tj::platform {
struct SaveProfile { bool present=false;std::string name;uint32_t generation=0; };
// All writable guest files are kept below the selected slot. The original v0.80
// save tree is only read/copied; its bytes and namespace remain a rollback source.
class ProfileStore {
    std::string root_,error_;std::array<SaveProfile,4> profiles_{};int active_=-1;
    bool SaveMeta(unsigned slot,const std::string& name);
public:
    bool Open(const std::string& appDirectory);
    bool MigrateLegacy(const std::string& legacySaveDirectory);
    bool Create(unsigned slot,const std::string& name);
    bool Rename(unsigned slot,const std::string& name);
    bool Select(unsigned slot);
    std::string SaveDirectory(unsigned slot) const;
    const SaveProfile& Get(unsigned slot)const{return profiles_.at(slot);}
    int Active()const{return active_;}
    const std::string& Error()const{return error_;}
};
bool AtomicWriteFile(const std::string& path,const void* bytes,size_t size);
bool RecoverAtomicFile(const std::string& path);
bool CommitStagedFile(const std::string& path,const std::string& staging);
bool CopyFileVerified(const std::string& from,const std::string& to);
}
