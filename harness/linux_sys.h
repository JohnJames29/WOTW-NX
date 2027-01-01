// WOTW-NX deterministic host harness: raw AArch64 Linux system calls.
// The harness links the production engine/runtime with devkitA64's newlib and
// runs the resulting static AArch64 ELF under qemu-aarch64 user mode. Only this
// file talks to the (emulated) Linux kernel.
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    LSYS_getcwd = 17, LSYS_mkdirat = 34, LSYS_unlinkat = 35, LSYS_renameat = 38,
    LSYS_ftruncate = 46, LSYS_openat = 56, LSYS_close = 57, LSYS_getdents64 = 61,
    LSYS_lseek = 62, LSYS_read = 63, LSYS_write = 64, LSYS_newfstatat = 79,
    LSYS_fstat = 80, LSYS_fsync = 82, LSYS_exit = 93, LSYS_exit_group = 94,
    LSYS_set_tid_address = 96, LSYS_futex = 98, LSYS_nanosleep = 101,
    LSYS_clock_gettime = 113, LSYS_sched_yield = 124, LSYS_kill = 129,
    LSYS_tgkill = 131, LSYS_getpid = 172, LSYS_gettid = 178, LSYS_munmap = 215,
    LSYS_clone = 220, LSYS_mmap = 222, LSYS_mprotect = 226, LSYS_madvise = 233,
};

static inline long lsys6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ __volatile__("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
static inline long lsys0(long n) { return lsys6(n, 0, 0, 0, 0, 0, 0); }
static inline long lsys1(long n, long a) { return lsys6(n, a, 0, 0, 0, 0, 0); }
static inline long lsys2(long n, long a, long b) { return lsys6(n, a, b, 0, 0, 0, 0); }
static inline long lsys3(long n, long a, long b, long c) { return lsys6(n, a, b, c, 0, 0, 0); }
static inline long lsys4(long n, long a, long b, long c, long d) { return lsys6(n, a, b, c, d, 0, 0); }

#define LAT_FDCWD (-100)
// Linux AArch64 open flags (asm-generic values used by arm64).
#define L_O_RDONLY 0
#define L_O_WRONLY 1
#define L_O_RDWR 2
#define L_O_CREAT 0100
#define L_O_EXCL 0200
#define L_O_TRUNC 01000
#define L_O_APPEND 02000
#define L_O_DIRECTORY 040000
#define L_O_CLOEXEC 02000000

#define L_PROT_READ 1
#define L_PROT_WRITE 2
#define L_PROT_EXEC 4
#define L_MAP_PRIVATE 2
#define L_MAP_ANONYMOUS 0x20
#define L_MAP_NORESERVE 0x4000

#define L_FUTEX_WAIT 0
#define L_FUTEX_WAKE 1
#define L_FUTEX_PRIVATE 128

struct lstat_kernel {          // struct stat for asm-generic (arm64)
    uint64_t st_dev, st_ino;
    uint32_t st_mode, st_nlink, st_uid, st_gid;
    uint64_t st_rdev, pad1;
    int64_t st_size;
    int32_t st_blksize, pad2;
    int64_t st_blocks;
    int64_t st_atime_, st_atime_nsec, st_mtime_, st_mtime_nsec, st_ctime_, st_ctime_nsec;
    uint32_t unused[2];
};

struct ltimespec { int64_t tv_sec; int64_t tv_nsec; };

static inline void* lsys_mmap(void* addr, size_t len, int prot, int flags) {
    long r = lsys6(LSYS_mmap, (long)addr, (long)len, prot, flags, -1, 0);
    if (r < 0 && r > -4096) return (void*)0;
    return (void*)r;
}
static inline void lsys_write_all(int fd, const void* p, size_t n) {
    const char* c = (const char*)p;
    while (n) { long w = lsys3(LSYS_write, fd, (long)c, (long)n); if (w <= 0) return; c += w; n -= (size_t)w; }
}
static inline void lsys_puts(const char* s) { size_t n = 0; while (s[n]) ++n; lsys_write_all(2, s, n); }
static inline void lsys_exit(int code) { lsys1(LSYS_exit_group, code); for (;;) {} }

#ifdef __cplusplus
}
#endif
