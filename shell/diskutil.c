/* ================================================================
   shell/diskutil.c -- Disk Utility.  v0.9.20.

   Kyan, 22 Dec: "Disk info become disk utility". Disk Info opened the
   System app's Storage page. This shows every disk, what is on it as a
   coloured bar, and each partition with its file system, name and size,
   and it can time a disk's reading. It only ever READS: no button here
   writes, resizes or erases, because the disk it is most often run on
   holds somebody's Windows as well.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "blkdev.h"
#include "gpt.h"
#include "klog.h"
#include "pxui.h"
#include "pxgx.h"
#include "wm.h"
#include "usbvol.h"

extern int         boot_is_live(void);
extern uint32_t    boot_ms(void);
extern const char *nvme_model(int i);
extern const char *ahci_model(int i);
extern int         desktop_open_path(const char *path);
extern const char *sys_volume_space(uint32_t *total_kb, uint32_t *free_kb);   /* shell/sysapp.c */

#define DU_PARTS 24
typedef struct {
    uint64_t first, count;                 /* sectors */
    char     name[40], fs[24], label[14];
    uint32_t free_kb;                      /* 0xFFFFFFFF: it does not say */
    uint8_t  efi, gap;
} dpart_t;
typedef struct {
    int      n, mbr, ok;                   /* parts, an MBR table, readable */
    dpart_t  p[DU_PARTS];
} dmap_t;
static dmap_t  g_map[BLK_MAX_DEV];
static uint8_t g_known[BLK_MAX_DEV];
static uint32_t g_kbs[BLK_MAX_DEV];        /* the last speed test, KB a second */

static uint32_t rd32(const uint8_t *b){ return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static int rd_cb(void *ctx, uint64_t lba, void *buf){ return blk_read(*(int *)ctx, lba, buf) ? 0 : -1; }

static void trimmed(char *o, const uint8_t *s, int n)
{
    int k = 0;
    for (int i = 0; i < n; i++) o[k++] = s[i] >= 32 && s[i] < 127 ? (char)s[i] : ' ';
    while (k && o[k - 1] == ' ') k--;
    o[k] = 0;
    if (!strcmp(o, "NO NAME")) o[0] = 0;
}
/* which file system a partition holds, from its own first sectors */
static void sniff(int d, dpart_t *p)
{
    static uint8_t b[512];
    strcpy(p->fs, "Unknown"); p->label[0] = 0; p->free_kb = 0xFFFFFFFFu;
    if (!strncmp(p->name, "Microsoft reserved", 18)) { strcpy(p->fs, "Kept free for Windows"); return; }
    if (!blk_read(d, p->first, b)) { strcpy(p->fs, "Unreadable"); return; }
    if (!memcmp(b + 3, "NTFS    ", 8)) { strcpy(p->fs, "NTFS"); return; }
    if (!memcmp(b + 3, "EXFAT   ", 8)) { strcpy(p->fs, "exFAT"); return; }
    if (!memcmp(b + 3, "-FVE-FS-", 8)) { strcpy(p->fs, "BitLocker"); return; }
    if (!memcmp(b, "LUKS", 4)) { strcpy(p->fs, "LUKS"); return; }
    if (!memcmp(b + 82, "FAT32", 5)) {
        strcpy(p->fs, "FAT32"); trimmed(p->label, b + 71, 11);
        uint32_t spc = b[13], fi = (uint32_t)b[48] | (uint32_t)b[49] << 8;
        if (spc && fi && fi != 0xFFFF && blk_read(d, p->first + fi, b) && rd32(b) == 0x41615252u && rd32(b + 484) == 0x61417272u) {
            uint32_t fc = rd32(b + 488);
            if (fc != 0xFFFFFFFFu && (uint64_t)fc * spc <= p->count) p->free_kb = (uint32_t)(((uint64_t)fc * spc) >> 1);
        }
        return;
    }
    if (!memcmp(b + 54, "FAT16", 5) || !memcmp(b + 54, "FAT12", 5)) { memcpy(p->fs, b + 54, 5); p->fs[5] = 0; trimmed(p->label, b + 43, 11); return; }
    if (p->count > 200) {
        if (blk_read(d, p->first + 2, b) && b[56] == 0x53 && b[57] == 0xEF) { strcpy(p->fs, "Linux ext"); trimmed(p->label, b + 120, 12); return; }
        if (blk_read(d, p->first + 128, b) && !memcmp(b + 64, "_BHRfS_M", 8)) { strcpy(p->fs, "Btrfs"); trimmed(p->label, b + 299, 12); return; }
        if (blk_read(d, p->first + 7, b) && !memcmp(b + 502, "SWAPSPACE2", 10)) { strcpy(p->fs, "Linux swap"); return; }
    }
}
static dpart_t *add(dmap_t *m, uint64_t first, uint64_t count)
{
    if (m->n >= DU_PARTS) return 0;
    dpart_t *p = &m->p[m->n++];
    memset(p, 0, sizeof *p);
    p->first = first; p->count = count; p->free_kb = 0xFFFFFFFFu;
    return p;
}
static void look(int d)
{
    static uint8_t b[512]; static gpt_part_t gp[GPT_MAX_PARTS];
    static dmap_t raw;
    dmap_t *m = &g_map[d]; uint64_t total = blk_sectors(d);
    memset(m, 0, sizeof *m); memset(&raw, 0, sizeof raw);
    g_known[d] = 1;
    if (!blk_read(d, 0, b)) return;
    m->ok = 1;
    if (gpt_present(rd_cb, &d)) {
        int n = gpt_scan(rd_cb, &d, gp, GPT_MAX_PARTS);
        for (int i = 0; i < n; i++) {
            dpart_t *p = add(&raw, gp[i].first_lba, gp[i].last_lba - gp[i].first_lba + 1);
            if (!p) break;
            strncpy(p->name, gp[i].name, 36); p->efi = (uint8_t)(gp[i].is_esp != 0);
        }
    } else if (b[510] == 0x55 && b[511] == 0xAA && memcmp(b + 82, "FAT32", 5) && memcmp(b + 54, "FAT1", 4) && memcmp(b + 3, "NTFS", 4) && memcmp(b + 3, "EXFAT", 5)) {
        m->mbr = 1;
        for (int i = 0; i < 4; i++) {
            const uint8_t *e = b + 446 + i * 16;
            if (e[4] && rd32(e + 12)) { dpart_t *p = add(&raw, rd32(e + 8), rd32(e + 12)); if (p) p->efi = e[4] == 0xEF; }
        }
    } else add(&raw, 0, total);             /* no table: the whole disk is one volume, or empty */
    for (int i = 1; i < raw.n; i++) {       /* in the order they lie on the disk */
        dpart_t v = raw.p[i]; int j = i;
        while (j && raw.p[j - 1].first > v.first) { raw.p[j] = raw.p[j - 1]; j--; }
        raw.p[j] = v;
    }
    uint64_t at = 0;
    for (int i = 0; i < raw.n; i++) {
        if (raw.p[i].first > at + 65536u) { dpart_t *g = add(m, at, raw.p[i].first - at); if (g) { g->gap = 1; strcpy(g->name, "Free space"); } }
        dpart_t *p = add(m, 0, 0);
        if (p) { *p = raw.p[i]; sniff(d, p); }
        if (raw.p[i].first + raw.p[i].count > at) at = raw.p[i].first + raw.p[i].count;
    }
    if (total > at + 65536u) { dpart_t *g = add(m, at, total - at); if (g) { g->gap = 1; strcpy(g->name, "Free space"); } }
}

/* 512-byte sectors as "476.9 GB" */
static void size_text(uint64_t sec, char *o)
{
    uint32_t mb = (uint32_t)(sec >> 11);
    if (mb >= 1024u * 1024u) klog_snprintf(o, 20, "%u.%u TB", mb >> 20, ((mb & 0xFFFFFu) * 10u) >> 20);
    else if (mb >= 1024u) klog_snprintf(o, 20, "%u.%u GB", mb >> 10, ((mb & 1023u) * 10u) >> 10);
    else if (mb) klog_snprintf(o, 20, "%u MB", mb);
    else klog_snprintf(o, 20, "%u KB", (uint32_t)(sec >> 1));
}
static void disk_name(int d, char *o, int max)
{
    const char *m = blk_kind(d) == BLK_BUS_NVME ? nvme_model(blk_unit(d)) : blk_kind(d) == BLK_BUS_AHCI ? ahci_model(blk_unit(d)) : "";
    if (m && m[0]) { strncpy(o, m, (size_t)max - 1); o[max - 1] = 0; return; }
    klog_snprintf(o, (uint32_t)max, "%s %s", blk_bus_name(d), blk_kind(d) == BLK_BUS_USB ? "stick" : "disk");
}
static uint32_t colour_of(const dpart_t *p, const gx_t *g)
{
    if (p->gap) return g->dark ? 0x48484a : 0xd1d1d6;
    if (p->efi) return 0xff9f0a;
    if (!strcmp(p->fs, "NTFS") || !strcmp(p->fs, "BitLocker")) return 0x0a84ff;
    if (!strncmp(p->fs, "FAT", 3) || !strcmp(p->fs, "exFAT")) return 0x34c759;
    if (!strncmp(p->fs, "Linux", 5) || !strcmp(p->fs, "Btrfs") || !strcmp(p->fs, "LUKS")) return 0xaf52de;
    return 0x8e8e93;
}
static const char *what_of(const dpart_t *p)
{
    if (p->gap) return "not in use";
    if (p->efi) return "starts the systems on this computer";
    if (!strcmp(p->fs, "NTFS")) return "Windows";
    if (!strcmp(p->fs, "BitLocker")) return "Windows, encrypted";
    if (!strcmp(p->fs, "LUKS")) return "Linux, encrypted";
    if (!strncmp(p->fs, "Linux", 5) || !strcmp(p->fs, "Btrfs")) return "Linux";
    return "";
}
/* the first 32 MB (or 3 seconds of it) through blk_read, which is how
   every file in HavenDOS is read; KB a second */
static uint32_t speed(int d)
{
    static uint8_t b[512];
    uint64_t total = blk_sectors(d); uint32_t n = 0, t0 = boot_ms(), t;
    while (n < 65536u && n < total) {
        if (!blk_read(d, n, b)) return 0;
        n++;
        if (!(n & 255u) && boot_ms() - t0 > 3000u) break;
    }
    t = boot_ms() - t0;
    return t ? (uint32_t)((uint64_t)(n >> 1) * 1000u / t) : 0;
}

void app_diskutil(void)
{
    extern void app_system_open(const char *);
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (!pxui_begin()) { app_system_open("storage"); return; }
    pxui_end();
    memset(g_known, 0, sizeof g_known); memset(g_kbs, 0, sizeof g_kbs);
    extern uint32_t usb_hotplug_settled(void);
    uint32_t usb_seen = usb_hotplug_settled();
    int cur = -1, busy = 0, top = 0;
    pxui_take_wheel(1);
    for (;;) {
        int n = blk_count(), boot = blk_boot_dev(); if (n > BLK_MAX_DEV) n = BLK_MAX_DEV;
        if (cur < 0 && n > 0) cur = boot >= 0 && !boot_is_live() ? boot : 0;
        if (cur >= n) cur = n - 1;
        if (cur >= 0 && !g_known[cur]) look(cur);
        if (!gx_begin(&g, "Disk Utility", "Up/Down picks a disk   S times it   R looks again   Esc closes   Nothing here changes a disk")) break;
        pxui_hover_hits();
        int lh = px_text_h(g.fp, 0), ls = px_text_h(g.fp - 1, 0);
        int lw = g.fp * 15; if (lw > g.W * 2 / 5) lw = g.W * 2 / 5;
        int ch = lh + ls + 24, isz = px_icon_size(ch - 20);
        int act = 0;
        if (n <= 0) px_text(18, g.top, "No disks found.", g.fp, 0, g.mu, g.bg, g.W - 36);
        for (int i = 0, y = g.top; i < n && y + ch <= g.bot; i++, y += ch + 8) {
            prect_t r = { 18, y, lw, ch };
            int ov = pxui_hit(r, &in), on = i == cur;
            uint32_t b = on ? g.acc : ov ? g.card2 : g.card;
            char nm[42], s[40], sz[20]; disk_name(i, nm, sizeof nm); size_text(blk_sectors(i), sz);
            klog_snprintf(s, sizeof s, "%s  %s", blk_bus_name(i), sz);
            px_round(r.x, r.y, r.w, r.h, 12, b, g.bg);
            px_icon(r.x + 10, r.y + (ch - isz) / 2, wm_icon_find(blk_removable(i) && wm_icon_find("_usbdrive") >= 0 ? "_usbdrive" : "_hdd"), isz, b);
            px_text(r.x + 20 + isz, r.y + 9, nm, g.fp, 1, on ? 0xffffffu : g.tx, b, lw - isz - 30);
            px_text(r.x + 20 + isz, r.y + 14 + lh, s, g.fp - 1, 0, on ? 0xffffffu : g.mu, b, lw - isz - 30);
            if (ov && in.pressed && cur != i) { cur = i; top = 0; act = 9; }
        }
        if (cur >= 0) {
            dmap_t *m = &g_map[cur];
            int x = 18 + lw + 20, w = g.W - x - 18, y = g.top;
            char nm[42], s[96], sz[20];
            disk_name(cur, nm, sizeof nm); size_text(blk_sectors(cur), sz);
            px_text(x, y, nm, g.fp + 6, 1, g.tx, g.bg, w); y += px_text_h(g.fp + 6, 1) + 4;
            klog_snprintf(s, sizeof s, "%s on %s%s%s", sz, blk_bus_name(cur), blk_removable(cur) ? ", can be unplugged" : "",
                          cur == boot && !boot_is_live() ? ", HavenDOS runs from it" : "");
            px_text(x, y, s, g.fp, 0, g.mu, g.bg, w); y += lh + 12;
            /* the bar: each part as wide as its share, none too thin to see */
            int bh = g.fp * 2 + 8, bx = x, tot = 0, wd[DU_PARTS];
            uint32_t all = (uint32_t)(blk_sectors(cur) >> 11); if (!all) all = 1;
            for (int i = 0; i < m->n; i++) { wd[i] = (int)((uint64_t)(uint32_t)(m->p[i].count >> 11) * (uint32_t)w / all); if (wd[i] < 8) wd[i] = 8; tot += wd[i]; }
            for (int i = 0; i < m->n && tot > w; i++) if (wd[i] > w / 4) { int cut = tot - w; if (cut > wd[i] - w / 8) cut = wd[i] - w / 8; wd[i] -= cut; tot -= cut; }
            px_round(x, y, w, bh, 8, g.card, g.bg);
            for (int i = 0; i < m->n && bx < x + w; i++) {
                int pw = wd[i]; if (i == m->n - 1 || bx + pw > x + w) pw = x + w - bx;
                px_round(bx, y, pw > 2 ? pw - 2 : pw, bh, pw > 16 ? 6 : 2, colour_of(&m->p[i], &g), g.bg);
                bx += pw;
            }
            y += bh + 12;
            /* the buttons, at the bottom */
            int fh = lh + 18, by = g.bot - fh, bx2 = x;
            if (gx_button(&g, bx2, by, busy ? "Reading..." : "Speed test", 0, &in)) act = 1;
            bx2 += gx_button_w(&g, "Speed test") + 10;
            if (gx_button(&g, bx2, by, "Look again", 0, &in)) act = 2;
            bx2 += gx_button_w(&g, "Look again") + 10;
            if (blk_kind(cur) == BLK_BUS_USB && usbv_present()) { if (gx_button(&g, bx2, by, "Open", 1, &in)) act = 3; bx2 += gx_button_w(&g, "Open") + 10; }
            if (g_kbs[cur]) { klog_snprintf(s, sizeof s, "HavenDOS reads it at %u.%u MB a second", g_kbs[cur] / 1024u, g_kbs[cur] % 1024u * 10u / 1024u);
                              px_text(bx2 + 4, by + (fh - lh) / 2 - 4, s, g.fp, 1, g.tx, g.bg, g.W - bx2 - 20); }
            /* the parts */
            int rh = lh + ls + 16, vis = (by - 10 - y) / rh;
            if (in.wheel) top -= in.wheel;
            if (top > m->n - vis) top = m->n - vis;
            if (top < 0) top = 0;
            if (!m->ok) px_text(x, y, "This disk did not answer.", g.fp, 0, 0xff453a, g.bg, w);
            for (int i = top; i < m->n && i < top + vis; i++, y += rh) {
                const dpart_t *p = &m->p[i]; char a[64], b2[80], fr[20];
                px_round(x, y, w, rh - 6, 10, g.card, g.bg);
                px_round(x + 14, y + (rh - 6) / 2 - 6, 12, 12, 4, colour_of(p, &g), g.card);
                strcpy(a, p->label[0] ? p->label : p->name[0] ? p->name : p->efi ? "EFI partition" : m->n == 1 ? "The whole disk" : "Partition");
                size_text(p->count, sz);
                if (p->gap) strcpy(b2, what_of(p));
                else {
                    const char *wh = what_of(p);
                    strcpy(b2, p->fs); if (wh[0]) { strcat(b2, ", "); strcat(b2, wh); }
                    if (p->free_kb != 0xFFFFFFFFu) { size_text((uint64_t)p->free_kb << 1, fr); strcat(b2, ", "); strcat(b2, fr); strcat(b2, " free"); }
                }
                int sw = px_text_w(sz, g.fp, 1);
                px_text(x + 38, y + 5, a, g.fp, 1, g.tx, g.card, w - sw - 64);
                px_text(x + 38, y + 7 + lh, b2, g.fp - 1, 0, g.mu, g.card, w - sw - 64);
                px_text(x + w - 14 - sw, y + (rh - 6 - lh) / 2, sz, g.fp, 1, g.tx, g.card, 0);
            }
            if (m->n > vis && vis > 0) { prect_t sb = { x + w + 6, g.top, 4, by - 10 - g.top }; pxui_scrollbar(sb, m->n, vis, &top, &in); }
        }
        gx_end();
        if (busy) { busy = 0; g_kbs[cur] = speed(cur); memset(&in, 0, sizeof in); in.key = -1; continue; }
        if (act) {
            if (act == 1) busy = 1;
            if (act == 2) { memset(g_known, 0, sizeof g_known); }
            memset(&in, 0, sizeof in); in.key = -1;
            if (act == 3) { desktop_open_path("/USB"); }
            continue;
        }
        /* v0.9.20.2: a stick plugged in or taken out: the disks again */
        while (!pxui_wait_max(&in, 400) && usb_hotplug_settled() == usb_seen) { }
        if (usb_hotplug_settled() != usb_seen) {
            usb_seen = usb_hotplug_settled();
            memset(g_known, 0, sizeof g_known); memset(g_kbs, 0, sizeof g_kbs);
        }
        int k = in.key;
        if (k == KEY_RESIZE) continue;
        if (gx_quit(k)) break;
        if (k == KEY_UP && cur > 0) { cur--; top = 0; }
        if (k == KEY_DOWN && cur < n - 1) { cur++; top = 0; }
        if ((k == 's' || k == 'S') && cur >= 0) busy = 1;
        if (k == 'r' || k == 'R') memset(g_known, 0, sizeof g_known);
    }
    pxui_take_wheel(0);
}
