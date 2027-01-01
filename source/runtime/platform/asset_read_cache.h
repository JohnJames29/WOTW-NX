#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <limits>
#include <list>
#include <memory>
#include <new>
#include <string>
#include <unordered_map>
#include <sys/stat.h>

namespace tj::platform {
// Retain bytes already read, without issuing additional reads or preloading.
// Bind only immutable/read-only game files; writable/save handles use id=0.
class AssetReadCache {
    static constexpr size_t kPage = 65536;
    struct File { uint64_t id=0,size=0; int64_t modified=0,changed=0; uint64_t inode=0; };
    struct Key { uint64_t file,page; bool operator==(const Key& x) const { return file==x.file&&page==x.page; } };
    struct Hash { size_t operator()(const Key& k) const { return (size_t)((k.file*0x9E3779B97F4A7C15ull)^k.page); } };
    using Order = std::list<Key>;
    struct Page {
        std::unique_ptr<uint8_t[]> data;
        struct Span { size_t lo=0,hi=0; } valid[4];
        unsigned spans=0;
        Order::iterator order;
        size_t CachedEnd(size_t at) const {
            for(unsigned i=0;i<spans;++i)if(valid[i].lo<=at&&valid[i].hi>at)return valid[i].hi;
            return at;
        }
        size_t NextStart(size_t at) const {
            for(unsigned i=0;i<spans;++i)if(valid[i].hi>at)return std::max(at,valid[i].lo);
            return kPage;
        }
        void Keep(size_t lo,size_t hi) {
            Span merged{lo,hi},out[5];unsigned count=0;bool inserted=false;
            for(unsigned i=0;i<spans;++i){
                const auto old=valid[i];
                if(inserted||old.hi<merged.lo)out[count++]=old;
                else if(merged.hi<old.lo){out[count++]=merged;inserted=true;out[count++]=old;}
                else{merged.lo=std::min(merged.lo,old.lo);merged.hi=std::max(merged.hi,old.hi);}
            }
            if(!inserted)out[count++]=merged;
            // A fifth disjoint interval discards older validity metadata, never
            // inventing valid bytes across a gap. No extra allocation or I/O.
            if(count>4){valid[0]=merged;spans=1;}
            else{std::copy(out,out+count,valid);spans=count;}
        }
    };
    std::unordered_map<std::string,File> files_;
    std::unordered_map<uint64_t,uint64_t> sizes_;
    std::unordered_map<Key,Page,Hash> pages_;
    Order order_;
    size_t budget_=0;
    uint64_t serial_=0;
    static std::string pathKey(const char* path) {
        std::string key=path?path:"";
        for(auto& c:key)c=(char)std::tolower((unsigned char)c);
        return key;
    }
    void touch(Page& page) { order_.splice(order_.end(),order_,page.order); }
    void drop(uint64_t id) {
        for(auto it=pages_.begin();it!=pages_.end();) {
            if(it->first.file==id) {order_.erase(it->second.order);it=pages_.erase(it);}
            else ++it;
        }
        sizes_.erase(id);
    }
    void observe(uint64_t id,uint64_t offset,const uint8_t* src,size_t bytes) {
        if(!budget_||!sizes_.count(id)) return;
        while(bytes) {
            const Key key{id,offset/kPage};
            const size_t lo=(size_t)(offset%kPage),n=std::min(bytes,kPage-lo);
            auto found=pages_.find(key);
            if(found==pages_.end()) {
                // Allocate first. A refusal does not evict useful cached data.
                std::unique_ptr<uint8_t[]> data(new(std::nothrow) uint8_t[kPage]);
                if(!data) { ++stats.allocationRefusals; return; }
                while((pages_.size()+1)*kPage>budget_&&!pages_.empty()) {
                    pages_.erase(order_.front());order_.pop_front();++stats.evictions;
                }
                Page page;page.data=std::move(data);page.Keep(lo,lo+n);
                order_.push_back(key);page.order=--order_.end();
                found=pages_.emplace(key,std::move(page)).first;
            } else found->second.Keep(lo,lo+n);
            std::memcpy(found->second.data.get()+lo,src,n);
            touch(found->second);
            src+=n;offset+=n;bytes-=n;
        }
    }
public:
    struct Stats {
        uint64_t reads=0,diskReads=0,hitReads=0,diskBytes=0,hitBytes=0,evictions=0,allocationRefusals=0;
        uint64_t seeks=0,seeksAvoided=0,partialReads=0;
    } stats;
    struct Result { size_t bytes=0; bool error=false; };
    // One cursor per host handle. Cache hits do not move the FILE stream.
    // The caller must reset it if any other operation repositions that stream.
    struct Cursor { uint64_t offset=0; bool valid=false; };
    void Configure(size_t bytes) {
        pages_.clear();order_.clear();files_.clear();sizes_.clear();
        budget_=bytes/kPage*kPage;stats={};
    }
    size_t ResidentBytes() const { return pages_.size()*kPage; }
    size_t BudgetBytes() const { return budget_; }
    uint64_t Bind(FILE* fp,const char* path) {
        if(!budget_||!fp||!path) return 0;
        struct stat st{};
        if(fstat(fileno(fp),&st)||!S_ISREG(st.st_mode)||st.st_size<0) return 0;
        auto& file=files_[pathKey(path)];
        if(file.id&&(file.size!=(uint64_t)st.st_size||file.modified!=(int64_t)st.st_mtime||
                     file.changed!=(int64_t)st.st_ctime||file.inode!=(uint64_t)st.st_ino)) {
            drop(file.id);file.id=0;
        }
        if(!file.id) file.id=++serial_;
        file.size=(uint64_t)st.st_size;file.modified=st.st_mtime;
        file.changed=st.st_ctime;file.inode=st.st_ino;sizes_[file.id]=file.size;
        return file.id;
    }
    void Invalidate(const char* path) {
        auto it=files_.find(pathKey(path));
        if(it!=files_.end()) { drop(it->second.id);files_.erase(it); }
    }
    Result Read(FILE* fp,uint64_t id,uint64_t offset,void* dst,size_t bytes,Cursor* cursor=nullptr) {
        ++stats.reads;
        if(!fp||offset>(uint64_t)std::numeric_limits<long>::max()) return {0,true};
        if(!bytes) return {};
        const auto size=sizes_.find(id);
        const size_t wanted=size!=sizes_.end()?
            (offset>=size->second?0:(size_t)std::min<uint64_t>(bytes,size->second-offset)):bytes;
        // Writable/unbound handles retain the original single seek/read contract.
        // Only bound immutable game files can reuse bytes or a tracked cursor.
        if(size==sizes_.end()) {
            ++stats.diskReads;++stats.seeks;
            if(cursor)cursor->valid=false;
            if(std::fseek(fp,(long)offset,SEEK_SET))return {0,true};
            const size_t got=std::fread(dst,1,bytes,fp);stats.diskBytes+=got;
            return {got,std::ferror(fp)!=0};
        }
        size_t done=0,cached=0;bool disk=false;
        auto* out=(uint8_t*)dst;
        while(done<wanted) {
            const uint64_t at=offset+done;
            const size_t lo=(size_t)(at%kPage);
            auto found=pages_.find({id,at/kPage});
            const size_t end=found!=pages_.end()?found->second.CachedEnd(lo):lo;
            if(end>lo) {
                const size_t n=std::min(wanted-done,end-lo);
                std::memcpy(out+done,found->second.data.get()+lo,n);touch(found->second);
                cached+=n;done+=n;stats.hitBytes+=n;continue;
            }
            // Coalesce the contiguous missing span up to the next retained byte.
            // Never read extra data or compare entire buffers to validate a hit.
            uint64_t next=offset+wanted,scan=at;
            while(scan<next) {
                auto page=pages_.find({id,scan/kPage});
                const uint64_t base=scan/kPage*kPage;
                const size_t start=page!=pages_.end()?page->second.NextStart((size_t)(scan%kPage)):kPage;
                if(start<kPage) {
                    next=std::min(next,base+start);break;
                }
                scan=std::min(next,base+kPage);
            }
            const size_t request=(size_t)(next-at);
            // The current byte is known missing, so progress must be nonzero.
            if(!request){if(cursor)cursor->valid=false;return {done,true};}
            ++stats.diskReads;disk=true;
            if(cursor&&cursor->valid&&cursor->offset==at)++stats.seeksAvoided;
            else {
                ++stats.seeks;
                if(std::fseek(fp,(long)at,SEEK_SET)){if(cursor)cursor->valid=false;return {done,true};}
            }
            const size_t got=std::fread(out+done,1,request,fp);
            const bool error=std::ferror(fp)!=0;stats.diskBytes+=got;
            if(cursor){cursor->offset=at+got;cursor->valid=!error;}
            if(!error)observe(id,at,out+done,got);
            done+=got;
            if(error)return {done,true};
            if(got<request)break;
        }
        if(!disk)++stats.hitReads;
        else if(cached)++stats.partialReads;
        return {done,false};
    }
};
}
