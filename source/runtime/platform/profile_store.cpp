#include "profile_store.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>
#include <system_error>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace tj::platform {
namespace fs=std::filesystem;
namespace {
uint64_t Hash(const void* p,size_t n){uint64_t h=1469598103934665603ull;auto*b=(const uint8_t*)p;while(n--){h^=*b++;h*=1099511628211ull;}return h;}
bool Read(const std::string& path,std::vector<uint8_t>& out,size_t limit=4096){
    FILE*f=std::fopen(path.c_str(),"rb");if(!f)return false;
    bool ok=std::fseek(f,0,SEEK_END)==0;long n=std::ftell(f);ok=ok&&n>=0&&(uint64_t)n<=limit&&std::fseek(f,0,SEEK_SET)==0;
    if(ok){out.resize(n);ok=out.empty()||std::fread(out.data(),1,out.size(),f)==out.size();}
    return std::fclose(f)==0&&ok;
}
bool Flush(FILE*f){if(std::fflush(f))return false;
#ifdef _WIN32
    return _commit(_fileno(f))==0;
#else
    return fsync(fileno(f))==0;
#endif
}
bool IsFile(const std::string&p){std::error_code ec;return fs::is_regular_file(fs::u8path(p),ec);}
bool NameValid(const std::string& name){
    if(name.empty()||name.size()>24||name.front()==' '||name.back()==' ')return false;
    for(unsigned char c:name)if(c<32||c>126)return false;
    return true;
}
bool MetaRead(const std::string& path,SaveProfile& profile){
    std::vector<uint8_t> b;if(!Read(path,b)||b.size()!=48||std::memcmp(b.data(),"WNP1",4))return false;
    uint64_t h;std::memcpy(&h,b.data()+40,8);if(h!=Hash(b.data(),40))return false;
    if(b[4]!=1||b[5]<1||b[5]>24||b[6]||b[7])return false;
    std::string name((char*)b.data()+12,b[5]);if(!NameValid(name))return false;
    profile.present=true;profile.name=name;std::memcpy(&profile.generation,b.data()+8,4);return true;
}
bool CopyTree(const fs::path& source,const fs::path& target){
    std::error_code ec;fs::create_directories(target,ec);if(ec)return false;
    fs::recursive_directory_iterator it(source,ec),end;
    while(!ec&&it!=end){
        const auto entry=*it;auto state=entry.symlink_status(ec);if(ec||fs::is_symlink(state))return false;
        auto relative=entry.path().lexically_relative(source),dest=target/relative;
        if(fs::is_directory(state))fs::create_directories(dest,ec);
        else if(fs::is_regular_file(state)){if(!CopyFileVerified(entry.path().u8string(),dest.u8string()))return false;}
        else return false;
        if(ec)return false;it.increment(ec);
    }
    return !ec;
}
bool SameFile(const fs::path& a,const fs::path& b){
    FILE*left=std::fopen(a.u8string().c_str(),"rb"),*right=std::fopen(b.u8string().c_str(),"rb");
    if(!left||!right){if(left)std::fclose(left);if(right)std::fclose(right);return false;}
    std::array<uint8_t,32768>x{},y{};bool ok=true;
    while(!std::ferror(left)&&!std::ferror(right)&&!std::feof(left)&&!std::feof(right)){
        size_t n=std::fread(x.data(),1,x.size(),left),m=std::fread(y.data(),1,y.size(),right);
        if(n!=m||std::memcmp(x.data(),y.data(),n)){ok=false;break;}if(!n)break;}
    ok=ok&&!std::ferror(left)&&!std::ferror(right);std::fclose(left);std::fclose(right);return ok;
}
bool VerifyTree(const fs::path& source,const fs::path& target){
    std::error_code ec;size_t from=0,to=0;
    for(fs::recursive_directory_iterator it(source,ec),end;!ec&&it!=end;it.increment(ec)){
        auto status=it->symlink_status(ec);if(ec||fs::is_symlink(status))return false;
        auto copy=target/it->path().lexically_relative(source);
        if(fs::is_regular_file(status)){++from;if(!SameFile(it->path(),copy))return false;}
        else if(!fs::is_directory(copy,ec)||ec)return false;
    }
    if(ec)return false;
    for(fs::recursive_directory_iterator it(target,ec),end;!ec&&it!=end;it.increment(ec)){
        auto status=it->symlink_status(ec);if(ec||fs::is_symlink(status))return false;if(fs::is_regular_file(status))++to;
    }
    return !ec&&from==to;
}
}
bool RecoverAtomicFile(const std::string& path){
    if(IsFile(path))return true;
    const auto backup=path+".previous";if(!IsFile(backup))return false;
    return CopyFileVerified(backup,path);
}
bool CommitStagedFile(const std::string& path,const std::string& staging){
    if(!IsFile(staging))return false;
    const auto backup=path+".previous";bool old=IsFile(path);
    if(old){std::remove(backup.c_str());if(std::rename(path.c_str(),backup.c_str()))return false;}
    if(std::rename(staging.c_str(),path.c_str())){
        if(old)std::rename(backup.c_str(),path.c_str());return false;
    }
    // Retain one previous committed generation for recovery after interruption.
    return true;
}
bool AtomicWriteFile(const std::string& path,const void* bytes,size_t size){
    std::error_code ec;fs::create_directories(fs::u8path(path).parent_path(),ec);if(ec)return false;
    const auto temp=path+".pending";FILE*f=std::fopen(temp.c_str(),"wb");if(!f)return false;
    bool ok=!size||std::fwrite(bytes,1,size,f)==size;ok=Flush(f)&&ok;ok=std::fclose(f)==0&&ok;
    if(!ok){std::remove(temp.c_str());return false;}
    return CommitStagedFile(path,temp);
}
bool CopyFileVerified(const std::string& from,const std::string& to){
    std::error_code ec;fs::create_directories(fs::u8path(to).parent_path(),ec);if(ec)return false;
    FILE*in=std::fopen(from.c_str(),"rb");if(!in)return false;FILE*out=std::fopen(to.c_str(),"wb");if(!out){std::fclose(in);return false;}
    std::array<uint8_t,32768> buffer{};uint64_t original=1469598103934665603ull,copy=original,count=0,got=0;bool ok=true;size_t n;
    while(!std::ferror(in)&&!std::feof(in)&&(n=std::fread(buffer.data(),1,buffer.size(),in))){
        for(size_t i=0;i<n;++i){original^=buffer[i];original*=1099511628211ull;}count+=n;
        if(std::fwrite(buffer.data(),1,n,out)!=n){ok=false;break;}
    }
    ok=!std::ferror(in)&&ok;ok=Flush(out)&&ok;ok=std::fclose(out)==0&&ok;ok=std::fclose(in)==0&&ok;
    in=std::fopen(to.c_str(),"rb");if(!in)return false;
    while(!std::ferror(in)&&!std::feof(in)&&(n=std::fread(buffer.data(),1,buffer.size(),in))){for(size_t i=0;i<n;++i){copy^=buffer[i];copy*=1099511628211ull;}got+=n;}
    ok=!std::ferror(in)&&ok;ok=std::fclose(in)==0&&ok;return ok&&got==count&&copy==original;
}
std::string ProfileStore::SaveDirectory(unsigned slot)const{return root_+"/slot"+std::to_string(slot+1)+"/_SAVES";}
bool ProfileStore::Open(const std::string& app){
    root_=app+"/_PROFILES";std::error_code ec;fs::create_directories(fs::u8path(root_),ec);
    if(ec){error_="Cannot create profile directory";return false;}
    for(unsigned i=0;i<4;++i){
        auto path=root_+"/slot"+std::to_string(i+1)+"/profile.dat";profiles_[i]=SaveProfile{};
        if(IsFile(path)||IsFile(path+".previous")){
            if(!MetaRead(path,profiles_[i])){
                if(!MetaRead(path+".previous",profiles_[i])||!CopyFileVerified(path+".previous",path)){
                    error_="Profile "+std::to_string(i+1)+" metadata is damaged; its save data was preserved";return false;
                }
            }
        }
    }
    return true;
}
bool ProfileStore::SaveMeta(unsigned slot,const std::string& name){
    if(slot>=4||!NameValid(name)){error_="Use 1-24 printable characters; no leading/trailing spaces";return false;}
    uint8_t b[48]{};std::memcpy(b,"WNP1",4);b[4]=1;b[5]=(uint8_t)name.size();uint32_t generation=profiles_[slot].generation+1;
    std::memcpy(b+8,&generation,4);std::memcpy(b+12,name.data(),name.size());auto h=Hash(b,40);std::memcpy(b+40,&h,8);
    auto path=root_+"/slot"+std::to_string(slot+1)+"/profile.dat";
    if(!AtomicWriteFile(path,b,sizeof b)){error_="Could not commit profile name";return false;}
    return MetaRead(path,profiles_[slot]);
}
bool ProfileStore::Create(unsigned slot,const std::string& name){
    if(slot>=4||profiles_[slot].present){error_="Profile slot is already in use";return false;}
    std::error_code ec;auto path=fs::u8path(SaveDirectory(slot));
    if(fs::exists(path,ec)&&!fs::is_empty(path,ec)){error_="Unregistered save data exists in this slot; it was preserved";return false;}
    fs::create_directories(path,ec);if(ec){error_="Cannot create profile save directory";return false;}
    return SaveMeta(slot,name);
}
bool ProfileStore::Rename(unsigned slot,const std::string& name){if(slot>=4||!profiles_[slot].present)return false;return SaveMeta(slot,name);}
bool ProfileStore::Select(unsigned slot){if(slot>=4||!profiles_[slot].present)return false;active_=(int)slot;return true;}
bool ProfileStore::MigrateLegacy(const std::string& legacy){
    if(profiles_[0].present)return true;
    std::error_code ec;auto src=fs::u8path(legacy);if(!fs::exists(src,ec)||fs::is_empty(src,ec))return !ec;
    if(ec||!fs::is_directory(src,ec)){error_="Legacy save directory is inaccessible";return false;}
    auto slot=fs::u8path(root_+"/slot1"),pending=fs::u8path(root_+"/legacy-migration.pending");
    if(fs::exists(slot,ec)){
        std::vector<uint8_t> marker;
        if(Read((slot/"migration.ready").u8string(),marker)&&std::string(marker.begin(),marker.end())=="verified legacy copy v1\n"){
            if(!VerifyTree(src,slot/"_SAVES")){error_="Interrupted migration copy differs from original saves; both copies preserved";return false;}
            return SaveMeta(0,"Original progress");
        }
        error_="Unregistered profile data exists; original saves are intact";return false;
    }
    if(fs::exists(pending,ec)){
        // Never silently discard an unfinished copy; make another recovery checkpoint.
        auto previous=fs::u8path(root_+"/legacy-migration.previous");if(fs::exists(previous,ec)){error_="Multiple interrupted migrations; originals preserved";return false;}
        fs::rename(pending,previous,ec);if(ec)return false;
    }
    if(!CopyTree(src,pending/"_SAVES")){error_="Legacy save copy failed verification; original saves are intact";return false;}
    const char ready[]="verified legacy copy v1\n";
    if(!AtomicWriteFile((pending/"migration.ready").u8string(),ready,sizeof(ready)-1))return false;
    fs::rename(pending,slot,ec);if(ec){error_="Cannot commit migrated profile directory";return false;}
    if(!SaveMeta(0,"Original progress")){error_="Save copy is preserved, but profile metadata could not be committed";return false;}
    return true;
}
}
