/* ================================================================
   tests/test_mbradd.c -- HavenDOS beside Windows on an MBR disk
   ================================================================
   Runs fs/mbr_add.c on disks in memory that are laid out like the PC it was
   made for: System Reserved, C:, 32 GB free, Recovery (Code_viberzz, 30 Dec
   2026). The claims:

     - outside the new partition only sector 0 and 1024 to 2047 change, and
       in sector 0 only the start code and one empty entry
     - whichever write fails, or is thrown away by a disk that lies, the
       disk starts either what it always did or our finished menu, never
       something in between
     - undo gives the disk back byte for byte
   ================================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "types.h"
#include "gpt.h"
#include "gpt_write.h"

static int total=0, fails=0;
static void head(const char *s){ printf("\n  %s\n", s); }
static void ck(const char *what, int ok, long got){
    total++;
    if(!ok){ fails++; printf("    FAIL %-58s got %ld\n", what, got); }
}
#include "../fs/gpt.c"
#include "../fs/mbr_add.c"

/* ── the disk ─────────────────────────────────────────────────────── */
#define DISK 976773168u                  /* 465.76 GB, the WD of that PC */
#define NEAR 4096
typedef struct { uint32_t lba; uint8_t b[512]; } far_t;
static uint8_t near_[NEAR][512], near0[NEAR][512];
static far_t   far_[16], far0[16];
static int     nfar;
static int nw, fail_at = -1, fail_one = -1, drop_at = -1, nfarw;

static uint8_t *fsec(uint32_t l){ for(int i = 0; i < nfar; i++) if(far_[i].lba == l) return far_[i].b; return 0; }
static int rd(void *c, uint64_t l, void *b){
    (void)c;
    if(l >= DISK) return -1;
    if(l < NEAR) memcpy(b, near_[l], 512);
    else { uint8_t *f = fsec((uint32_t)l); if(f) memcpy(b, f, 512); else memset(b, 0, 512); }
    return 0;
}
static int wr(void *c, uint64_t l, const void *b){
    (void)c;
    int k = nw++;
    if(fail_at >= 0 && k >= fail_at) return -1;
    if(k == fail_one) return -1;
    if(k == drop_at) return 0;
    if(l < NEAR) memcpy(near_[l], b, 512); else nfarw++;
    return 0;
}
static void p32(uint8_t *p, uint32_t v){ for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8*i)); }
static void ent(int i, int act, int type, uint32_t first, uint32_t n){
    uint8_t *e = near_[0] + 446 + i*16;
    memset(e, 0, 16);
    if(!type) return;
    e[0] = act ? 0x80 : 0; e[4] = (uint8_t)type; e[1] = 0x20; e[2] = 0x21; e[5] = 0xFE; e[6] = e[7] = 0xFF;
    p32(e+8, first); p32(e+12, n);
}
static void vbr(uint32_t l, const char *oem, const char *txt){
    uint8_t *b = l < NEAR ? near_[l] : 0;
    if(!b){ far_[nfar].lba = l; b = far_[nfar++].b; memset(b, 0, 512); }
    b[0] = 0xEB; b[1] = 0x52; b[2] = 0x90;
    memcpy(b+3, oem, (uint32_t)strlen(oem)); memcpy(b+0x180, txt, (uint32_t)strlen(txt));
    b[510] = 0x55; b[511] = 0xAA;
}
#define SR_N   102400u                               /* 50 MB               */
#define C_1ST  (2048u + SR_N)
#define C_N    908421120u                            /* 433.17 GB           */
#define FREE   (C_1ST + C_N)
#define FREE_N 67108864u                             /* 32 GB               */
#define REC    (FREE + FREE_N)
#define REC_N  1118208u                              /* 546 MB              */
static void windows_disk(void){
    memset(near_, 0, sizeof near_); nfar = 0; nw = nfarw = 0; fail_at = fail_one = drop_at = -1;
    for(int i = 0; i < 440; i++) near_[0][i] = (uint8_t)(i * 7 + 3);
    memcpy(near_[0] + 0x163, "Invalid partition table", 23);
    memcpy(near_[0] + 0x17B, "Error loading operating system", 30);
    memcpy(near_[0] + 0x19A, "Missing operating system", 24);
    p32(near_[0] + 440, 0xC0DEF00D);
    ent(0, 1, 0x07, 2048, SR_N); ent(1, 0, 0x07, C_1ST, C_N); ent(2, 0, 0x27, REC, REC_N);
    near_[0][510] = 0x55; near_[0][511] = 0xAA;
    vbr(2048, "NTFS    ", "BOOTMGR is missing"); vbr(C_1ST, "NTFS    ", "BOOTMGR is missing"); vbr(REC, "NTFS    ", "");
    /* somebody else's bytes low in the first megabyte: not ours to touch */
    for(int l = 1; l < 64; l++) memset(near_[l], 0xA0 + (l & 15), 512);
}
static void snap(void){ memcpy(near0, near_, sizeof near_); memcpy(far0, far_, sizeof far_); }

/* ── our start code ───────────────────────────────────────────────── */
static uint8_t boot[512], core[160686];
static void grub(void){
    for(int i = 0; i < 512; i++) boot[i] = (uint8_t)(i * 13 + 1);
    boot[0x66] = 0xEB; boot[0x67] = 0x05; memcpy(boot + 0x180, "GRUB ", 5); boot[510] = 0x55; boot[511] = 0xAA;
    for(uint32_t i = 0; i < sizeof core; i++) core[i] = (uint8_t)(i * 31 + (i >> 9));
}
static int add(mbra_t *t){
    gpt_gap_t g[8];
    int r = mbra_scan(rd, 0, DISK, t);
    if(r) return r;
    if((r = mbra_check(rd, 0, t))) return r;
    if(!mbra_gaps(t, DISK, g, 8)) return -99;
    return mbra_commit(rd, wr, 0, t, (uint32_t)g[0].first_lba, (uint32_t)g[0].sectors, boot, core, sizeof core);
}
/* what does this disk start? 1 the old system, 2 our menu, complete, 0 junk */
static int starts(void){
    uint8_t c[160686 + 512];
    if(memcmp(near_[0], near0[0], 440) == 0) return 1;
    uint8_t want[440]; memcpy(want, boot, 440); memset(want + 0x5C, 0, 8); p32(want + 0x5C, 1024); want[0x66] = want[0x67] = 0x90;
    if(memcmp(near_[0], want, 440)) return 0;
    memset(c, 0, sizeof c); memcpy(c, core, sizeof core);
    memset(c + 0x1F4, 0, 8); p32(c + 0x1F4, 1025);
    for(uint32_t i = 0; i < (sizeof core + 511) / 512; i++) if(memcmp(near_[1024 + i], c + i*512, 512)) return 0;
    /* and the old system stays reachable from it */
    return memcmp(near_[2046], near0[0], 440) == 0 ? 2 : 0;
}
/* the entries that were there, the signature and everything else outside */
static int rest_same(int slot){
    for(int i = 0; i < 4; i++) if(i != slot && memcmp(near_[0] + 446 + i*16, near0[0] + 446 + i*16, 16)) return 0;
    if(memcmp(near_[0] + 440, near0[0] + 440, 6)) return 0;
    for(int l = 1; l < NEAR; l++) if((l < 1024 || l > 2047) && memcmp(near_[l], near0[l], 512)) return 0;
    return memcmp(far_, far0, sizeof far_) == 0 && nfarw == 0;
}

int main(void)
{
    mbra_t t; gpt_gap_t g[8]; int r, n;
    grub();

    head("the disk of 30 December: System Reserved, C:, 32 GB free, Recovery");
    windows_disk(); snap();
    r = mbra_scan(rd, 0, DISK, &t);
    ck("the table is understood", r == MBRA_OK, r);
    ck("three partitions, the fourth entry free", t.n == 3 && t.free_slot == 3, t.free_slot);
    ck("Windows starts from it", t.windows && t.starts && t.active == 0, t.windows);
    ck("nothing of ours", !t.ours && t.ours_slot == -1, t.ours_slot);
    n = mbra_gaps(&t, DISK, g, 8);
    ck("the 32 GB, and the 10 MB that are left at the end", n == 2, n);
    ck("the 32 GB, exactly", g[0].first_lba == (FREE + 2047) / 2048 * 2048ull && g[0].last_lba < REC && g[0].sectors > FREE_N - 4096, (long)g[0].sectors);
    ck("HavenDOS may be added", mbra_check(rd, 0, &t) == MBRA_OK, 0);
    ck("looking wrote nothing", nw == 0, nw);

    head("added");
    r = add(&t);
    ck("it works", r == MBRA_OK, r);
    ck("our menu starts, complete", starts() == 2, starts());
    ck("nothing else on the disk changed", rest_same(3), 0);
    ck("the old sector 0 is saved byte for byte", !memcmp(near_[2046], near0[0], 512), 0);
    { uint8_t *e = near_[0] + 446 + 48;
      ck("the entry: hidden FAT32, not active", e[0] == 0 && e[4] == 0x1C, e[4]);
      ck("the entry: the free space", ma_ld32(e+8) == g[0].first_lba && ma_ld32(e+12) == g[0].sectors, 0); }
    ck("the active flag is still on System Reserved", near_[0][446] == 0x80, near_[0][446]);
    r = mbra_scan(rd, 0, DISK, &t);
    ck("found again as ours", r == MBRA_OK && t.ours && t.ours_slot == 3, t.ours_slot);
    ck("and Windows still seen behind it", t.windows && t.starts, 0);
    ck("a second one is refused: four entries", mbra_check(rd, 0, &t) == MBRA_E_NOSLOT, 0);

    head("removed");
    ck("a dry run writes nothing", (nw = 0, mbra_undo(rd, 0, 0, DISK)) == MBRA_OK && nw == 0, nw);
    ck("it works", mbra_undo(rd, wr, 0, DISK) == MBRA_OK, 0);
    ck("the disk is what it was, byte for byte", !memcmp(near_, near0, sizeof near_), 0);
    ck("nothing left to remove", mbra_undo(rd, wr, 0, DISK) == MBRA_E_PARAM, 0);

    head("a write that fails, at every single one of them");
    windows_disk(); snap(); add(&t); int writes = nw, bad = 0, badrest = 0, badcode = 0, good = 0, again = 0;
    for(int k = 0; k < writes; k++) for(int mode = 0; mode < 3; mode++){
        windows_disk(); snap();
        if(mode == 0) fail_at = k; else if(mode == 1) fail_one = k; else drop_at = k;
        r = add(&t);
        int s = starts();
        if(r == MBRA_OK){ good++; if(s != 2) bad++; }
        else if(r == MBRA_E_BROKEN){ if(!(mode == 0 && k == writes - 1)) badcode++; if(s != 1) bad++; }
        else { if(s != 1) bad++; if(memcmp(near_[0], near0[0], 512)) bad++; }
        if(!rest_same(3)) badrest++;
        /* and once more on the same disk, which works again */
        fail_at = fail_one = drop_at = -1;
        if(r != MBRA_OK && (add(&t) != MBRA_OK || starts() != 2 || !rest_same(3))) again++;
    }
    printf("      %d writes, each failing in 3 ways\n", writes);
    ck("there are as many as expected", writes == 314 + 3, writes);
    ck("the disk always starts the old system or the whole menu", bad == 0, bad);
    ck("no other sector ever changed", badrest == 0, badrest);
    ck("'broken' is only said when sector 0 can't be written back", badcode == 0, badcode);
    ck("the next try always works, and still saves Windows' start", again == 0, again);
    ck("and never 'done' when a write was lost", good == 0, good);

    head("the same for removing it");
    bad = badrest = good = again = badcode = 0;
    windows_disk(); snap(); add(&t); nw = 0; mbra_undo(rd, wr, 0, DISK); writes = nw;
    for(int k = 0; k < writes; k += k < 4 || k > writes - 4 ? 1 : 37) for(int mode = 0; mode < 3; mode++){
        windows_disk(); snap(); add(&t); nw = 0;
        if(mode == 0) fail_at = k; else if(mode == 1) fail_one = k; else drop_at = k;
        r = mbra_undo(rd, wr, 0, DISK);
        if(!starts()) bad++;
        if(!rest_same(3)) badrest++;
        fail_at = fail_one = drop_at = -1;
        if(r == MBRA_OK){ if(memcmp(near_, near0, sizeof near_)) good++; }   /* a lost zero over a zero is no loss */
        else {
            if((r == MBRA_E_CLEAN) != (k > 0) || (k > 0 && memcmp(near_[0], near0[0], 512))) badcode++;
            if(mbra_undo(rd, wr, 0, DISK) != MBRA_OK || memcmp(near_, near0, sizeof near_)) again++;
        }
    }
    ck("'done' is only said when the disk is what it was", good == 0, good);
    ck("it says when only the clearing failed, and the old start is back then", badcode == 0, badcode);
    ck("a second try finishes it: the disk is what it was, byte for byte", again == 0, again);
    ck("the disk always starts something whole", bad == 0, bad);
    ck("no other sector changed", badrest == 0, badrest);

    head("HavenDOS's partition deleted in Disk Management, then installed again");
    windows_disk(); snap(); add(&t);
    ent(3, 0, 0, 0, 0);
    r = mbra_scan(rd, 0, DISK, &t);
    ck("our start code is recognised without the partition", r == MBRA_OK && t.ours && t.ours_slot == -1, t.ours_slot);
    ck("uninstall also cleans that up", mbra_undo(rd, wr, 0, DISK) == MBRA_OK && !memcmp(near_, near0, sizeof near_), 0);
    windows_disk(); snap(); add(&t); ent(3, 0, 0, 0, 0);
    nw = 0; r = add(&t);
    ck("installing again works", r == MBRA_OK, r);
    ck("and what is saved is Windows' start, not ours", starts() == 2, starts());
    writes = nw; bad = 0;
    for(int k = 0; k < writes; k++) for(int mode = 0; mode < 3; mode++){
        windows_disk(); snap(); add(&t); ent(3, 0, 0, 0, 0); nw = 0;
        if(mode == 0) fail_at = k; else if(mode == 1) fail_one = k; else drop_at = k;
        add(&t);
        if(!starts()) bad++;
        fail_at = fail_one = drop_at = -1;
        r = add(&t);
        if((r != MBRA_OK && r != MBRA_E_NOSLOT) || starts() != 2) again++;
    }
    ck("the try after that works too", again == 0, again);
    ck("with any write failing it still starts something whole", bad == 0, bad);

    head("Windows writes its own start code over ours (a repair, an upgrade)");
    windows_disk(); snap(); add(&t); memcpy(near_[0], near0[0], 440);
    r = mbra_scan(rd, 0, DISK, &t);
    ck("then sector 0 isn't ours any more, the partition is", r == MBRA_OK && !t.ours && t.ours_slot == 3, t.ours);
    ck("removing keeps Windows' code and takes the entry out", mbra_undo(rd, wr, 0, DISK) == MBRA_OK && !memcmp(near_[0], near0[0], 512), 0);

    head("our start code, changed by some other program");
    windows_disk(); snap(); add(&t); near_[0][5] ^= 0xFF; nw = 0;
    ck("it still needs GRUB, so nothing is removed", mbra_undo(rd, wr, 0, DISK) == MBRA_E_ODD && nw == 0, nw);

    head("disks it stays away from");
#define REFUSE(what, code, setup) do { windows_disk(); setup; snap(); nw = 0; r = add(&t); \
        ck(what, r == (code), r); ck("  ...and nothing was written", nw == 0 && !memcmp(near_, near0, sizeof near_), nw); } while(0)
    REFUSE("four partitions", MBRA_E_NOSLOT, ent(3, 0, 0x07, FREE, 2048));
    REFUSE("BitLocker", MBRA_E_BITLOCKER, memcpy(fsec(C_1ST) + 3, "-FVE-FS-", 8));
    REFUSE("a dynamic disk", MBRA_E_DYNAMIC, ent(1, 0, 0x42, C_1ST, C_N));
    REFUSE("GPT's guard", MBRA_E_ODD, ent(1, 0, 0xEE, C_1ST, C_N));
    REFUSE("two that overlap", MBRA_E_ODD, ent(1, 0, 0x07, 2048 + SR_N - 1, C_N));
    REFUSE("one past the end", MBRA_E_ODD, ent(2, 0, 0x27, REC, DISK));
    REFUSE("two active", MBRA_E_ODD, ent(1, 1, 0x07, C_1ST, C_N));
    REFUSE("a strange active byte", MBRA_E_ODD, near_[0][446] = 0x12);
    REFUSE("a first partition at sector 63 (Windows XP)", MBRA_E_BOOTAREA, ent(0, 1, 0x07, 63, SR_N));
    REFUSE("something at sector 1024", MBRA_E_BOOTAREA, near_[1024][5] = 1);
    REFUSE("something at sector 2047", MBRA_E_BOOTAREA, near_[2047][511] = 1);
    REFUSE("no table", MBRA_E_NOTMBR, memset(near_[0], 0, 512));
    REFUSE("an empty table", MBRA_E_NOTMBR, (ent(0,0,0,0,0), ent(1,0,0,0,0), ent(2,0,0,0,0)));
    REFUSE("a stick that is one FAT32 volume", MBRA_E_NOTMBR, memcpy(near_[0] + 82, "FAT32   ", 8));
    windows_disk(); snap(); mbra_scan(rd, 0, DISK, &t); near_[0][450] = 0x0B; nw = 0;
    r = mbra_commit(rd, wr, 0, &t, FREE + 2048, 131072, boot, core, sizeof core);
    ck("a table that changed since it was planned", r == MBRA_E_CHANGED && nw == 0, r);
    windows_disk(); mbra_scan(rd, 0, DISK, &t); nw = 0;
    ck("a place inside C:", mbra_commit(rd, wr, 0, &t, C_1ST + 4096, 131072, boot, core, sizeof core) == MBRA_E_PARAM && !nw, nw);
    ck("a place that runs into Recovery", mbra_commit(rd, wr, 0, &t, REC - 2048, 131072, boot, core, sizeof core) == MBRA_E_PARAM && !nw, nw);

    head("other systems, other layouts");
    windows_disk(); memset(near_[0], 0x33, 440); snap(); r = mbra_scan(rd, 0, DISK, &t);
    ck("Windows with start code in another language is still Windows", r == MBRA_OK && t.windows, t.windows);
    windows_disk(); near_[0][446] = 0; r = mbra_scan(rd, 0, DISK, &t);
    ck("a data disk with no active partition starts nothing", r == MBRA_OK && !t.starts && !t.windows, t.starts);
    windows_disk(); memset(near_[0], 0x90, 440); memcpy(near_[0] + 0x180, "GRUB ", 5);
    ent(0, 0, 0x83, 2048, SR_N); ent(1, 0, 0, 0, 0); r = mbra_scan(rd, 0, DISK, &t);
    ck("Linux with GRUB starts, and isn't Windows", r == MBRA_OK && t.starts && !t.windows, t.windows);
    n = mbra_gaps(&t, DISK, g, 8);
    ck("a deleted C: is one free space", n == 1 || n == 2, n);
    ck("that starts after System Reserved", g[0].first_lba == (C_1ST + 2047) / 2048 * 2048ull, (long)g[0].first_lba);
    ck("and ends before Recovery", g[0].last_lba < REC, 0);
    windows_disk(); ent(2, 0, 0, 0, 0); mbra_scan(rd, 0, DISK, &t); n = mbra_gaps(&t, DISK, g, 8);
    ck("the last megabyte stays free", n == 1 && g[0].last_lba < DISK - 2048, (long)g[0].last_lba);

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
