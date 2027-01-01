// WOTW-NX harness: devkitA64 newlib system layer on top of AArch64 Linux syscalls.
// Provides the libsysbase hooks libnx normally supplies on Horizon: devoptab for
// "sdmc:" (mapped onto a host directory), reentrancy, futex locks, virtual time,
// threads and the process heap.
#include <errno.h>
#include <fcntl.h>
#include <reent.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/lock.h>
#include <time.h>
#include <stdatomic.h>
#include "linux_sys.h"
#include "harness.h"
#include <strings.h>

char harness_sdmc_root[1024] = "/tmp/wotw-sdmc";
extern char* fake_heap_start;
extern char* fake_heap_end;

// ------------------------------------------------------------------ path mapping
// FAT/exFAT on the Switch is case-insensitive; Linux is not. Resolve every
// missing component by a case-insensitive directory scan (results are cached).
static int exists_host(const char* p) {
    struct lstat_kernel k; return lsys4(LSYS_newfstatat, LAT_FDCWD, (long)p, (long)&k, 0) == 0;
}
#define CI_CACHE 512
static struct { char key[700]; char val[700]; } g_ci[CI_CACHE]; static unsigned g_ciNext;
static volatile uint32_t g_ciLock;
static int resolve_ci(char* path, size_t cap) {
    if (exists_host(path)) return 0;
    harness_lock(&g_ciLock);
    for (unsigned i = 0; i < CI_CACHE; ++i) if (g_ci[i].key[0] && !strcmp(g_ci[i].key, path)) {
        snprintf(path, cap, "%s", g_ci[i].val); harness_unlock(&g_ciLock); return 0; }
    char original[700]; snprintf(original, sizeof original, "%s", path);
    char out[700]; size_t rootLen = strlen(harness_sdmc_root);
    if (strncmp(path, harness_sdmc_root, rootLen)) { harness_unlock(&g_ciLock); return -1; }
    snprintf(out, sizeof out, "%s", harness_sdmc_root);
    const char* p = path + rootLen;
    while (*p) {
        while (*p == '/') ++p; if (!*p) break;
        const char* e = strchr(p, '/'); size_t n = e ? (size_t)(e - p) : strlen(p);
        char comp[256]; if (n >= sizeof comp) { harness_unlock(&g_ciLock); return -1; }
        memcpy(comp, p, n); comp[n] = 0;
        char trial[700]; snprintf(trial, sizeof trial, "%s/%s", out, comp);
        if (!exists_host(trial)) {
            long fd = lsys4(LSYS_openat, LAT_FDCWD, (long)out, L_O_RDONLY | L_O_DIRECTORY | L_O_CLOEXEC, 0);
            int found = 0;
            if (fd >= 0) {
                char buf[4096]; long got;
                while (!found && (got = lsys3(LSYS_getdents64, fd, (long)buf, sizeof buf)) > 0) {
                    for (long off = 0; off < got;) {
                        uint16_t rl; memcpy(&rl, buf + off + 16, 2); const char* nm = buf + off + 19;
                        if (!strcasecmp(nm, comp)) { snprintf(trial, sizeof trial, "%s/%s", out, nm); found = 1; break; }
                        off += rl;
                    }
                }
                lsys1(LSYS_close, fd);
            }
            if (!found) {   // keep the resolved prefix; the rest is created as named
                snprintf(trial, sizeof trial, "%s/%s", out, p);
                snprintf(path, cap, "%s", trial); harness_unlock(&g_ciLock); return -1;
            }
        }
        snprintf(out, sizeof out, "%s", trial);
        p += n;
    }
    snprintf(path, cap, "%s", out);
    unsigned slot = g_ciNext++ % CI_CACHE;
    snprintf(g_ci[slot].key, sizeof g_ci[slot].key, "%s", original); snprintf(g_ci[slot].val, sizeof g_ci[slot].val, "%s", out);
    harness_unlock(&g_ciLock);
    return 0;
}
static int map_path(const char* path, char* out, size_t cap) {
    // "sdmc:/..." is the emulated SD card; anything else is a host path (harness I/O).
    int n;
    if (!strncmp(path, "sdmc:", 5)) {
        const char* p = path + 5;
        n = snprintf(out, cap, "%s%s%s", harness_sdmc_root, *p == '/' ? "" : "/", p);
        if (n > 0 && (size_t)n < cap) resolve_ci(out, cap);   // leave unresolved names for creation
    } else n = snprintf(out, cap, "%s", path);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static int lflags(int f) {
    int r = 0;
    switch (f & O_ACCMODE) { case O_WRONLY: r = L_O_WRONLY; break; case O_RDWR: r = L_O_RDWR; break; default: r = L_O_RDONLY; }
    if (f & O_CREAT) r |= L_O_CREAT;
    if (f & O_TRUNC) r |= L_O_TRUNC;
    if (f & O_EXCL) r |= L_O_EXCL;
    if (f & O_APPEND) r |= L_O_APPEND;
    if (f & O_DIRECTORY) r |= L_O_DIRECTORY;
    return r | L_O_CLOEXEC;
}

static void conv_stat(const struct lstat_kernel* k, struct stat* st) {
    memset(st, 0, sizeof *st);
    st->st_dev = (dev_t)k->st_dev; st->st_ino = (ino_t)k->st_ino; st->st_mode = k->st_mode;
    st->st_nlink = k->st_nlink; st->st_size = k->st_size; st->st_blksize = k->st_blksize;
    st->st_blocks = k->st_blocks;
    st->st_atim.tv_sec = k->st_atime_; st->st_mtim.tv_sec = k->st_mtime_; st->st_ctim.tv_sec = k->st_ctime_;
}

typedef struct { int fd; } hfile;
typedef struct { int fd; int pos, len; char buf[4096]; } hdir;

static int h_open(struct _reent* r, void* fs, const char* path, int flags, int mode) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return -1; }
    long fd = lsys4(LSYS_openat, LAT_FDCWD, (long)host, lflags(flags), mode ? mode : 0644);
    if (fd < 0) { r->_errno = (int)-fd; return -1; }
    ((hfile*)fs)->fd = (int)fd; return 0;
}
static int h_close(struct _reent* r, void* fd) { long e = lsys1(LSYS_close, ((hfile*)fd)->fd); if (e < 0) { r->_errno = (int)-e; return -1; } return 0; }
static ssize_t h_write(struct _reent* r, void* fd, const char* p, size_t n) {
    long w = lsys3(LSYS_write, ((hfile*)fd)->fd, (long)p, (long)n); if (w < 0) { r->_errno = (int)-w; return -1; } return w;
}
static ssize_t h_read(struct _reent* r, void* fd, char* p, size_t n) {
    long w = lsys3(LSYS_read, ((hfile*)fd)->fd, (long)p, (long)n); if (w < 0) { r->_errno = (int)-w; return -1; } return w;
}
static off_t h_seek(struct _reent* r, void* fd, off_t pos, int dir) {
    long w = lsys3(LSYS_lseek, ((hfile*)fd)->fd, (long)pos, dir); if (w < 0) { r->_errno = (int)-w; return -1; } return w;
}
static int h_fstat(struct _reent* r, void* fd, struct stat* st) {
    struct lstat_kernel k; long e = lsys2(LSYS_fstat, ((hfile*)fd)->fd, (long)&k); if (e < 0) { r->_errno = (int)-e; return -1; }
    conv_stat(&k, st); return 0;
}
static int h_stat(struct _reent* r, const char* path, struct stat* st) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return -1; }
    struct lstat_kernel k; long e = lsys4(LSYS_newfstatat, LAT_FDCWD, (long)host, (long)&k, 0); if (e < 0) { r->_errno = (int)-e; return -1; }
    conv_stat(&k, st); return 0;
}
static int h_unlink(struct _reent* r, const char* path) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return -1; }
    long e = lsys3(LSYS_unlinkat, LAT_FDCWD, (long)host, 0); if (e < 0) { r->_errno = (int)-e; return -1; } return 0;
}
static int h_rmdir(struct _reent* r, const char* path) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return -1; }
    long e = lsys3(LSYS_unlinkat, LAT_FDCWD, (long)host, 0x200); if (e < 0) { r->_errno = (int)-e; return -1; } return 0;
}
static int h_rename(struct _reent* r, const char* a, const char* b) {
    char ha[1400], hb[1400]; if (map_path(a, ha, sizeof ha) || map_path(b, hb, sizeof hb)) { r->_errno = ENAMETOOLONG; return -1; }
    long e = lsys4(LSYS_renameat, LAT_FDCWD, (long)ha, LAT_FDCWD, (long)hb); if (e < 0) { r->_errno = (int)-e; return -1; } return 0;
}
static int h_mkdir(struct _reent* r, const char* path, int mode) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return -1; }
    long e = lsys3(LSYS_mkdirat, LAT_FDCWD, (long)host, mode ? mode : 0755); if (e < 0) { r->_errno = (int)-e; return -1; } return 0;
}
static int h_ftruncate(struct _reent* r, void* fd, off_t len) {
    long e = lsys2(LSYS_ftruncate, ((hfile*)fd)->fd, (long)len); if (e < 0) { r->_errno = (int)-e; return -1; } return 0;
}
static int h_fsync(struct _reent* r, void* fd) { long e = lsys1(LSYS_fsync, ((hfile*)fd)->fd); if (e < 0) { r->_errno = (int)-e; return -1; } return 0; }

static DIR_ITER* h_diropen(struct _reent* r, DIR_ITER* it, const char* path) {
    char host[1400]; if (map_path(path, host, sizeof host)) { r->_errno = ENAMETOOLONG; return NULL; }
    long fd = lsys4(LSYS_openat, LAT_FDCWD, (long)host, L_O_RDONLY | L_O_DIRECTORY | L_O_CLOEXEC, 0);
    if (fd < 0) { r->_errno = (int)-fd; return NULL; }
    hdir* d = (hdir*)it->dirStruct; d->fd = (int)fd; d->pos = d->len = 0; return it;
}
static int h_dirreset(struct _reent* r, DIR_ITER* it) {
    hdir* d = (hdir*)it->dirStruct; lsys3(LSYS_lseek, d->fd, 0, 0); d->pos = d->len = 0; (void)r; return 0;
}
static int h_dirnext(struct _reent* r, DIR_ITER* it, char* name, struct stat* st) {
    hdir* d = (hdir*)it->dirStruct;
    for (;;) {
        if (d->pos >= d->len) {
            long n = lsys3(LSYS_getdents64, d->fd, (long)d->buf, sizeof d->buf);
            if (n <= 0) { r->_errno = ENOENT; return -1; }
            d->len = (int)n; d->pos = 0;
        }
        const char* e = d->buf + d->pos;
        uint16_t reclen; memcpy(&reclen, e + 16, 2);
        uint8_t type = (uint8_t)e[18];
        const char* nm = e + 19;
        d->pos += reclen;
        if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue;
        // newlib passes a NAME_MAX+1 (256) byte buffer; strncpy pads, so never exceed it.
        strncpy(name, nm, 255); name[255] = 0;
        if (st) { memset(st, 0, sizeof *st); st->st_mode = type == 4 ? S_IFDIR : S_IFREG; }
        return 0;
    }
}
static int h_dirclose(struct _reent* r, DIR_ITER* it) { hdir* d = (hdir*)it->dirStruct; lsys1(LSYS_close, d->fd); (void)r; return 0; }

static const devoptab_t g_sdmc = {
    .name = "sdmc", .structSize = sizeof(hfile),
    .open_r = h_open, .close_r = h_close, .write_r = h_write, .read_r = h_read, .seek_r = h_seek,
    .fstat_r = h_fstat, .stat_r = h_stat, .unlink_r = h_unlink, .rename_r = h_rename, .mkdir_r = h_mkdir,
    .dirStateSize = sizeof(hdir), .diropen_r = h_diropen, .dirreset_r = h_dirreset, .dirnext_r = h_dirnext,
    .dirclose_r = h_dirclose, .ftruncate_r = h_ftruncate, .fsync_r = h_fsync, .rmdir_r = h_rmdir, .lstat_r = h_stat,
};
static ssize_t con_write(struct _reent* r, void* fd, const char* p, size_t n) { (void)r; (void)fd; lsys_write_all(1, p, n); return (ssize_t)n; }
static ssize_t err_write(struct _reent* r, void* fd, const char* p, size_t n) { (void)r; (void)fd; lsys_write_all(2, p, n); return (ssize_t)n; }
static const devoptab_t g_stdout = { .name = "stdout", .write_r = con_write };
static const devoptab_t g_stderr = { .name = "stderr", .write_r = err_write };

// ------------------------------------------------------------------ futex locks
static inline long futex_wait(volatile uint32_t* a, uint32_t v) { return lsys6(LSYS_futex, (long)a, L_FUTEX_WAIT | L_FUTEX_PRIVATE, v, 0, 0, 0); }
static inline long futex_wake(volatile uint32_t* a, int n) { return lsys6(LSYS_futex, (long)a, L_FUTEX_WAKE | L_FUTEX_PRIVATE, n, 0, 0, 0); }

void harness_lock(volatile uint32_t* l) {
    uint32_t c = 0;
    if (__atomic_compare_exchange_n(l, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    if (c != 2) c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE);
    while (c != 0) { futex_wait(l, 2); c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE); }
}
int harness_trylock(volatile uint32_t* l) { uint32_t c = 0; return __atomic_compare_exchange_n(l, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED); }
void harness_unlock(volatile uint32_t* l) {
    if (__atomic_fetch_sub(l, 1, __ATOMIC_RELEASE) != 1) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); futex_wake(l, 1); }
}
uint32_t harness_tid(void) { return (uint32_t)lsys0(LSYS_gettid); }

void __syscall_lock_init(_LOCK_T* l) { *l = 0; }
void __syscall_lock_acquire(_LOCK_T* l) { harness_lock(l); }
int __syscall_lock_try_acquire(_LOCK_T* l) { return harness_trylock(l) ? 0 : 1; }
void __syscall_lock_release(_LOCK_T* l) { harness_unlock(l); }
void __syscall_lock_close(_LOCK_T* l) { (void)l; }
void __syscall_lock_init_recursive(_LOCK_RECURSIVE_T* l) { l->lock = 0; l->counter = 0; }
static volatile uint32_t g_recursive_owner_dummy;
void __syscall_lock_acquire_recursive(_LOCK_RECURSIVE_T* l) {
    // Owner tid stored in the high bits of counter: counter = (tid<<8)|depth.
    uint32_t tid = harness_tid();
    if ((l->counter >> 8) == tid && (l->counter & 255)) { ++l->counter; return; }
    harness_lock(&l->lock); l->counter = (tid << 8) | 1;
}
int __syscall_lock_try_acquire_recursive(_LOCK_RECURSIVE_T* l) {
    uint32_t tid = harness_tid();
    if ((l->counter >> 8) == tid && (l->counter & 255)) { ++l->counter; return 0; }
    if (!harness_trylock(&l->lock)) return 1;
    l->counter = (tid << 8) | 1; return 0;
}
void __syscall_lock_release_recursive(_LOCK_RECURSIVE_T* l) {
    if (--l->counter & 255) return;
    l->counter = 0; harness_unlock(&l->lock);
}
void __syscall_lock_close_recursive(_LOCK_RECURSIVE_T* l) { (void)l; }
static _LOCK_RECURSIVE_T g_malloc_lock;
void __syscall_malloc_lock(struct _reent* r) { (void)r; __syscall_lock_acquire_recursive(&g_malloc_lock); }
void __syscall_malloc_unlock(struct _reent* r) { (void)r; __syscall_lock_release_recursive(&g_malloc_lock); }

int __syscall_cond_signal(_COND_T* c) { __atomic_fetch_add(c, 1, __ATOMIC_RELEASE); futex_wake(c, 1); return 0; }
int __syscall_cond_broadcast(_COND_T* c) { __atomic_fetch_add(c, 1, __ATOMIC_RELEASE); futex_wake(c, 0x7fffffff); return 0; }
int __syscall_cond_wait(_COND_T* c, _LOCK_T* l, uint64_t timeout) {
    uint32_t seq = __atomic_load_n(c, __ATOMIC_ACQUIRE);
    harness_unlock(l);
    if (timeout == UINT64_MAX) futex_wait(c, seq);
    else { struct ltimespec ts = { (int64_t)(timeout / 1000000000ull), (int64_t)(timeout % 1000000000ull) };
           lsys6(LSYS_futex, (long)c, L_FUTEX_WAIT | L_FUTEX_PRIVATE, seq, (long)&ts, 0, 0); }
    harness_lock(l); return 0;
}

// ------------------------------------------------------------------ reentrancy / threads
// Thread control blocks live behind TPIDR_EL0; the main thread uses _impure_ptr.
typedef struct harness_tcb { struct _reent* reent; void* self; } harness_tcb;
struct _reent* __syscall_getreent(void) {
    harness_tcb* t; __asm__("mrs %0, tpidr_el0" : "=r"(t));
    return t ? t->reent : _impure_ptr;
}
void harness_set_thread_tcb(void* tcb) { __asm__ __volatile__("msr tpidr_el0, %0" :: "r"(tcb)); }

// ------------------------------------------------------------------ time
// Virtual time keeps the guest and host runtime fully deterministic. The
// harness advances it explicitly at presentation; reads advance it by one tick.
volatile uint64_t harness_virtual_ticks = 19200000ull;   // 1 s after boot
uint64_t __harness_tick(void) { return __atomic_add_fetch(&harness_virtual_ticks, 1, __ATOMIC_RELAXED); }
void harness_advance_ns(uint64_t ns) { __atomic_add_fetch(&harness_virtual_ticks, ns * 12 / 625, __ATOMIC_RELAXED); }
uint64_t harness_real_ns(void) {
    struct ltimespec ts; lsys2(LSYS_clock_gettime, 1, (long)&ts); return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
int __syscall_clock_gettime(clockid_t id, struct timespec* tp) {
    (void)id; uint64_t t = __harness_tick(); uint64_t ns = t * 625 / 12;
    tp->tv_sec = (time_t)(1790000000ull + ns / 1000000000ull); tp->tv_nsec = (long)(ns % 1000000000ull); return 0;
}
int __syscall_gettod_r(struct _reent* r, struct timeval* tv, struct timezone* tz) {
    (void)r; (void)tz; struct timespec ts; __syscall_clock_gettime(0, &ts); tv->tv_sec = ts.tv_sec; tv->tv_usec = ts.tv_nsec / 1000; return 0;
}
int __syscall_nanosleep(const struct timespec* req, struct timespec* rem) {
    if (rem) { rem->tv_sec = 0; rem->tv_nsec = 0; }
    harness_advance_ns((uint64_t)req->tv_sec * 1000000000ull + (uint64_t)req->tv_nsec);
    lsys0(LSYS_sched_yield); return 0;
}
void __syscall_exit(int rc) { lsys_exit(rc); }
void __syscall_abort(void) { lsys_puts("[harness] abort()\n"); lsys_exit(134); }

// ------------------------------------------------------------------ process entry
extern void __libc_init_array(void);
extern int harness_main(int argc, char** argv);
static char* g_heap; static size_t g_heap_size = (size_t)2560 << 20;   // 2.5 GiB like the Switch application pool

void harness_entry(long* sp) {
    int argc = (int)sp[0];
    char** argv = (char**)(sp + 1);
    { extern char** environ; environ = argv + argc + 1; }   // host environment (qemu passes it through)
    g_heap = (char*)lsys_mmap(0, g_heap_size, L_PROT_READ | L_PROT_WRITE, L_MAP_PRIVATE | L_MAP_ANONYMOUS | L_MAP_NORESERVE);
    if (!g_heap) { lsys_puts("[harness] heap mmap failed\n"); lsys_exit(70); }
    fake_heap_start = g_heap; fake_heap_end = g_heap + g_heap_size;
    harness_set_thread_tcb(0);
    devoptab_list[STD_OUT] = &g_stdout;
    devoptab_list[STD_ERR] = &g_stderr;
    int dev = AddDevice(&g_sdmc);
    if (dev >= 0) setDefaultDevice(dev);
    __libc_init_array();
    setvbuf(stdout, NULL, _IONBF, 0);
    int rc = harness_main(argc, argv);
    fflush(NULL);
    lsys_exit(rc);
}

// newlib's __libc_init_array/__libc_fini_array call these; the harness has no .init code.
void _init(void) {}
void _fini(void) {}
void* __dso_handle = 0;
