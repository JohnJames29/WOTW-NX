/*
 * WOTW-NX qemu TCG plugin: deterministic per-symbol instruction counts.
 *
 * Attribution is by translation block start address: each TB adds its instruction
 * count to the per-vCPU counter of the ELF symbol containing it. Addresses outside
 * the ELF text (the x86->ARM64 JIT code cache) are counted as "[jit-code]".
 * Every execution of the TB that starts at harness_on_present marks a frame
 * boundary; the plugin snapshots counters at frames `from` and `to` and reports
 * the per-symbol difference (vCPU 0 = main thread, others = worker threads).
 * Per-frame main-thread totals are written to `frames=<file>` when given.
 *
 * args: syms=<file of "start size name">, out=<report>, from=<frame>, to=<frame>, frames=<csv>
 */
#include <glib.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define MAXV 8
typedef struct { uint64_t start, end; char* name; } Sym;
static Sym* syms; static int nsyms; static int jitIndex, unknownIndex;
static uint64_t textLo = ~0ull, textHi = 0, presentPc = 0;
static struct qemu_plugin_scoreboard* score;
static size_t elemSize;
static uint64_t frame = 0, from = 600, to = 900;
static uint64_t* snapFrom; static uint64_t* snapTo;
static char outPath[512] = "wotwprof.txt", framesPath[512] = "";
static FILE* framesFile;
static uint64_t lastFrameTotal[MAXV], lastFrameJit[MAXV];
/* JIT code attribution: per translation-block start PC, executed insns and executions. */
#define JSLOTS (1u << 20)
static struct qemu_plugin_scoreboard* jscore;
static uint64_t* jpcs; static uint32_t jused; static GMutex jlock;
static uint64_t* jsnapFrom; static uint64_t* jsnapTo;
static char jitPath[512] = "", nativePath[512] = "";
static uint32_t jslot(uint64_t pc) {
    uint32_t h = (uint32_t)((pc >> 2) * 2654435761u) & (JSLOTS - 1);
    g_mutex_lock(&jlock);
    for (;;) {
        if (jpcs[h] == pc) break;
        if (!jpcs[h]) { if (jused >= JSLOTS / 2) { h = JSLOTS - 1; break; } jpcs[h] = pc; ++jused; break; }
        h = (h + 1) & (JSLOTS - 1);
    }
    g_mutex_unlock(&jlock);
    return h;
}

static int cmpSym(const void* a, const void* b) {
    const Sym* x = a; const Sym* y = b; return x->start < y->start ? -1 : x->start > y->start;
}
static int findSym(uint64_t pc) {
    if (pc < textLo || pc >= textHi) return jitIndex;
    int lo = 0, hi = nsyms - 1, best = -1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (syms[m].start <= pc) { best = m; lo = m + 1; } else hi = m - 1; }
    if (best >= 0 && pc < syms[best].end) return best;
    return unknownIndex;
}
static uint64_t* counters(unsigned vcpu) { return (uint64_t*)qemu_plugin_scoreboard_find(score, vcpu); }

static void snapshot(uint64_t* dst) {
    int nv = qemu_plugin_num_vcpus(); if (nv > MAXV) nv = MAXV;
    memset(dst, 0, elemSize * MAXV);
    for (int v = 0; v < nv; ++v) memcpy((char*)dst + elemSize * v, counters(v), elemSize);
}

static void on_present(unsigned int vcpu, void* udata) {
    (void)udata; ++frame;
    if (frame == from) { snapshot(snapFrom); if (jscore) memcpy(jsnapFrom, qemu_plugin_scoreboard_find(jscore, 0), (size_t)JSLOTS * 16); }
    if (frame == to) { snapshot(snapTo); if (jscore) memcpy(jsnapTo, qemu_plugin_scoreboard_find(jscore, 0), (size_t)JSLOTS * 16); }
    if (framesFile) {
        int nv = qemu_plugin_num_vcpus(); if (nv > MAXV) nv = MAXV;
        fprintf(framesFile, "%" PRIu64, frame);
        for (int v = 0; v < nv; ++v) {
            uint64_t* c = counters(v); uint64_t total = 0;
            for (int i = 0; i < nsyms + 2; ++i) total += c[i];
            fprintf(framesFile, ",%" PRIu64 ",%" PRIu64, total - lastFrameTotal[v], c[jitIndex] - lastFrameJit[v]);
            lastFrameTotal[v] = total; lastFrameJit[v] = c[jitIndex];
        }
        fputc('\n', framesFile);
    }
    (void)vcpu;
}

static void vcpu_tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb* tb) {
    (void)id;
    uint64_t pc = qemu_plugin_tb_vaddr(tb);
    size_t n = qemu_plugin_tb_n_insns(tb);
    int s = findSym(pc);
    qemu_plugin_u64 entry = { score, (size_t)s * 8 };
    qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(tb, QEMU_PLUGIN_INLINE_ADD_U64, entry, n);
    if (jscore && (s == jitIndex || nativePath[0])) {
        uint32_t slot = jslot(pc);
        qemu_plugin_u64 ji = { jscore, (size_t)slot * 16 }, jx = { jscore, (size_t)slot * 16 + 8 };
        qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(tb, QEMU_PLUGIN_INLINE_ADD_U64, ji, n);
        qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(tb, QEMU_PLUGIN_INLINE_ADD_U64, jx, 1);
    }
    if (pc == presentPc && presentPc)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, on_present, QEMU_PLUGIN_CB_NO_REGS, NULL);
}

typedef struct { int idx; uint64_t count; } Row;
static int cmpRow(const void* a, const void* b) {
    const Row* x = a; const Row* y = b; return x->count > y->count ? -1 : x->count < y->count;
}
static void report(FILE* f, const uint64_t* a, const uint64_t* b, uint64_t frames) {
    int nv = qemu_plugin_num_vcpus(); if (nv > MAXV) nv = MAXV;
    int total = nsyms + 2;
    for (int v = 0; v < nv; ++v) {
        const uint64_t* ca = (const uint64_t*)((const char*)a + elemSize * v);
        const uint64_t* cb = (const uint64_t*)((const char*)b + elemSize * v);
        Row* rows = calloc(total, sizeof(Row)); uint64_t sum = 0; int n = 0;
        for (int i = 0; i < total; ++i) { uint64_t d = cb[i] - ca[i]; if (d) { rows[n].idx = i; rows[n].count = d; ++n; sum += d; } }
        if (!sum) { free(rows); continue; }
        qsort(rows, n, sizeof(Row), cmpRow);
        fprintf(f, "== vcpu %d: %" PRIu64 " insns over %" PRIu64 " frames (%.1f k/frame)\n", v, sum, frames, frames ? sum / 1000.0 / frames : 0.0);
        for (int i = 0; i < n && i < 400; ++i) {
            const char* name = rows[i].idx == jitIndex ? "[jit-code]" : rows[i].idx == unknownIndex ? "[unknown]" : syms[rows[i].idx].name;
            fprintf(f, "%14" PRIu64 " %6.2f%% %10.1f/f  %s\n", rows[i].count, 100.0 * rows[i].count / sum,
                    frames ? (double)rows[i].count / frames : 0.0, name);
        }
        free(rows);
    }
}

static void plugin_exit(qemu_plugin_id_t id, void* p) {
    (void)id; (void)p;
    FILE* f = fopen(outPath, "w"); if (!f) return;
    if (frame >= to) report(f, snapFrom, snapTo, to - from);
    else {
        // Run ended early: report everything since `from` (or since start).
        uint64_t* end = calloc(MAXV, elemSize); snapshot(end);
        if (frame >= from) report(f, snapFrom, end, frame - from);
        else { uint64_t* zero = calloc(MAXV, elemSize); report(f, zero, end, frame); free(zero); }
        free(end);
    }
    fprintf(f, "frames=%" PRIu64 "\n", frame);
    fclose(f);
    if (jscore && jitPath[0] && frame >= to) {
        FILE* jf = fopen(jitPath, "w");
        if (jf) {
            for (uint32_t i = 0; i < JSLOTS; ++i) {
                uint64_t di = jsnapTo[2 * i] - jsnapFrom[2 * i], dx = jsnapTo[2 * i + 1] - jsnapFrom[2 * i + 1];
                if (jpcs[i] && di && (jpcs[i] < textLo || jpcs[i] >= textHi)) fprintf(jf, "%" PRIx64 " %" PRIu64 " %" PRIu64 "\n", jpcs[i], di, dx);
            }
            fclose(jf);
        }
        FILE* nf = nativePath[0] ? fopen(nativePath, "w") : NULL;
        if (nf) {
            for (uint32_t i = 0; i < JSLOTS; ++i) {
                uint64_t di = jsnapTo[2 * i] - jsnapFrom[2 * i], dx = jsnapTo[2 * i + 1] - jsnapFrom[2 * i + 1];
                if (jpcs[i] && di && jpcs[i] >= textLo && jpcs[i] < textHi) fprintf(nf, "%" PRIx64 " %" PRIu64 " %" PRIu64 "\n", jpcs[i], di, dx);
            }
            fclose(nf);
        }
    }
    if (framesFile) fclose(framesFile);
}

static void loadSyms(const char* path) {
    FILE* f = fopen(path, "r"); if (!f) { fprintf(stderr, "wotwprof: cannot open %s\n", path); exit(1); }
    int cap = 65536; syms = calloc(cap, sizeof(Sym));
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        uint64_t start, size; char name[900];
        if (sscanf(line, "%" SCNx64 " %" SCNx64 " %899s", &start, &size, name) != 3) continue;
        if (nsyms == cap) { cap *= 2; syms = realloc(syms, cap * sizeof(Sym)); }
        syms[nsyms].start = start; syms[nsyms].end = start + (size ? size : 4); syms[nsyms].name = strdup(name);
        if (!strcmp(name, "harness_on_present")) presentPc = start;
        if (start < textLo) textLo = start;
        if (start + size > textHi) textHi = start + size;
        ++nsyms;
    }
    fclose(f);
    qsort(syms, nsyms, sizeof(Sym), cmpSym);
    jitIndex = nsyms; unknownIndex = nsyms + 1;
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv) {
    (void)info;
    const char* symPath = NULL;
    for (int i = 0; i < argc; ++i) {
        char* eq = strchr(argv[i], '='); if (!eq) continue; *eq = 0; const char* v = eq + 1;
        if (!strcmp(argv[i], "syms")) symPath = v;
        else if (!strcmp(argv[i], "out")) snprintf(outPath, sizeof outPath, "%s", v);
        else if (!strcmp(argv[i], "from")) from = strtoull(v, NULL, 10);
        else if (!strcmp(argv[i], "to")) to = strtoull(v, NULL, 10);
        else if (!strcmp(argv[i], "frames")) snprintf(framesPath, sizeof framesPath, "%s", v);
        else if (!strcmp(argv[i], "jit")) snprintf(jitPath, sizeof jitPath, "%s", v);
        else if (!strcmp(argv[i], "native")) snprintf(nativePath, sizeof nativePath, "%s", v);
    }
    if (!symPath) { fprintf(stderr, "wotwprof: syms= required\n"); return -1; }
    loadSyms(symPath);
    elemSize = (size_t)(nsyms + 2) * 8;
    score = qemu_plugin_scoreboard_new(elemSize);
    snapFrom = calloc(MAXV, elemSize); snapTo = calloc(MAXV, elemSize);
    if (framesPath[0]) framesFile = fopen(framesPath, "w");
    if (jitPath[0]) {
        jscore = qemu_plugin_scoreboard_new((size_t)JSLOTS * 16);
        jpcs = calloc(JSLOTS, 8); jsnapFrom = calloc(JSLOTS, 16); jsnapTo = calloc(JSLOTS, 16);
        g_mutex_init(&jlock);
    }
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans);
    qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);
    return 0;
}
