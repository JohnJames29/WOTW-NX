#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>
namespace wotw_setup {
// ISO and XISO are inputs to extraction, never mounted by the Switch runtime.
class DiscImageSource {
    struct Entry { std::filesystem::path relative;uint64_t offset;uint32_t bytes; };
    std::ifstream file_;uint64_t size_=0,base_=0;std::vector<Entry> entries_;
    std::set<std::pair<uint32_t,uint32_t>> directories_;std::set<std::string> paths_;
    std::filesystem::path temporary_,parent_;
    bool Read(uint64_t offset,void* buffer,size_t bytes);
    void Directory(uint32_t sector,uint32_t bytes,const std::filesystem::path& prefix,unsigned depth);
public:
    explicit DiscImageSource(const std::filesystem::path& input);
    ~DiscImageSource();
    DiscImageSource(const DiscImageSource&)=delete;
    DiscImageSource&operator=(const DiscImageSource&)=delete;
    const std::filesystem::path& Folder()const{return temporary_;}
    size_t Files()const{return entries_.size();}
};
}
