// v0.94.1 host test model of the libnx / kernel pieces saltynx_overlay.cpp uses
// (tests/saltynx_tests.cpp implements them). Only the behaviour the session lifecycle
// depends on is modelled:
//  - kernel: a per-process session limit; svcConnectToNamedPort looks the port up first
//    (0xF201 if missing), then charges a session (0x10801 when the limit is reached). A
//    session's slot is released only when BOTH ends are closed (client handle closed and
//    the server closed its end; SaltyNX closes its end a configurable time after command 0
//    or after noticing the client closed).
//  - libnx sm: the service guard exactly as disassembled from libnx.a (smInitialize:
//    count++ and connect "sm:" only from 0, on failure cleanup and count--; smExit: count--
//    and close only at 0; smGetServiceSession returns the session, INVALID_HANDLE when closed).
//  - serviceDispatch / serviceDispatchInOut / serviceCreate / serviceClose as used by the
//    overlay, routed to a model SaltyNX server (commands 0, 6, 7).
#pragma once
#include <cstddef>
#include <cstdint>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
typedef u32 Result; typedef u32 Handle;
#define INVALID_HANDLE ((Handle)0)
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)

struct Service { Handle session; u32 own_handle; u32 object_id; u16 pointer_buffer_size; };
inline bool serviceIsActive(Service* s) { return s->session != INVALID_HANDLE; }

enum Permission { Perm_None = 0, Perm_R = 1, Perm_W = 2, Perm_Rw = 3 };
struct SharedMemory { Handle handle; size_t size; Permission perm; void* map_addr; };
enum LimitableResource { LimitableResource_Memory = 0, LimitableResource_Threads = 1, LimitableResource_Events = 2,
                         LimitableResource_TransferMemories = 3, LimitableResource_Sessions = 4 };
enum { InfoType_ResourceLimit = 9 };
enum { SfOutHandleAttr_None = 0, SfOutHandleAttr_HipcCopy = 1, SfOutHandleAttr_HipcMove = 2 };

Result svcConnectToNamedPort(Handle* out, const char* name);
Result svcCloseHandle(Handle h);
void svcSleepThread(s64 ns);
Result svcGetInfo(u64* out, u32 id0, Handle handle, u64 id1);
Result svcGetResourceLimitCurrentValue(s64* out, Handle reslimit, LimitableResource which);
Result svcGetResourceLimitLimitValue(s64* out, Handle reslimit, LimitableResource which);
bool envIsSyscallHinted(unsigned svc);
u64 armGetSystemTick(void);
u64 armGetSystemTickFreq(void);

Result smInitialize(void);
void smExit(void);
Service* smGetServiceSession(void);

void serviceCreate(Service* s, Handle h);
void serviceClose(Service* s);

struct MockDispatch { bool in_send_pid = false; int out_handle_attrs[8] = {}; Handle* out_handles = nullptr; };
Result mockDispatch(Service* s, u32 id, const void* in, size_t inSize, void* out, size_t outSize, const MockDispatch& p);
#define serviceDispatch(s, id, ...) mockDispatch((s), (id), nullptr, 0, nullptr, 0, MockDispatch{__VA_ARGS__})
#define serviceDispatchInOut(s, id, in, out, ...) \
    ([&]() { const auto mockIn_ = (in); return mockDispatch((s), (id), &mockIn_, sizeof mockIn_, &(out), sizeof(out), MockDispatch{__VA_ARGS__}); }())

void shmemLoadRemote(SharedMemory* s, Handle handle, size_t size, Permission perm);
Result shmemMap(SharedMemory* s);
void* shmemGetAddr(SharedMemory* s);
Result shmemClose(SharedMemory* s);
