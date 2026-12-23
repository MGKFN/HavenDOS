/* shell/ring3cmd.c -- the `ring3` command: kernel/userland.c for a person. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/klog.h"
#include "../include/userland.h"

extern void  make_path(char *dst, const char *name);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);

#define FILE_PAGES 1024u                  /* 4 MB: the file, not its memory */

void cmd_ring3(const char *arg)
{
    char path[64];
    user_result_t r;
    while(arg && *arg == ' ') arg++;
    if(!arg || !*arg){
        vga_puts("ring3 <file.elf>   run a program that cannot reach the kernel\n"
                 "ring3 test         check the protection\n");
        return;
    }
    if(!strcmp(arg, "test")){
        vga_puts("Programs in ring 3, each with one right ending:\n");
        int bad = userland_selftest();
        if(bad < 0)      vga_printf("Not possible here: %s.\n", userland_strerror(UR_NO_PAGING));
        else if(bad)     vga_printf("%d FAILED\n", bad);
        else             vga_puts("All passed.\n");
        return;
    }
    if(strlen(arg) > 40){ vga_puts("ring3: that name is too long\n"); return; }
    make_path(path, arg);
    if(!vfs_exists(path) || vfs_is_dir(path)){ vga_printf("ring3: no file %s\n", arg); return; }
    char *f = (char *)pmm_alloc_contig(FILE_PAGES);
    if(!f){ vga_puts("ring3: not enough memory\n"); return; }
    int n = vfs_read(path, f, FILE_PAGES * 4096u);
    if(n <= 0 || n >= (int)(FILE_PAGES * 4096u - 1u)){
        vga_puts(n <= 0 ? "ring3: the file could not be read\n" : "ring3: the file is larger than 4 MB\n");
        pmm_free_contig(f, FILE_PAGES);
        return;
    }
    userland_run((const uint8_t *)f, (uint32_t)n, 0, &r);
    pmm_free_contig(f, FILE_PAGES);
    if(r.how == UR_EXIT){
        if(r.code) vga_printf("(ended with code %d)\n", r.code);
        return;
    }
    if(r.how == UR_FAULT){
        klog(KLOG_WARN, "ring 3: %s crashed, exception %d at 0x%x", arg, (int)r.exc, (uint32_t)(r.ip - USER_BASE));
        vga_printf("\n%s crashed (exception %d", arg, (int)r.exc);
        if(r.exc == 14) vga_puts(r.addr < USER_BASE || r.addr >= USER_END ? ": it used memory that is not its own" : ": it used memory it does not have");
        vga_printf(", at byte 0x%x). HavenDOS is fine.\n", (uint32_t)(r.ip - USER_BASE));
        return;
    }
    vga_printf("%sring3: %s\n", r.how < UR_NOT_RUN ? "\n" : "", userland_strerror(r.how));
}
