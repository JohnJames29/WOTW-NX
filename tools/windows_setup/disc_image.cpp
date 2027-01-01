#include "disc_image.h"
#include "diagnostics.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <system_error>
namespace wotw_setup {
namespace fs=std::filesystem;
namespace {
std::string Lower(std::string s){for(auto&c:s)if(c>='A'&&c<='Z')c+='a'-'A';return s;}
uint32_t U32(const uint8_t*p){uint32_t v;std::memcpy(&v,p,4);return v;}
bool SafeName(const std::string& s){
    if(s.empty()||s=="."||s==".."||s.back()=='.'||s.back()==' ')return false;
    for(unsigned char c:s)if(c<32||c==127||std::strchr("/\\:*?\"<>|",c))return false;
    auto stem=Lower(s.substr(0,s.find('.')));
    if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul")return false;
    if(stem.size()==4&&(stem.substr(0,3)=="com"||stem.substr(0,3)=="lpt")&&stem[3]>='1'&&stem[3]<='9')return false;
    return true;
}
bool Wanted(const fs::path& relative){
    auto it=relative.begin();if(it==relative.end())return false;auto top=Lower(it->u8string());
    return top=="gfx"||top=="audmusic"||top=="audsoundfx"||(top=="default.xbe"&&++it==relative.end());
}
}
bool DiscImageSource::Read(uint64_t offset,void* p,size_t bytes){
    if(offset>size_||bytes>size_-offset)return false;
    file_.clear();file_.seekg((std::streamoff)offset);return bool(file_.read((char*)p,(std::streamsize)bytes));
}
void DiscImageSource::Directory(uint32_t sector,uint32_t bytes,const fs::path& prefix,unsigned depth){
    if(!bytes)return;
    if(depth>32||bytes>8*1024*1024||!directories_.insert({sector,bytes}).second)
        throw SetupError("corrupt_image","Disc directory is cyclic, too deep or damaged.");
    std::vector<uint8_t> table(bytes);
    if(!Read(base_+(uint64_t)sector*2048,table.data(),bytes))throw SetupError("incomplete_image","Disc directory extends beyond the image.");
    std::vector<std::pair<fs::path,std::pair<uint32_t,uint32_t>>> children;
    // Scan aligned records rather than trusting the image's optional search-tree
    // links. Original discs can contain valid entries not reachable by those links.
    for(uint32_t at=0;at+14<=bytes;){
        if(U32(table.data()+at)==0xFFFFFFFFu){at=(at/2048+1)*2048;continue;}
        uint32_t start=U32(table.data()+at+4),length=U32(table.data()+at+8);uint8_t attr=table[at+12],n=table[at+13];
        if(!n){at=(at/2048+1)*2048;continue;}
        if(n>bytes-at-14)throw SetupError("corrupt_image","Disc directory contains an incomplete filename.");
        std::string name((char*)table.data()+at+14,n);if(!SafeName(name))throw SetupError("corrupt_image","Disc contains an unsafe filename.");
        auto relative=prefix/fs::u8path(name);auto key=Lower(relative.generic_u8string());
        if(!paths_.insert(key).second||paths_.size()>100000)throw SetupError("corrupt_image","Disc contains duplicate paths or too many entries.");
        uint64_t offset=base_+(uint64_t)start*2048;
        if(offset>size_||length>size_-offset)throw SetupError("incomplete_image","A disc file extends beyond the image.",relative.generic_u8string());
        if(attr&0x10)children.push_back({relative,{start,length}});
        else if(Wanted(relative))entries_.push_back({relative,offset,length});
        at+=(14u+n+3u)&~3u;
    }
    for(auto& child:children)Directory(child.second.first,child.second.second,child.first,depth+1);
}
DiscImageSource::DiscImageSource(const fs::path& input){
    file_.open(input,std::ios::binary);if(!file_)throw SetupError("read_failure","Cannot open the selected disc image.");
    file_.seekg(0,std::ios::end);auto n=file_.tellg();if(n<0)throw SetupError("read_failure","Cannot determine the disc image size.");size_=(uint64_t)n;
    constexpr char magic[]="MICROSOFT*XBOX*MEDIA";std::array<uint8_t,2048> descriptor{};bool found=false;
    for(uint64_t candidate:{0ull,0x18300000ull}){
        if(Read(candidate+0x10000,descriptor.data(),descriptor.size())&&std::memcmp(descriptor.data(),magic,20)==0&&std::memcmp(descriptor.data()+0x7ec,magic,20)==0){base_=candidate;found=true;break;}
    }
    if(!found)throw SetupError("unsupported_image","No complete original-Xbox XDVDFS volume was found. Use a compatible ISO/XISO or extracted game folder.");
    Directory(U32(descriptor.data()+20),U32(descriptor.data()+24),{},0);
    if(entries_.empty())throw SetupError("incorrect_folder","Disc image contains none of the required Xbox game files.");
    uint64_t total=0;for(auto&e:entries_)total+=e.bytes;if(total>2ull*1024*1024*1024)throw SetupError("unsupported_image","Required disc data exceeds this installer's extraction limit.");
    parent_=fs::weakly_canonical(fs::temp_directory_path());
    if(fs::space(parent_).available<total+32*1024*1024)throw SetupError("extraction_failure","Not enough temporary storage to extract the Xbox game files.");
    auto token=std::chrono::steady_clock::now().time_since_epoch().count();
    for(unsigned i=0;i<100;++i){auto path=parent_/("wotw-disc-"+std::to_string(token)+"-"+std::to_string(i));if(fs::create_directory(path)){temporary_=fs::weakly_canonical(path);break;}}
    if(temporary_.empty()||temporary_.parent_path()!=parent_)throw SetupError("extraction_failure","Cannot create a safe temporary extraction directory.");
    try {
        std::array<char,65536> buffer{};
        for(auto&e:entries_){auto target=temporary_/e.relative;fs::create_directories(target.parent_path());std::ofstream out(target,std::ios::binary|std::ios::trunc);
            uint32_t left=e.bytes;uint64_t offset=e.offset;
            while(left){size_t amount=std::min<size_t>(left,buffer.size());if(!Read(offset,buffer.data(),amount)||!out.write(buffer.data(),amount))throw SetupError("extraction_failure","Disc extraction failed.",e.relative.generic_u8string());left-=amount;offset+=amount;}
            out.close();if(!out||fs::file_size(target)!=e.bytes)throw SetupError("extraction_failure","An extracted file is incomplete.",e.relative.generic_u8string());
        }
    }catch(...){std::error_code ec;if(temporary_.parent_path()==parent_)fs::remove_all(temporary_,ec);throw;}
}
DiscImageSource::~DiscImageSource(){std::error_code ec;if(!temporary_.empty()&&temporary_.parent_path()==parent_)fs::remove_all(temporary_,ec);}
}
