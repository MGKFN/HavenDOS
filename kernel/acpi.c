/* kernel/acpi.c -- v0.9.15: just enough ACPI to switch the machine off.

   Kyan, 7 Dec: "shutdown doesn't work" on the HP. machine_poweroff() only
   ever knew three emulator ports (QEMU 0x604, Bochs 0xB004, VirtualBox
   0x4004); on real silicon none exists and it said so. Real power-off is
   ACPI S5:

     1. find the FADT ("FACP"): it names the PM1a/PM1b control ports, the
        SMI command port and the value that switches ACPI mode on, and
        where the DSDT is;
     2. find \_S5 in the DSDT: a package whose first two numbers are the
        SLP_TYP values for PM1a and PM1b;
     3. write SLP_TYP, then SLP_EN, to the control port(s).

   WHERE THE TABLES ARE. On a BIOS machine (and QEMU) the RSDP is in the
   BIOS area 0xE0000-0xFFFFF. On UEFI -- the HP -- it may not be: GRUB's
   multiboot1 hand-over has no RSDP, but the memory map it does pass marks
   the firmware's ACPI regions (type 3 "reclaimable", type 4 "NVS"), and
   the FADT lives in them. So both are searched for a FACP with a valid
   checksum. No AML interpreter: \_S5 is a constant package in every
   firmware we know of, and reading it as bytes is what small kernels do.

   No real machine has been tested yet; `acpi` prints what was found. */
#include "types.h"
#include "io.h"
#include "klog.h"
#include "../include/acpi.h"

#define MAX_REGIONS 16
static struct { uint32_t base, len; } g_reg[MAX_REGIONS];
static int g_nreg;

static int      g_ok;              /* FADT and \_S5 found */
static uint32_t g_fadt, g_dsdt;
static uint16_t g_pm1a, g_pm1b, g_pm1a_evt;
static uint32_t g_smi;
static uint8_t  g_acpi_enable;
static int      g_typa = -1, g_typb = -1;
static const char *g_where = "not searched";

void acpi_note_region(uint64_t base, uint64_t len, uint32_t type)
{
    if (type != 3 && type != 4) return;
    if (base >= 0x100000000ULL || g_nreg >= MAX_REGIONS) return;
    if (base + len > 0x100000000ULL) len = 0x100000000ULL - base;
    g_reg[g_nreg].base = (uint32_t)base;
    g_reg[g_nreg].len  = (uint32_t)len;
    g_nreg++;
}

static int sum_ok(const uint8_t *p, uint32_t n)
{
    uint8_t s = 0;
    for (uint32_t i = 0; i < n; i++) s = (uint8_t)(s + p[i]);
    return s == 0;
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

/* a table header at a: signature, length sane, checksum good */
static int table_at(uint32_t a, const char *sig, uint32_t maxlen)
{
    const uint8_t *p = (const uint8_t *)a;
    if (p[0] != (uint8_t)sig[0] || p[1] != (uint8_t)sig[1] ||
        p[2] != (uint8_t)sig[2] || p[3] != (uint8_t)sig[3]) return 0;
    uint32_t len = rd32(p + 4);
    if (len < 36 || len > maxlen) return 0;
    return sum_ok(p, len);
}

/* the FADT through an RSDP (BIOS area): RSDT entries */
static uint32_t fadt_via_rsdp(void)
{
    for (uint32_t a = 0xE0000; a < 0x100000; a += 16) {
        const uint8_t *p = (const uint8_t *)a;
        if (p[0] != 'R' || p[1] != 'S' || p[2] != 'D' || p[3] != ' ' ||
            p[4] != 'P' || p[5] != 'T' || p[6] != 'R' || p[7] != ' ') continue;
        if (!sum_ok(p, 20)) continue;
        uint32_t rsdt = rd32(p + 16);
        if (!rsdt || !table_at(rsdt, "RSDT", 1u << 16)) continue;
        uint32_t n = (rd32((const uint8_t *)rsdt + 4) - 36) / 4;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t t = rd32((const uint8_t *)rsdt + 36 + i * 4);
            if (t && table_at(t, "FACP", 1u << 12)) { g_where = "the RSDP (BIOS area)"; return t; }
        }
    }
    return 0;
}

/* the FADT anywhere in the firmware's ACPI regions (UEFI) */
static uint32_t fadt_in_regions(void)
{
    for (int r = 0; r < g_nreg; r++) {
        uint32_t a = g_reg[r].base, e = g_reg[r].base + g_reg[r].len;
        if (e < a) e = 0xFFFFFFF0u;
        for (; a + 36 <= e; a += 4)
            if (table_at(a, "FACP", 1u << 12)) { g_where = "the memory map's ACPI regions"; return a; }
    }
    return 0;
}

/* \_S5 in an AML table: NameOp "_S5_" PackageOp PkgLength NumElements a b */
static int s5_in(uint32_t tab)
{
    const uint8_t *p = (const uint8_t *)tab;
    uint32_t len = rd32(p + 4);
    for (uint32_t i = 36; i + 8 < len; i++) {
        if (p[i] != '_' || p[i + 1] != 'S' || p[i + 2] != '5' || p[i + 3] != '_') continue;
        /* NameOp (0x08) before it, perhaps with a root '\' */
        if (!(p[i - 1] == 0x08 || (p[i - 1] == '\\' && p[i - 2] == 0x08))) continue;
        uint32_t k = i + 4;
        if (p[k] != 0x12) continue;                    /* PackageOp */
        k++;
        k += (uint32_t)((p[k] >> 6) & 3) + 1;          /* PkgLength */
        k++;                                           /* NumElements */
        int v[2];
        for (int e = 0; e < 2; e++) {
            uint8_t op = p[k];
            if (op == 0x0A) { v[e] = p[k + 1]; k += 2; }       /* BytePrefix */
            else if (op == 0x00 || op == 0x01) { v[e] = op; k++; }   /* Zero, One */
            else if (op == 0x0B) { v[e] = p[k + 1]; k += 3; }  /* WordPrefix */
            else if (op == 0x0C) { v[e] = p[k + 1]; k += 5; }  /* DWordPrefix */
            else return 0;
        }
        g_typa = v[0] & 7; g_typb = v[1] & 7;
        return 1;
    }
    return 0;
}

void acpi_init(void)
{
    uint32_t f = fadt_via_rsdp();
    if (!f) f = fadt_in_regions();
    if (!f) {
        g_where = "nowhere (no RSDP in the BIOS area, no FACP in ACPI regions)";
        klog(KLOG_WARN, "ACPI: no FADT found -- power off falls back to emulator ports");
        return;
    }
    const uint8_t *p = (const uint8_t *)f;
    uint32_t len = rd32(p + 4);
    g_fadt = f;
    g_dsdt = rd32(p + 40);
    if (len >= 148) {
        uint32_t lo = rd32(p + 140), hi = rd32(p + 144);
        if (!g_dsdt && lo && !hi) g_dsdt = lo;
    }
    g_smi        = rd32(p + 48);
    g_acpi_enable = p[52];
    g_pm1a_evt   = (uint16_t)rd32(p + 56);
    g_pm1a       = (uint16_t)rd32(p + 64);
    g_pm1b       = (uint16_t)rd32(p + 68);
    /* ACPI 2+: the 64-bit I/O-space addresses, when the old fields are 0 */
    if (!g_pm1a && len >= 184 && p[172] == 1) g_pm1a = rd16(p + 176);
    if (!g_pm1b && len >= 196 && p[184] == 1) g_pm1b = rd16(p + 188);
    if (g_dsdt && table_at(g_dsdt, "DSDT", 1u << 22)) s5_in(g_dsdt);
    g_ok = g_pm1a && g_typa >= 0;
    if (g_ok)
        klog(KLOG_OK, "ACPI: FADT via %s, PM1a 0x%x PM1b 0x%x, \\_S5 %u/%u",
             g_where, (uint32_t)g_pm1a, (uint32_t)g_pm1b, (uint32_t)g_typa, (uint32_t)g_typb);
    else
        klog(KLOG_WARN, "ACPI: FADT via %s but %s", g_where,
             !g_pm1a ? "no PM1a control port" : "no \\_S5 in the DSDT");
}

int acpi_can_poweroff(void) { return g_ok; }

/* ── v0.9.18: the RSDP, for the interpreter (kernel/acpi_host.c) ──────
   1. a copy handed over by a Multiboot 2 loader (tags 14/15);
   2. the BIOS area, 0xE0000-0xFFFFF;
   3. the memory map's ACPI regions, on 16-byte boundaries;
   4. failing that, an XSDT or RSDT found in those regions, and an RSDP
      built here pointing at it (GRUB's Multiboot 1 hand-over on UEFI
      passes no RSDP, and the firmware's own copy may sit in memory the
      map calls something else). */
static uint8_t  g_rsdp_copy[40] __attribute__((aligned(16)));
static uint32_t g_rsdp;
static const char *g_rsdp_where = "not found";

void acpi_note_rsdp(const uint8_t *p, uint32_t len)
{
    if (len > sizeof g_rsdp_copy) len = sizeof g_rsdp_copy;
    if (len < 20 || p[0] != 'R' || p[1] != 'S' || p[2] != 'D') return;
    for (uint32_t i = 0; i < len; i++) g_rsdp_copy[i] = p[i];
    g_rsdp = (uint32_t)(uintptr_t)g_rsdp_copy;
    g_rsdp_where = "the boot loader";
}

static int rsdp_ok(const uint8_t *p)
{
    if (p[0] != 'R' || p[1] != 'S' || p[2] != 'D' || p[3] != ' ' ||
        p[4] != 'P' || p[5] != 'T' || p[6] != 'R' || p[7] != ' ') return 0;
    return sum_ok(p, 20);
}

uint32_t acpi_rsdp(void)
{
    if (g_rsdp) return g_rsdp;
    for (uint32_t a = 0xE0000; a < 0x100000; a += 16)
        if (rsdp_ok((const uint8_t *)a)) { g_rsdp_where = "the BIOS area"; return g_rsdp = a; }
    for (int r = 0; r < g_nreg; r++) {
        uint32_t a = (g_reg[r].base + 15u) & ~15u, e = g_reg[r].base + g_reg[r].len;
        if (e < a) e = 0xFFFFFFF0u;
        for (; a + 36 <= e; a += 16)
            if (rsdp_ok((const uint8_t *)a)) { g_rsdp_where = "an ACPI region"; return g_rsdp = a; }
    }
    for (int pass = 0; pass < 2; pass++) {
        const char *sig = pass == 0 ? "XSDT" : "RSDT";
        for (int r = 0; r < g_nreg; r++) {
            uint32_t a = g_reg[r].base, e = g_reg[r].base + g_reg[r].len;
            if (e < a) e = 0xFFFFFFF0u;
            for (; a + 36 <= e; a += 4) {
                if (!table_at(a, sig, 1u << 16)) continue;
                uint8_t *q = g_rsdp_copy;
                for (int i = 0; i < 36; i++) q[i] = 0;
                const char *m = "RSD PTR HAVEND";
                for (int i = 0; i < 14; i++) q[i] = (uint8_t)m[i];
                q[15] = pass == 0 ? 2 : 0;
                if (pass == 0) {
                    q[16] = 0; q[17] = 0; q[18] = 0; q[19] = 0;
                    q[20] = 36; q[24] = (uint8_t)a; q[25] = (uint8_t)(a >> 8);
                    q[26] = (uint8_t)(a >> 16); q[27] = (uint8_t)(a >> 24);
                } else {
                    q[16] = (uint8_t)a; q[17] = (uint8_t)(a >> 8);
                    q[18] = (uint8_t)(a >> 16); q[19] = (uint8_t)(a >> 24);
                }
                uint8_t sum = 0; for (int i = 0; i < 20; i++) sum = (uint8_t)(sum + q[i]);
                q[8] = (uint8_t)(0 - sum);
                if (pass == 0) {
                    sum = 0; for (int i = 0; i < 36; i++) sum = (uint8_t)(sum + q[i]);
                    q[32] = (uint8_t)(0 - sum);
                }
                g_rsdp_where = pass == 0 ? "an XSDT in an ACPI region" : "an RSDT in an ACPI region";
                return g_rsdp = (uint32_t)(uintptr_t)q;
            }
        }
    }
    return 0;
}
const char *acpi_rsdp_where(void) { return g_rsdp_where; }

/* A table by its name, through the RSDP's list; 0: there is none, or it is
   above 4 GB. Works without the interpreter (`noacpi`). */
uint32_t acpi_table(const char *sig)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)acpi_rsdp();
    if (!p) return 0;
    uint32_t x = p[15] >= 2 && !rd32(p + 28) ? rd32(p + 24) : 0;
    int wide = x && table_at(x, "XSDT", 1u << 16);
    if (!wide) { x = rd32(p + 16); if (!x || !table_at(x, "RSDT", 1u << 16)) return 0; }
    uint32_t len = rd32((const uint8_t *)(uintptr_t)x + 4), step = wide ? 8 : 4;
    for (uint32_t i = 36; i + step <= len; i += step) {
        const uint8_t *e = (const uint8_t *)(uintptr_t)x + i;
        uint32_t t = rd32(e);
        if (t && !(wide && rd32(e + 4)) && table_at(t, sig, 1u << 20)) return t;
    }
    return 0;
}

void acpi_describe(void (*line)(const char *s))
{
    static char b[160];
    #define P(...) do { klog_snprintf(b, (int)sizeof b, __VA_ARGS__); line(b); } while (0)
    P("FADT        %s", g_fadt ? "found" : "not found");
    P("found via   %s", g_where);
    if (g_fadt) {
        P("FADT at     0x%x   DSDT at 0x%x", g_fadt, g_dsdt);
        P("PM1a_CNT    0x%x   PM1b_CNT 0x%x", (uint32_t)g_pm1a, (uint32_t)g_pm1b);
        P("SMI_CMD     0x%x   ACPI_ENABLE 0x%x", g_smi, (uint32_t)g_acpi_enable);
        if (g_typa >= 0) P("\\_S5        SLP_TYPa %d  SLP_TYPb %d", g_typa, g_typb);
        else             P("\\_S5        not found in the DSDT");
    }
    P("regions     %d ACPI region(s) in the memory map", g_nreg);
    P("power off   %s", g_ok ? "ACPI S5" : "emulator ports only");
    #undef P
}

static void s5_write(uint16_t port, int typ)
{
    uint16_t v = inw(port);
    v = (uint16_t)((v & ~(0x1C00 | 0x2000)) | ((typ & 7) << 10));
    outw(port, v);
    outw(port, (uint16_t)(v | 0x2000));            /* SLP_EN */
}

void acpi_poweroff(void)
{
    if (!g_ok) return;
    __asm__ volatile("cli");
    /* ACPI mode on, if the firmware left it in legacy mode */
    if (!(inw(g_pm1a) & 1) && g_smi && g_acpi_enable) {
        outb((uint16_t)g_smi, g_acpi_enable);
        for (int i = 0; i < 300000 && !(inw(g_pm1a) & 1); i++) io_wait();
    }
    if (g_pm1a_evt) outw(g_pm1a_evt, 0x8000);    /* clear WAK_STS */
    s5_write(g_pm1a, g_typa);
    if (g_pm1b) s5_write(g_pm1b, g_typb);
    for (int i = 0; i < 200000; i++) io_wait();   /* it should be dark by now */
}
