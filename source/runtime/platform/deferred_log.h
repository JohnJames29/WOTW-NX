#pragma once
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <sys/types.h>
#include <unistd.h>

namespace tj::platform {
// Startup writes still reach the original file. Once gameplay starts, printf,
// puts, fwrite and even fflush(stdout) only append to bounded RAM. Overflow
// retains the newest bytes without triggering filesystem work. Finish writes
// the retained tail in order and restores the original standard streams.
class DeferredLog {
    FILE* disk_=nullptr;
    FILE* stream_=nullptr;
    FILE* originalOut_=nullptr;
    FILE* originalErr_=nullptr;
    char* bytes_=nullptr;
    size_t capacity_=0,begin_=0,used_=0;
    bool deferred_=false;
    uint64_t received_=0,dropped_=0,droppedTotal_=0,checkpoints_=0;
    std::atomic_flag lock_=ATOMIC_FLAG_INIT; // printf from other threads vs. Checkpoint
    struct Guard { std::atomic_flag& f; explicit Guard(std::atomic_flag& x):f(x){while(f.test_and_set(std::memory_order_acquire)){}} ~Guard(){f.clear(std::memory_order_release);} };
    bool owned_=false;
    static ssize_t writeCookie(void* cookie,const char* data,size_t size) {
        return static_cast<DeferredLog*>(cookie)->write(data,size);
    }
    ssize_t write(const char* data,size_t size) {
        if(!deferred_) {
            const size_t n=std::fwrite(data,1,size,disk_);
            if(std::fflush(disk_)!=0||n!=size) {errno=EIO;return -1;}
            return (ssize_t)n;
        }
        Guard guard(lock_);
        received_+=size;
        if(size>=capacity_) {
            dropped_+=used_+size-capacity_;
            std::memcpy(bytes_,data+size-capacity_,capacity_);
            begin_=0;used_=capacity_;
        } else {
            const size_t overflow=used_+size>capacity_?used_+size-capacity_:0;
            begin_=(begin_+overflow)%capacity_;used_-=overflow;dropped_+=overflow;
            const size_t end=(begin_+used_)%capacity_,first=std::min(size,capacity_-end);
            std::memcpy(bytes_+end,data,first);
            if(size>first)std::memcpy(bytes_,data+first,size-first);
            used_+=size;
        }
        return (ssize_t)size;
    }
public:
    DeferredLog()=default;
    DeferredLog(const DeferredLog&)=delete;
    DeferredLog& operator=(const DeferredLog&)=delete;
    ~DeferredLog(){Finish();}
    [[gnu::noinline]] bool Attach(FILE* disk,size_t capacity=2u<<20,char* storage=nullptr) {
        if(stream_||!disk||!capacity)return false;
        char* buffer=storage?storage:new(std::nothrow) char[capacity];
        if(!buffer)return false;
        // Cookie callbacks may run during stdio setup/cleanup. Publish a valid
        // context before creating the stream, including on all failure paths.
        disk_=disk;bytes_=buffer;capacity_=capacity;owned_=!storage;
        begin_=used_=0;received_=dropped_=0;deferred_=false;
        cookie_io_functions_t io{};io.write=writeCookie;
        FILE* stream=fopencookie(this,"w",io);
        if(!stream||setvbuf(stream,nullptr,_IONBF,0)!=0){
            if(stream)std::fclose(stream);
            if(owned_)delete[] bytes_;bytes_=nullptr;owned_=false;disk_=nullptr;capacity_=0;return false;
        }
        stream_=stream;
        std::fflush(stdout);std::fflush(stderr);
        originalOut_=stdout;originalErr_=stderr;
        stdout=stream_;stderr=stream_;
        return true;
    }
    void Defer() {if(stream_)deferred_=true;}
    bool Active() const {return stream_&&deferred_;}
    size_t Capacity() const {return capacity_;}
    size_t PendingBytes() const {return used_;}
    uint64_t ReceivedBytes() const {return received_;}
    uint64_t DroppedBytes() const {return dropped_;}
    // v0.92: writes the retained RAM to the file now and keeps buffering. Used at
    // safe points (menus, HOME button, close request) so a log survives closing the
    // software from the HOME menu.
    [[gnu::noinline]] bool Checkpoint(const char* reason) {
        if(!stream_||!deferred_)return true;
        std::fflush(stream_);
        Guard guard(lock_);
        bool ok=true;
        if(dropped_) {
            ok=std::fprintf(disk_,"\n[log] RAM overflow: omitted %llu gameplay bytes before this checkpoint\n",(unsigned long long)dropped_)>=0;
            while(used_&&bytes_[begin_]!='\n'){begin_=(begin_+1)%capacity_;--used_;}
            if(used_){begin_=(begin_+1)%capacity_;--used_;}
        }
        const size_t first=std::min(used_,capacity_-begin_);
        if(first&&std::fwrite(bytes_+begin_,1,first,disk_)!=first)ok=false;
        if(used_>first&&std::fwrite(bytes_,1,used_-first,disk_)!=used_-first)ok=false;
        ++checkpoints_;
        if(std::fprintf(disk_,"[log] checkpoint %llu reason=%s savedBytes=%zu receivedBytes=%llu\n",(unsigned long long)checkpoints_,reason?reason:"",used_,(unsigned long long)received_)<0)ok=false;
        if(std::fflush(disk_)!=0)ok=false;
        droppedTotal_+=dropped_;dropped_=0;begin_=used_=0;
        return ok;
    }
    // v0.93: Checkpoint plus fsync, for the line just before an operation that can
    // end the process (system applets). Also works before gameplay deferral starts.
    [[gnu::noinline]] bool Durable(const char* reason) {
        if(!stream_)return true;
        bool ok=deferred_?Checkpoint(reason):std::fflush(stream_)==0;
        Guard guard(lock_);
        if(disk_){if(std::fflush(disk_)!=0)ok=false;if(fsync(fileno(disk_))!=0)ok=false;}
        return ok;
    }
    [[gnu::noinline]] bool Finish() {
        if(!stream_)return true;
        std::fflush(stream_);
        bool ok=true;
        if(deferred_) {
            if(dropped_) {
                ok=std::fprintf(disk_,"\n[log] RAM overflow: omitted %llu oldest gameplay bytes; retained tail follows\n",
                    (unsigned long long)dropped_)>=0;
                // Discard an initial partial line, keeping complete later lines.
                while(used_&&bytes_[begin_]!='\n'){begin_=(begin_+1)%capacity_;--used_;}
                if(used_){begin_=(begin_+1)%capacity_;--used_;}
            }
            const size_t first=std::min(used_,capacity_-begin_);
            if(first&&std::fwrite(bytes_+begin_,1,first,disk_)!=first)ok=false;
            if(used_>first&&std::fwrite(bytes_,1,used_-first,disk_)!=used_-first)ok=false;
            if(std::fprintf(disk_,"[log] RAM saved receivedBytes=%llu droppedBytes=%llu checkpoints=%llu\n",
                (unsigned long long)received_,(unsigned long long)(dropped_+droppedTotal_),(unsigned long long)checkpoints_)<0)ok=false;
        }
        if(std::fflush(disk_)!=0)ok=false;
        stdout=originalOut_;stderr=originalErr_;
        std::fclose(stream_);stream_=nullptr;disk_=nullptr;
        if(owned_)delete[] bytes_;bytes_=nullptr;owned_=false;
        capacity_=begin_=used_=0;deferred_=false;
        return ok;
    }
};
}
