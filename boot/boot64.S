/* ============================================================
   HavenDOS - x86-64 boot entry (the 64-bit beta)

   GRUB loads this kernel exactly as it loads the 32-bit one: Multiboot 1
   (or 2), an ELF whose program headers sit at 1 MB, and an entry point
   reached in 32-bit protected mode with paging OFF. Everything up to the
   far jump below is therefore 32-bit code, and its only job is to get
   into long mode:

     1. check the CPU can run 64-bit code at all (CPUID 8000_0001 EDX
        bit 29); if not, say so on the text screen and stop, rather than
        triple-faulting into a reboot loop
     2. build the page tables: one PML4 entry -> one PDPT -> four page
        directories of 2 MB pages, identity-mapping the low 4 GB.
        physical == virtual for every address the 32-bit kernel ever
        used, which is what lets the same C source run unchanged --
        DMA buffers, MMIO below 4 GB and the multiboot info all keep
        their addresses. Device memory ABOVE 4 GB still goes through
        kernel/highfb.c's window, which reuses these same directories
        (boot_pd), exactly as its PAE path did.
     3. PAE on, EFER.LME on, paging on -> long mode (compatibility)
     4. a 64-bit GDT and a far jump into 64-bit code
     5. SSE on (the x86-64 ABI does float in SSE registers), a stack,
        and kernel_main(magic, mbinfo) in %edi/%esi.
   ============================================================ */

.set MB1_MAGIC,     0x1BADB002
.set MB1_FLAGS,     0x00000007
.set MB1_CHECKSUM,  -(MB1_MAGIC + MB1_FLAGS)
/* the same mode request as boot/boot.S -- see the note there */
.set FB_WIDTH,      1280
.set FB_HEIGHT,     800
.set FB_DEPTH,      32

.set MB2_MAGIC,     0xe85250d6
.set MB2_ARCH,      0
.set MB2_HDRLEN,    (mb2_end - mb2_start)
.set MB2_CHECKSUM,  -(MB2_MAGIC + MB2_ARCH + MB2_HDRLEN)

.set SEG_CODE,  0x08
.set SEG_DATA,  0x10
.set SEG_UDATA, 0x18
.set SEG_UCODE, 0x20
.set SEG_TSS,   0x28

.section .multiboot, "a"
.align 4
mb1_start:
    .long  MB1_MAGIC
    .long  MB1_FLAGS
    .long  MB1_CHECKSUM
    .long  0, 0, 0, 0, 0
    .long  0
    .long  FB_WIDTH
    .long  FB_HEIGHT
    .long  FB_DEPTH

.align 8
mb2_start:
    .long  MB2_MAGIC
    .long  MB2_ARCH
    .long  MB2_HDRLEN
    .long  MB2_CHECKSUM
    .align 8
    .word  5
    .word  0
    .long  20
    .long  FB_WIDTH
    .long  FB_HEIGHT
    .long  FB_DEPTH
    .align 8
    .word  0
    .word  0
    .long  8
mb2_end:

/* ---- GDT: null, 64-bit code, data ---- */
.section .data
.align 16
gdt64:
    .quad  0x0000000000000000
    .quad  0x00AF9A000000FFFF   /* 0x08 code: L=1, ring 0 */
    .quad  0x00CF92000000FFFF   /* 0x10 data              */
    .quad  0x00CFF2000000FFFF   /* 0x18 user data */
    .quad  0x00AFFA000000FFFF   /* 0x20 user code */
.global tss64_desc
tss64_desc:
    .quad  0x0000000000000000   /* 0x28 TSS low   */
    .quad  0x0000000000000000   /* 0x30 TSS high  */

gdt64_end:

/* lgdt in 32-bit mode reads a 6-byte pointer, in 64-bit mode a 10-byte
   one; the base is below 4 GB, so one 10-byte record serves both */
.global gdt64_ptr
gdt64_ptr:
    .word  gdt64_end - gdt64 - 1
    .quad  gdt64

boot_magic:  .long 0
boot_mbinfo: .long 0

/* ---- page tables and the stack ---- */
.section .bss
.align 4096
.global boot_pml4
boot_pml4:  .skip 4096
.global boot_pdpt
boot_pdpt:  .skip 4096
.global boot_pd
boot_pd:    .skip 4096 * 4          /* four directories: 0-4 GB, 2 MB pages */
.align 16
stack_bottom:
    .skip  262144
.global boot_stack_top
stack_top:
boot_stack_top:

/* ---- entry, 32-bit ---- */
.section .text
.code32
.global _start
.type   _start, @function
_start:
    cli
    movl   %eax, boot_magic
    movl   %ebx, boot_mbinfo
    movl   $stack_top, %esp

    /* CPUID present and reaching leaf 8000_0001? Every x86-64 CPU has it. */
    movl   $0x80000000, %eax
    cpuid
    cmpl   $0x80000001, %eax
    jb     .Lno64
    movl   $0x80000001, %eax
    cpuid
    btl    $29, %edx                 /* LM */
    jnc    .Lno64

    /* PD entries: 2048 x 2 MB, present | writable | PS */
    movl   $boot_pd, %edi
    xorl   %ecx, %ecx
1:  movl   %ecx, %eax
    shll   $21, %eax                 /* low 32 bits of the address  */
    orl    $0x83, %eax
    movl   %eax, (%edi,%ecx,8)
    movl   %ecx, %eax
    shrl   $11, %eax                 /* bits 32+ (always 0 below 4 GB) */
    movl   %eax, 4(%edi,%ecx,8)
    incl   %ecx
    cmpl   $2048, %ecx
    jb     1b

    /* PDPT: four directories */
    movl   $boot_pdpt, %edi
    movl   $boot_pd, %eax
    orl    $0x03, %eax
    movl   %eax, 0(%edi)
    addl   $4096, %eax
    movl   %eax, 8(%edi)
    addl   $4096, %eax
    movl   %eax, 16(%edi)
    addl   $4096, %eax
    movl   %eax, 24(%edi)

    /* PML4[0] -> PDPT */
    movl   $boot_pml4, %edi
    movl   $boot_pdpt, %eax
    orl    $0x03, %eax
    movl   %eax, (%edi)

    movl   $boot_pml4, %eax
    movl   %eax, %cr3

    movl   %cr4, %eax
    orl    $0x20, %eax               /* PAE */
    movl   %eax, %cr4

    movl   $0xC0000080, %ecx         /* EFER */
    rdmsr
    orl    $0x100, %eax              /* LME */
    wrmsr

    movl   %cr0, %eax
    orl    $0x80000000, %eax         /* PG */
    movl   %eax, %cr0

    lgdtl  gdt64_ptr
    ljmpl  $SEG_CODE, $long_entry

.Lno64:
    /* Paint a message on the VGA text screen (harmless on a framebuffer:
       the address is ordinary memory there) and stop. */
    movl   $0xB8000, %edi
    movl   $no64_msg, %esi
    movb   $0x4F, %ah
2:  lodsb
    testb  %al, %al
    jz     3f
    stosw
    jmp    2b
3:  cli
    hlt
    jmp    3b

no64_msg: .asciz "HavenDOS 64-bit beta: this CPU cannot run 64-bit code. Use the normal (32-bit) HavenDOS."

/* ---- entry, 64-bit ---- */
.code64
long_entry:
    movw   $SEG_DATA, %ax
    movw   %ax, %ds
    movw   %ax, %es
    movw   %ax, %fs
    movw   %ax, %gs
    movw   %ax, %ss
    movq   $stack_top, %rsp

    /* SSE: CR0.EM off, CR0.MP on; CR4.OSFXSR and OSXMMEXCPT on */
    movq   %cr0, %rax
    andq   $~0x4, %rax
    orq    $0x2, %rax
    movq   %rax, %cr0
    movq   %cr4, %rax
    orq    $0x600, %rax
    movq   %rax, %cr4
    fninit

    pushq  $0
    popfq

    movl   boot_magic, %edi
    movl   boot_mbinfo, %esi
    xorl   %ebp, %ebp
    call   kernel_main

.Lhalt:
    cli
    hlt
    jmp    .Lhalt
.global enter_usermode
enter_usermode:
    movw   $(SEG_UDATA | 3), %ax
    movw   %ax, %ds
    movw   %ax, %es
    movw   %ax, %fs
    movw   %ax, %gs
    pushq  $(SEG_UDATA | 3)
    pushq  %rsi
    pushfq
    orq    $0x200, (%rsp)
    pushq  $(SEG_UCODE | 3)
    pushq  %rdi
    iretq

.section .note.GNU-stack,"",@progbits
