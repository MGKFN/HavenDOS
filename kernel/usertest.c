/* kernel/usertest.c -- `ring3 test`: small programs that try to break out.

   Each is a few instructions, copied to USER_BASE and run there, and each
   has one right ending. The last check is that they left no memory behind.
   The first, ut_ping, also runs at every start (userland_init()). */
#include "../include/userland.h"
#include "../include/vga.h"
#include "../include/task.h"
#include "../include/kpoll.h"

/* The two machines differ in the names of registers and nothing else. */
#ifdef __x86_64__
#define AX "%rax"
#define SP "%rsp"
#define A0 "%rdi"
#define A1 "%rsi"
#define K1 "%rbx"
#define K2 "%r12"
#define MV "movq "
#define CMP "cmpq "
#define SUB "subq "
#else
#define AX "%eax"
#define SP "%esp"
#define A0 "%ebx"
#define A1 "%ecx"
#define K1 "%esi"
#define K2 "%edi"
#define MV "movl "
#define CMP "cmpl "
#define SUB "subl "
#endif
#define CALL(n)  "movl $" #n ", %eax\n int $0x80\n"
#define EXIT_AX  MV AX ", " A0 "\n" CALL(1) "ud2\n"
#define EXIT(n)  MV "$" #n ", " A0 "\n" CALL(1) "ud2\n"
#define PROG(name, body) \
    __asm__(".section .rodata\n.globl " #name "\n" #name ":\n" body ".globl " #name "_end\n" #name "_end:\n.text\n"); \
    extern const uint8_t name[], name##_end[];

PROG(ut_ping,   CALL(0) EXIT_AX)
/* 0x100000 is the kernel's first byte */
PROG(ut_read,   "movl 0x100000, %eax\n" EXIT(0))
PROG(ut_write,  "movl $0, 0x100000\n" EXIT(0))
PROG(ut_jump,   "movl $0x100000, %eax\n jmp *" AX "\n")
PROG(ut_null,   "movl 0, %eax\n" EXIT(0))
PROG(ut_cli,    "cli\n" EXIT(0))
PROG(ut_port,   "inb $0x60, %al\n" EXIT(0))
PROG(ut_cr3,    "mov %cr3, " AX "\n" EXIT(0))
PROG(ut_int,    "int $0x20\n" EXIT(0))
PROG(ut_div,    "xorl %edx, %edx\n movl $1, %eax\n xorl %ecx, %ecx\n divl %ecx\n" EXIT(0))
PROG(ut_self,   "call 1f\n1: pop " K1 "\n movb $0, (" K1 ")\n" EXIT(0))
PROG(ut_stackx, "movl $0x90909090, -64(" SP ")\n lea -64(" SP "), " AX "\n jmp *" AX "\n")
/* SYS_WRITE of the kernel's memory; of a piece that runs off the stack; and
   SYS_FREE of the kernel's */
PROG(ut_leak,   MV "$0x100000, " A0 "\n" MV "$16, " A1 "\n" CALL(3) EXIT_AX)
PROG(ut_over,   MV SP ", " A0 "\n" MV "$4000, " A1 "\n" CALL(3) EXIT_AX)
PROG(ut_free,   MV "$0x100000, " A0 "\n" CALL(11) EXIT_AX)
PROG(ut_nocall, CALL(9999) EXIT_AX)
/* two pieces: both can be used, and one goes back */
PROG(ut_alloc,  MV "$5000, " A0 "\n" CALL(10) MV AX ", " K1 "\n"
                MV "$100, " A0 "\n" CALL(10) MV AX ", " K2 "\n"
                "movl $30, 4996(" K1 ")\n movl $12, (" K2 ")\n"
                MV K1 ", " A0 "\n" CALL(11)
                "testl %eax, %eax\n jnz 1f\n movl (" K2 "), %eax\n addl $30, %eax\n1:\n" EXIT_AX)
PROG(ut_after,  MV "$100, " A0 "\n" CALL(10) MV AX ", " K1 "\n" MV AX ", " A0 "\n" CALL(11) "movl (" K1 "), %eax\n" EXIT(0))
/* what is in the registers and the FPU is still there after a sleep, in
   which the kernel and other tasks have run */
PROG(ut_keep,   "movl $77, %ebp\n movl $1234, %edx\n" MV "$30, " A0 "\n pushf\n fld1\n fadd %st(0), %st(0)\n" CALL(9)
                "cmpl $77, %ebp\n jne 1f\n cmpl $1234, %edx\n jne 1f\n" CMP "$30, " A0 "\n jne 1f\n"
                "fistpl (" SP ")\n cmpl $2, (" SP ")\n jne 1f\n" EXIT(5) "1:\n" EXIT(6))
PROG(ut_loop,   "1: jmp 1b\n")
/* two of these run at once: each counts in its own memory, at the same
   address, now without a call and now with one */
PROG(ut_busy,   "movl $40, %ebp\n"
                "1: movl $0, -64(" SP ")\n movl $1000000, %edx\n"
                "2: incl -64(" SP ")\n decl %edx\n jnz 2b\n"
                "cmpl $1000000, -64(" SP ")\n jne 3f\n"
                MV "$1, " A0 "\n" CALL(9) "decl %ebp\n jnz 1b\n" EXIT(5) "3:\n" EXIT(6))

#define P(n) n, n##_end
static const struct {
    const char *what;
    const uint8_t *at, *end;
    int how, val;                         /* the exit code, or the exception */
} g_test[] = {
    { "calls the kernel and ends",             P(ut_ping),   UR_EXIT,  0x4841564E },
    { "reads the kernel's memory",             P(ut_read),   UR_FAULT, 14 },
    { "writes to the kernel's memory",         P(ut_write),  UR_FAULT, 14 },
    { "jumps into the kernel",                 P(ut_jump),   UR_FAULT, 14 },
    { "reads address 0",                       P(ut_null),   UR_FAULT, 14 },
    { "turns interrupts off",                  P(ut_cli),    UR_FAULT, 13 },
    { "reads the keyboard's port",             P(ut_port),   UR_FAULT, 13 },
    { "reads a control register",              P(ut_cr3),    UR_FAULT, 13 },
    { "fakes a timer interrupt",               P(ut_int),    UR_FAULT, 13 },
    { "divides by zero",                       P(ut_div),    UR_FAULT, 0 },
    { "changes its own code",                  P(ut_self),   UR_FAULT, 14 },
    { "runs code on its stack",                P(ut_stackx), UR_FAULT, 14 },
    { "asks to print the kernel's memory",     P(ut_leak),   UR_EXIT,  -1 },
    { "asks to print past its own memory",     P(ut_over),   UR_EXIT,  -1 },
    { "gives back memory that is not its own", P(ut_free),   UR_EXIT,  -1 },
    { "makes a call that does not exist",      P(ut_nocall), UR_EXIT,  -1 },
    { "takes and gives back memory",           P(ut_alloc),  UR_EXIT,  42 },
    { "uses memory it gave back",              P(ut_after),  UR_FAULT, 14 },
    { "keeps its registers over a sleep",      P(ut_keep),   UR_EXIT,  5 },
    { "never ends",                            P(ut_loop),   UR_TIMEOUT, 0 },
};
#define NT ((int)(sizeof g_test / sizeof g_test[0]))

static volatile int g_other;               /* 0 going, 1 right, 2 wrong */
static void other(void *arg)
{
    user_result_t r;
    (void)arg;
    userland_run_code(ut_busy, (uint32_t)(ut_busy_end - ut_busy), 20000, &r);
    g_other = r.how == UR_EXIT && r.code == 5 ? 1 : 2;
}

/* -1: there are no tasks here (safe mode) */
static int two_at_once(void)
{
    user_result_t r;
    g_other = 0;
    if(!task_ready() || task_spawn_job("ring 3 test", other, 0) < 0) return -1;
    userland_run_code(ut_busy, (uint32_t)(ut_busy_end - ut_busy), 20000, &r);
    while(!g_other) kpoll_sleep_ms(10);
    return r.how == UR_EXIT && r.code == 5 && g_other == 1;
}

int userland_selftest(void)
{
    extern uint32_t pmm_low_free_blocks(void);
    uint32_t before = pmm_low_free_blocks();
    int failed = 0;
    for(int i = 0; i < NT; i++){
        user_result_t r;
        if(g_test[i].at == ut_stackx && !VMM_NX){ vga_printf("  --    %s: 32-bit has no no-execute\n", g_test[i].what); continue; }
        userland_run_code(g_test[i].at, (uint32_t)(g_test[i].end - g_test[i].at), 300, &r);
        if(r.how == UR_NO_PAGING) return -1;
        int ok = r.how == g_test[i].how &&
                 (r.how == UR_TIMEOUT || (r.how == UR_FAULT ? (int)r.exc : r.code) == g_test[i].val);
        if(!ok) failed++;
        vga_printf("  %s  %s: %s", ok ? "ok  " : "FAIL", g_test[i].what, userland_strerror(r.how));
        if(!ok) vga_printf(" (code %d, exception %d)", r.code, (int)r.exc);
        vga_putchar('\n');
    }
    int two = two_at_once();
    if(!two) failed++;
    vga_printf("  %s  two at once: %s\n", two > 0 ? "ok  " : two ? "--  " : "FAIL",
               two > 0 ? "neither saw the other" : two ? "needs tasks" : "they got in each other's way");
    int kept = (int)(before - pmm_low_free_blocks());
    if(kept){ failed++; vga_printf("  FAIL  %d pages of memory were not given back\n", kept); }
    else vga_puts("  ok    all their memory came back\n");
    return failed;
}
