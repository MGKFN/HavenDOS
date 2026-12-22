/* ════════════════════════════════════════════════════════════════════
   shell/crashcmd.c -- the `crash` command.  v0.8.8.4.

   THIS COMMAND EXISTS TO MAKE THE RECOVERY PATH TESTABLE.

   kernel/appguard.c catches a CPU exception raised inside an app and
   returns to the desktop instead of painting KERNEL PANIC. That is a
   piece of code which, by construction, only ever runs when something
   has already gone wrong -- so if it is never deliberately triggered
   it ships having never executed once.

   That is precisely the shape of the bug that cost v0.8.8.1 its
   Miller-Rabin: `for(r = 0; r < 1; r++)` sat in the tree passing every
   test, because no test ever asked for more than one round. A recovery
   path with no way to provoke it is worse, because the first time it
   runs is the first time it is needed.

   So: `crash` faults on purpose, in each of the ways an app can.

   ── WHY THIS IS NOT A HIDDEN COMMAND ────────────────────────────────

   It is in `help` and it tab-completes. A command that crashes the
   program it is typed into is alarming, and the way to handle that is
   to say so plainly before doing it, not to hide the command and hope.
   Each form prints what it is about to do and what should happen, so
   the screen says whether the result was the intended one.

   ── WHAT IT PROVES, AND WHAT IT CANNOT ──────────────────────────────

   Typed in the Shell app, the Shell was launched through
   desktop_run_app(), so the guard is armed and the fault should come
   back to the desktop with "Program stopped". That tests the whole
   path: the exception, isr_handler()'s hand-off, the stack switch, the
   return, and the desktop's redraw.

   Typed at the BOOT CONSOLE -- the shell before the desktop starts --
   nothing armed a guard, and it panics. That is not a bug and the
   command says so up front: there is no desktop to go back to, and a
   fake recovery that returned into a frame nobody saved would be the
   more dangerous answer.

   `crash df` is excluded from the guard on purpose. A double fault
   means the CPU could not deliver an earlier exception, usually
   because the stack has gone, and the handler that would recover has
   no stack to run on either. include/appguard.h says so; this is how
   you watch it be true.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/appguard.h"
#include "../include/machine_asm.h"

static void up(const char *s){ vga_puts(s); }

static void putu(uint32_t v){
    char b[12]; int n=0;
    if(!v) b[n++]='0';
    while(v){ b[n++]=(char)('0'+v%10); v/=10; }
    while(n) vga_putchar(b[--n]);
}

/* ── the faults ──────────────────────────────────────────────────────
   Each is written so the compiler cannot fold it away. A divide by a
   literal zero is a compile error, and a store to a literal null is
   undefined behaviour the optimiser is entitled to delete -- so the
   values go through volatile. The point is to reach the CPU. */

static void fault_divide(void)
{
    volatile int zero = 0;
    volatile int n    = 1;
    n = n / zero;                 /* #DE, exception 0 */
    (void)n;
}

static void fault_null(void)
{
    volatile uint32_t *p = (volatile uint32_t *)0;
    *p = 0xDEAD;                  /* #PF, exception 14 -- page 0 is
                                     deliberately left unmapped */
}

static void fault_opcode(void)
{
    /* ud2: the one instruction the architecture guarantees will always
       raise #UD. Not a random byte sequence, which might decode into
       something that runs. */
    __asm__ __volatile__("ud2");
}

static void fault_wild(void)
{
    /* A call through a wild pointer, which is what a corrupted vtable
       or a freed callback actually looks like. It faults on
       INSTRUCTION FETCH rather than on a data access, which is a
       different path through the CPU than `crash null` takes.

       ── WHY NOT 0xF0000000, WHICH THIS USED TO BE ───────────────────

       FOUND BY BOOTING IT. The first version called 0xF0000000 on the
       reasoning that it is far above installed RAM. It did not fault.
       This kernel has ONE page directory with a FLAT 4 GB IDENTITY
       MAPPING -- include/appguard.h says so in the course of
       explaining why this is not a sandbox -- so 0xF0000000 is a
       perfectly valid linear address. The call went there, read
       whatever the chipset returns for unbacked physical memory, and
       executed it. What happened next was not a clean exception and
       not reproducible.

       An address being outside RAM does not make it unmapped. The
       first page IS unmapped, which is what makes `crash null` work,
       so a wild call belongs in it too -- not at 0, so that this is
       visibly a different vector from the null write rather than the
       same one spelled differently. */
    void (*fn)(void) = (void (*)(void))0x00000010u;
    fn();
}

static void fault_stack(void)
{
    /* ── THE ONE THE GUARD CANNOT SAVE YOU FROM ──────────────────────

       MEASURED, in harness/appguard_boot.py. This was written
       expecting a double fault, on the reasoning that once the stack
       is gone the CPU has nowhere to push an exception frame. What
       actually happens on this machine is worse and more instructive.

       The stack walks DOWN through mapped memory for a long way
       before it reaches anything unmapped, and everything it passes
       through is written with zeroes: the heap, the console's shadow
       buffer, whatever else is below it. By the time any fault
       arrives, the damage is done. The observed result is a screen of
       corrupted glyphs and a machine that stops responding -- no
       panic, no recovery window, nothing to read.

       That is precisely the row include/appguard.h calls NOT caught:

         "a write to kernel memory that SUCCEEDS. If an app corrupts
          the heap, the VFS table or another app's state and then
          returns normally, the guard never fires and the damage is
          already done."

       This is kept, not removed, because it is the only thing in the
       tree that demonstrates that limit instead of asserting it. It
       is labelled as what it is: a vector that requires a reboot. */
#ifdef __x86_64__
    __asm__ __volatile__(
        "1: pushq $0\n"
        "   jmp 1b\n");
#else
    __asm__ __volatile__(
        "1: pushl $0\n"
        "   jmp 1b\n");
#endif
}

/* ── v0.9.19.3: the system-wide ones (Kyan: "some way to force" a kernel
   panic, an app crash and a system crash, to test them) ───────────── */

/* A real KERNEL PANIC: the same null write, with the app guard put down
   first, so nothing catches it and the panic screen is what you get. */
static void fault_panic(void)
{
    appguard_leave();
    fault_null();
}

/* The machine resets: an empty interrupt table, then an interrupt. The
   CPU cannot deliver it, cannot deliver the double fault either, and
   gives up (a triple fault) -- which every PC turns into a reset. */
static void fault_reboot(void){ machine_triple_fault(); }

/* The machine stops: interrupts off, then halt, forever. Nothing can
   answer -- not the keyboard, not the mouse, not the clock. A hung
   driver looks like this. Only the power button gets out. */
static void fault_hang(void){ machine_park(); }

/* Memory runs out: 1 MB at a time until the heap says no, then all of
   it back. Shows how much there was, and that asking for more than
   there is returns "no" instead of crashing. */
extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
static uint32_t fault_oom(void)
{
    static void *blk[4096];
    uint32_t n = 0;
    while(n < 4096){ void *p = kmalloc(1024u * 1024u); if(!p) break; blk[n++] = p; }
    for(uint32_t i = 0; i < n; i++) kfree(blk[i]);
    return n;
}

static void explain_where(void)
{
    if(appguard_armed()){
        vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
        up("  The app guard is armed for \"");
        up(appguard_name());
        up("\".\n");
        vga_set_color(VGA_WHITE, VGA_BLACK);
        up("  This should close this app and return to the desktop,\n");
        up("  which will say the program stopped. The machine keeps\n");
        up("  running and 'dmesg' afterwards has the exception in it.\n");
    } else {
        vga_set_color(VGA_YELLOW, VGA_BLACK);
        up("  NO GUARD IS ARMED -- this will panic.\n");
        vga_set_color(VGA_WHITE, VGA_BLACK);
        up("  You are at the boot console, not in an app launched from\n");
        up("  the desktop, so there is no saved frame to return to.\n");
        up("  That is the intended behaviour, not a failure: start the\n");
        up("  desktop, open the Shell from it, and type this there to\n");
        up("  see the recovery instead.\n");
    }
    up("\n");
}

static void usage(void)
{
    up("crash -- fault on purpose, to test the app guard\n\n");
    up("  crash where     is a guard armed right now? faults nothing\n");
    up("  crash div       divide by zero          (#DE)\n");
    up("  crash null      write through a null    (#PF)\n");
    up("  crash opcode    an invalid instruction  (#UD)\n");
    up("  crash wild      call a wild pointer     (#PF)\n");
    vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
    up("  crash stack     run the stack off its end\n");
    up("  crash panic     a fault with no guard: the KERNEL PANIC screen\n");
    up("  crash reboot    a triple fault: the PC resets at once\n");
    up("  crash hang      interrupts off, halt: the machine freezes\n");
    up("  crash memory    take memory until there is none, give it back\n");
    vga_set_color(VGA_WHITE, VGA_BLACK);
    up("                  -- THIS ONE NEEDS A REBOOT. It overwrites\n");
    up("                     memory below the stack on its way down,\n");
    up("                     and the guard catches faults, not\n");
    up("                     damage. Measured: no panic, no recovery,\n");
    up("                     a corrupted screen and a wedged machine.\n");
    up("                     It is here because it is the only thing\n");
    up("                     that DEMONSTRATES that limit.\n\n");
    vga_set_color(VGA_DARK_GREY, VGA_BLACK);
    up("  The recovery path only ever runs when something has already\n");
    up("  gone wrong, so without this it would ship never having run.\n");
    vga_set_color(VGA_WHITE, VGA_BLACK);
    up("\n  recovered so far this boot: ");
    putu(appguard_crash_count());
    up("\n");
}

void cmd_crash(const char *arg1)
{
    if(!arg1 || !arg1[0]){ usage(); return; }

    /* `where` answers the question without faulting. It exists because
       the warning printed by a faulting form is immediately painted
       over by the panic screen it warned about -- so the only way to
       READ it is a form that stops there. */
    if(!strcmp(arg1,"where")){
        explain_where();
        up("  recovered so far this boot: ");
        putu(appguard_crash_count());
        up("\n");
        return;
    }

    if(!strcmp(arg1,"div")){
        up("Dividing by zero.\n\n"); explain_where(); fault_divide();
    } else if(!strcmp(arg1,"null")){
        up("Writing through a null pointer.\n\n"); explain_where(); fault_null();
    } else if(!strcmp(arg1,"opcode")){
        up("Executing ud2.\n\n"); explain_where(); fault_opcode();
    } else if(!strcmp(arg1,"wild")){
        up("Calling through 0xF0000000.\n\n"); explain_where(); fault_wild();
    } else if(!strcmp(arg1,"panic")){
        up("Faulting with the guard down: expect the KERNEL PANIC screen.\n"); fault_panic();
    } else if(!strcmp(arg1,"reboot")){
        up("Triple fault: the PC resets.\n"); fault_reboot();
    } else if(!strcmp(arg1,"hang")){
        up("Freezing the machine. Hold the power button to get out.\n"); fault_hang();
    } else if(!strcmp(arg1,"memory")){
        up("Taking memory 1 MB at a time...\n");
        uint32_t mb = fault_oom();
        up("  got "); putu(mb); up(" MB before the heap said no, and gave it all back.\n");
        return;
    } else if(!strcmp(arg1,"stack")){
        up("Running the stack off its end.\n\n");
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        up("  THE GUARD CANNOT CATCH THIS AND YOU WILL NEED TO REBOOT.\n");
        vga_set_color(VGA_WHITE, VGA_BLACK);
        up("  The stack overwrites memory on its way down, so the\n");
        up("  damage is done before any fault arrives. Expect a\n");
        up("  corrupted screen and a machine that stops answering --\n");
        up("  not a panic, and not a recovery.\n\n");
        fault_stack();
    } else {
        vga_set_color(VGA_YELLOW, VGA_BLACK);
        up("crash: no such fault: "); up(arg1); up("\n");
        vga_set_color(VGA_WHITE, VGA_BLACK);
        usage();
        return;
    }

    /* Reached only if the fault did not happen, which would itself be
       news: it means the compiler folded it away or the CPU did not
       raise. Said out loud rather than returning quietly. */
    vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
    up("\ncrash: the fault did NOT happen -- this is a problem with the\n");
    up("test, not good news. Report it.\n");
    vga_set_color(VGA_WHITE, VGA_BLACK);
}

/* ════════════════════════════════════════════════════════════════════
   v0.9.19.3: CRASH TESTER -- the same faults as buttons, in a window.
   The app ones come back to the desktop ("Program stopped"); the
   system ones ask first, because they end the session.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/pxgx.h"
#include "../include/wm.h"
#include "../include/keys.h"
extern int keyboard_waitchar(void);
static const struct { const char *name, *what; int sys; } g_ct[] = {
    { "Divide by zero",     "The app divides by 0 (#DE). The guard catches it: back to the desktop.", 0 },
    { "Null pointer",       "The app writes to address 0 (#PF). Caught: back to the desktop.",       0 },
    { "Bad instruction",    "The app runs ud2 (#UD). Caught: back to the desktop.",                  0 },
    { "Wild pointer",       "The app calls into unmapped memory (#PF). Caught.",                     0 },
    { "Out of memory",      "Takes memory 1 MB at a time until none is left, then gives it back.",   0 },
    { "Kernel panic",       "A fault with no guard: the KERNEL PANIC screen. Restart after.",        1 },
    { "Freeze",             "Interrupts off, halt: nothing answers. Hold the power button.",         1 },
    { "Reboot (triple fault)", "The CPU gives up and the PC resets at once.",                        1 },
    { "Stack overflow",     "Runs the stack off its end: memory is trashed, the machine wedges.",    1 },
};
#define NCT ((int)(sizeof g_ct / sizeof g_ct[0]))
static void ct_run(int i){
    switch(i){
    case 0: fault_divide(); break;
    case 1: fault_null(); break;
    case 2: fault_opcode(); break;
    case 3: fault_wild(); break;
    case 5: fault_panic(); break;
    case 6: fault_hang(); break;
    case 7: fault_reboot(); break;
    case 8: fault_stack(); break;
    }
}
void app_crashtest(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()){
        usage(); up("\nPress a key.\n"); keyboard_waitchar(); return;
    }
    pxui_end();
    int top = 0; char msg[80] = "";
    for(;;){
        if(!gx_begin(&g, "Crash Tester", "For testing: each button breaks something on purpose   Wheel or arrows scroll   Esc closes")) break;
        char rc[12]; gx_u2s(appguard_crash_count(), rc); gx_chip(&g, "Caught this boot", rc);
        int rh = px_text_h(g.fp, 1) + px_text_h(g.fp - 1, 0) + 22, y = g.top;
        int fit = (g.bot - g.top) / rh; if(fit < 1) fit = 1;
        if(in.wheel){ top -= in.wheel; }
        if(top > NCT - fit) top = NCT - fit;
        if(top < 0) top = 0;
        int run = -1;
        for(int i = top; i < NCT && y + rh <= g.bot; i++, y += rh){
            uint32_t cb = g.card;
            px_round(18, y, g.W - 36, rh - 6, 12, cb, g.bg);
            px_round(30, y + (rh - 6) / 2 - 5, 10, 10, 5, g_ct[i].sys ? 0xff453a : 0xff9f0a, cb);
            px_text(50, y + 8, g_ct[i].name, g.fp, 1, g.tx, cb, g.W - 220);
            px_text(50, y + 10 + px_text_h(g.fp, 1), g_ct[i].what, g.fp - 1, 0, g.mu, cb, g.W - 220);
            int bw = gx_button_w(&g, "Run");
            if(gx_button(&g, g.W - 30 - bw, y + (rh - 6 - px_text_h(g.fp, 1) - 14) / 2, "Run", g_ct[i].sys, &in)) run = i;
        }
        if(NCT > fit){ prect_t sb = { g.W - 12, g.top, 4, fit * rh - 6 }; pxui_scrollbar(sb, NCT, fit, &top, &in); }
        if(msg[0]) px_text(18, g.bot - px_text_h(g.fp, 0) + 4, msg, g.fp, 0, 0x30d158, g.bg, g.W - 36);
        gx_end();
        if(run >= 0){
            memset(&in, 0, sizeof in); in.key = -1;
            if(g_ct[run].sys){
                static const char *const b[2] = { "Cancel", "Do it" };
                if(pxui_dialog(g_ct[run].name, "This ends the session: anything unsaved is lost. Go ahead?", b, 2) != 1) continue;
            }
            if(run == 4){
                uint32_t mb = fault_oom();
                strcpy(msg, "Out of memory: got "); char m[12]; gx_u2s(mb, m); strcat(msg, m);
                strcat(msg, " MB before the heap said no, and gave it all back.");
                continue;
            }
            ct_run(run);
            continue;
        }
        pxui_take_wheel(1);
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == KEY_DOWN) top++;
        if(k == KEY_UP) top--;
    }
    pxui_take_wheel(0);
}
