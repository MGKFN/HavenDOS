/* tests/test_apploader.c -- v0.9.20: kernel/apploader.c, and the SDK's C
   library through it.
     1. the real app tests/sdkapp (built by sdk/hvbuild.py for this
        processor mode) is loaded and run here, in a Linux process: the
        loader and the app are the ones HavenDOS uses, only the table of
        functions is this file's
     2. the same file cut short at every length, and with bytes changed,
        is refused or loaded, but never read past its end (the buffer ends
        at a page that cannot be read) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <setjmp.h>
#include <time.h>
void *pmm_alloc_contig(uint32_t n)
{
    void *p = mmap(0, (size_t)n * 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? 0 : p;
}
void pmm_free_contig(void *p, uint32_t n) { munmap(p, (size_t)n * 4096); }
#define strncat k_strncat            /* the kernel's string.h counts in 32 bits */
#include "../include/apploader.h"
#include "../kernel/apploader.c"

static int g_ok, g_bad;
#define CHECK(what, x) do { if (x) g_ok++; else { g_bad++; printf("  FAIL  %s\n", what); } } while (0)

static jmp_buf g_out; static int g_code; static char g_last[300]; static int g_atexit;
static char g_name[8][48]; static char *g_data[8]; static int g_len[8];
static int find(const char *n) { for (int i = 0; i < 8; i++) if (g_name[i][0] && !strcmp(g_name[i], n)) return i; return -1; }
static int32_t f_size(const char *n) { int i = find(n); return i < 0 ? -1 : g_len[i]; }
static int32_t f_read(const char *n, void *b, uint32_t cap) { int i = find(n); if (i < 0) return -1; int k = g_len[i] < (int)cap ? g_len[i] : (int)cap; memcpy(b, g_data[i], (size_t)k); return k; }
static int32_t f_write(const char *n, const void *b, uint32_t len)
{
    int i = find(n);
    for (int k = 0; i < 0 && k < 8; k++) if (!g_name[k][0]) { i = k; strcpy(g_name[k], n); }
    if (i < 0) return -1;
    free(g_data[i]); g_data[i] = malloc(len + 1); memcpy(g_data[i], b, len); g_len[i] = (int)len;
    return (int32_t)len;
}
static int32_t f_remove(const char *n) { int i = find(n); if (i < 0) return -1; g_name[i][0] = 0; return 0; }
static uint32_t g_sizes[64]; static void *g_blk[64]; static int g_nblk;
static void *m_alloc(uint32_t n) { if (g_nblk == 24) return 0; g_blk[g_nblk] = pmm_alloc_contig((n + 4095) / 4096); g_sizes[g_nblk] = (n + 4095) / 4096; return g_blk[g_nblk++]; }
static void s_log(const char *s) { if (!strcmp(s, "atexit ran")) g_atexit = 1; else { strncpy(g_last, s, sizeof g_last - 1); if (strstr(s, "BAD") || strstr(s, "gave")) printf("  app: %s\n", s); } }
static uint32_t s_ms(void) { return 1000; }
static void s_date(haven_date_t *d) { memset(d, 0, sizeof *d); d->year = 2026; d->month = 12; d->day = 22; }
static uint32_t s_entropy(void) { return 4; }
static void __attribute__((noreturn)) s_exit(int32_t c) { g_code = c; longjmp(g_out, 1); }

static uint8_t *load(const char *p, uint32_t *n)
{
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); *n = (uint32_t)ftell(f); rewind(f);
    uint8_t *b = malloc(*n); if (fread(b, 1, *n, f) != *n) *n = 0;
    fclose(f); return b;
}
int main(int argc, char **argv)
{
    char path[200]; uint32_t n, in;
    const char *dir = argc > 1 ? argv[1] : "tests/sdkapp";
    snprintf(path, sizeof path, "%s/build/app%d.hx", dir, (int)sizeof(void *) * 8);
    uint8_t *hx = load(path, &n);
    if (!hx) { printf("no %s: python3 sdk/hvbuild.py %s\n", path, dir); return 1; }
    snprintf(path, sizeof path, "%s/icon.png", dir);
    uint8_t *ic = load(path, &in); f_write("icon.png", ic, in);

    /* 1 */
    haven_abi_t abi; memset(&abi, 0, sizeof abi);
    abi.abi = HAVEN_ABI; abi.size = sizeof abi;
    abi.mem_alloc = m_alloc; abi.ms = s_ms; abi.date = s_date; abi.entropy = s_entropy; abi.log = s_log; abi.exit = s_exit;
    abi.file_size = f_size; abi.file_read = f_read; abi.file_write = f_write; abi.file_remove = f_remove;
    appimg_t img;
    int rc = appload(hx, n, &img);
    CHECK("the app loads", rc == APPLOAD_OK);
    if (!rc) {
        CHECK("its stack size is HV_STACK's", img.stack == 300 * 1024);
        if (!setjmp(g_out)) g_code = ((haven_entry_t)img.entry)(&abi);
        printf("  the app says: %s\n", g_last);
        CHECK("every check inside the app passed", g_code == 0 && strstr(g_last, " of "));
        CHECK("atexit functions ran", g_atexit);
        appload_free(&img);
    }

    /* 2: the file at the very end of a mapping, a guard page behind it */
    size_t room = (n + 4095) / 4096 * 4096;
    uint8_t *m = mmap(0, room + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(m + room, 4096, PROT_NONE);
    int loaded = 0;
    for (uint32_t k = 0; k < n; k += k < 400 ? 1 : 131) {
        uint8_t *at = m + room - k; memcpy(at, hx, k);
        if (appload(at, k, &img) == APPLOAD_OK) { if (k < n - 1500) loaded++; appload_free(&img); }
    }
    CHECK("a file cut short is refused", !loaded);        /* all but its last bytes, the section list, which nothing reads */
    srand(1);
    uint8_t *at = m + room - n; int tries = 0, took = 0;
    for (int i = 0; i < 20000; i++) {
        memcpy(at, hx, n);
        for (int k = 0; k < 1 + i % 4; k++) at[(uint32_t)rand() % (i % 2 ? 400u : n)] = (uint8_t)rand();
        tries++;
        if (appload(at, n, &img) == APPLOAD_OK) { took++; appload_free(&img); }
    }
    CHECK("20000 damaged files did not crash the loader", tries == 20000);
    /* for ring 3: loaded here, made for there */
    appimg_t far;
    const uintptr_t there = 0x40000000u;
    if (appload(hx, n, &img) == APPLOAD_OK && appload_at(hx, n, there, &far) == APPLOAD_OK) {
        uintptr_t *a = (uintptr_t *)img.mem, *b = (uintptr_t *)far.mem;
        int moved = 0, odd = 0, run = 0, both = 0;
        for (size_t i = 0; i < img.pages * 4096u / sizeof *a; i++)
            if (a[i] != b[i]) { if (a[i] - (uintptr_t)img.mem == b[i] - there) moved++; else odd++; }
        for (int i = 0; i < far.nseg; i++) { run += far.seg[i].run; both += far.seg[i].run && far.seg[i].write; }
        /* gcc leaves this app one pointer to move, clang a few */
        CHECK("an app for another address has every pointer for there", moved && !odd);
        CHECK("and starts there", (uintptr_t)far.entry - there == (uintptr_t)img.entry - (uintptr_t)img.mem);
        CHECK("it says which part is code, and code is not writable", far.nseg > 1 && run == 1 && !both);
        appload_free(&img); appload_free(&far);
    } else CHECK("an app loads for another address", 0);
    memcpy(at, hx, n); at[4] = HAVEN_ABI + 1;
    CHECK("an app for a newer system says so", appload(at, n, &img) == APPLOAD_NEWER);
    snprintf(path, sizeof path, "%s/build/app%d.hx", dir, sizeof(void *) == 8 ? 32 : 64);
    uint8_t *other = load(path, &in);
    CHECK("the other processor mode's app says so", other && appload(other, in, &img) == APPLOAD_ARCH);
    printf("%d/%d passed\n", g_ok, g_ok + g_bad);
    return g_bad != 0;
}
