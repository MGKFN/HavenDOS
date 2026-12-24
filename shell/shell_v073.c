/*
 * shell_v073.c — HavenDOS v0.7.5 new shell commands
 * base64, hash (SHA-256 simplified), todo, lock, wc standalone, zip (RLE)
 */
#include "../include/types.h"
#include "../include/b64.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/rtc.h"
#include "../include/virtio.h"
#include "../include/theme.h"
#include "../include/config.h"
#include "../include/errors.h"

extern void make_path(char *out, const char *in);
extern int  vfs_read(const char *path, char *buf, int maxlen);
extern int  vfs_write(const char *path, const char *buf, int len);
extern int  vfs_exists(const char *path);
extern int  vfs_delete(const char *path);
extern void exec_cmd_public(const char *cmd, const char *a1, const char *a2);
extern int  keyboard_getchar(void);
extern int  keyboard_waitchar(void);
extern void sleep_ms(uint32_t ms);
extern int  current_user_admin(void);
extern const char *current_username(void);
extern int  cfg_screensaver_timeout(void);
extern void cfg_set_screensaver_timeout(int v);
extern void cfg_save(void);

/* ── BASE64 ──────────────────────────────────────────────────────────
   v0.8.8.11: the codec moved to net/b64.c and the two copies that
   lived here are gone. They were not merely duplicates -- both were
   UNBOUNDED:

       static void b64_encode_buf(const uint8_t *in, int inlen, char *out)
       static int  b64_decode_buf(const char *in, uint8_t *out)

   Neither took the size of `out`. cmd_base64_v3() called them with
   `static char out[512]`, and an encode writes four characters for
   every three input bytes plus a terminator, so 384 characters of
   argument writes 513 bytes. The decoder had the same shape and then
   did `out[n] = 0` with n unchecked.

   Whether a shell argument could ever reach 384 characters was never
   the point: the functions could not refuse, so the bound was a
   property of the caller rather than of the code, and the next caller
   would not have known. The replacements take a capacity and return
   -1. ── see include/b64.h */

void cmd_base64_v3(const char *flag, const char *arg) {
    int decode = (!strcmp(flag,"d")||!strcmp(flag,"-d")||!strcmp(flag,"decode"));
    const char *data = decode ? flag : arg;
    if (!strcmp(flag,"-d")||!strcmp(flag,"d")||!strcmp(flag,"decode")) data = arg;
    else data = flag; /* encode mode: flag IS the data */

    if (!data||!data[0]) {
        vga_puts("Usage: base64 <text>          (encode)\n");
        vga_puts("       base64 -d <b64string>  (decode)\n");
        return;
    }

    if (!decode) {
        /* Encode */
        static char out[512];
        int n = b64_encode((const uint8_t*)data, (int)strlen(data),
                           out, (int)sizeof out - 1, 0);
        if (n < 0) {
            vga_puts("base64: that is too long to encode here "
                     "(limit is 383 characters)\n");
            return;
        }
        out[n] = 0;
        vga_puts(out); vga_putchar('\n');
    } else {
        /* Decode */
        static uint8_t out[512];
        int n = b64_decode((const uint8_t*)data, (int)strlen(data),
                           out, (int)sizeof out - 1);
        if (n < 0) {
            vga_puts("base64: that is not valid base64, or it is too "
                     "long to decode here\n");
            return;
        }
        out[n] = 0;
        vga_puts((char*)out); vga_putchar('\n');
        vga_set_color(VGA_DARK_GREY, VGA_BLACK);
        vga_printf("(%d bytes decoded)\n", n);
        vga_set_color(VGA_WHITE, VGA_BLACK);
    }
}

/* ── HASH — simple djb2 + display as hex (full SHA-256 not practical here) */
void cmd_hash_v3(const char *arg1, const char *arg2) {
    const char *data = NULL;
    int from_file = 0;
    if (!strcmp(arg1,"-f")||!strcmp(arg1,"file")) {
        from_file = 1; data = arg2;
    } else {
        data = arg1;
    }
    if (!data||!data[0]) {
        vga_puts("Usage: hash <string>\n");
        vga_puts("       hash -f <file>\n");
        return;
    }

    static char fbuf[512];
    const char *src = data;
    int slen;
    if (from_file) {
        char fp[64]; make_path(fp, data);
        int r = vfs_read(fp, fbuf, 511);
        if (r < 0) { vga_printf("hash: %s: not found\n", fp); return; }
        fbuf[r] = 0; src = fbuf; slen = r;
    } else {
        slen = strlen(data);
    }

    /* djb2 hash — simple but deterministic */
    uint32_t h1 = 5381, h2 = 0x811c9dc5;
    for (int i = 0; i < slen; i++) {
        uint8_t c = (uint8_t)src[i];
        h1 = ((h1 << 5) + h1) ^ c;
        h2 = (h2 ^ c) * 0x01000193;
    }
    /* Produce a 64-bit "fingerprint" from two hashes */
    uint32_t h3 = h1 ^ (h2 << 13);
    uint32_t h4 = h2 ^ (h1 >> 7);

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    /* Print as hex string */
    char hex[33];
    for (int i = 0; i < 4; i++) {
        uint32_t v = (i==0)?h1:(i==1)?h2:(i==2)?h3:h4;
        for (int j = 7; j >= 0; j--) {
            hex[i*8+j] = "0123456789abcdef"[v&0xF]; v>>=4;
        }
    }
    hex[32]=0;
    vga_puts(hex); vga_putchar('\n');
    vga_set_color(VGA_DARK_GREY, VGA_BLACK);
    vga_printf("(djb2x2 fingerprint of %d bytes)\n", slen);
    vga_set_color(VGA_WHITE, VGA_BLACK);
}

/* ── TODO — persistent task list ────────────────────────────── */
#define TODO_FILE "ETC/TODO.TXT"
#define TODO_MAX  32

static void todo_load(char tasks[][80], int *count) {
    static char buf[2600];
    *count = 0;
    int r = vfs_read(TODO_FILE, buf, 2599);
    if (r <= 0) return;
    buf[r] = 0;
    char *p = buf;
    while (*p && *count < TODO_MAX) {
        char *end = p;
        while (*end && *end != '\n') end++;
        int len = (int)(end - p);
        if (len > 0 && len < 79) {
            memcpy(tasks[*count], p, len);
            tasks[*count][len] = 0;
            (*count)++;
        }
        p = end + (*end ? 1 : 0);
    }
}

static void todo_save(char tasks[][80], int count) {
    static char buf[2600];
    int pos = 0;
    for (int i = 0; i < count && pos < 2590; i++) {
        int l = strlen(tasks[i]);
        memcpy(buf+pos, tasks[i], l);
        pos += l;
        buf[pos++] = '\n';
    }
    buf[pos] = 0;
    vfs_write(TODO_FILE, buf, pos);
}

void cmd_todo_v3(const char *subcmd, const char *arg) {
    static char tasks[TODO_MAX][80];
    int count = 0;
    todo_load(tasks, &count);

    if (!subcmd[0] || !strcmp(subcmd,"list") || !strcmp(subcmd,"ls")) {
        /* List todos */
        vga_set_color(VGA_LIGHT_CYAN, VGA_BLACK);
        vga_puts("TODO list:\n");
        vga_set_color(VGA_DARK_GREY, VGA_BLACK);
        vga_puts("----------\n");
        if (count == 0) {
            vga_set_color(VGA_DARK_GREY, VGA_BLACK);
            vga_puts("(empty - add with: todo add <task>)\n");
        } else {
            for (int i = 0; i < count; i++) {
                char prefix[8]; prefix[0]='['; prefix[1]='0'+i+1; prefix[2]=']'; prefix[3]=' '; prefix[4]=0;
                vga_set_color(VGA_YELLOW, VGA_BLACK);
                vga_puts(prefix);
                vga_set_color(VGA_WHITE, VGA_BLACK);
                vga_puts(tasks[i]); vga_putchar('\n');
            }
        }
        vga_set_color(VGA_WHITE, VGA_BLACK);
    } else if (!strcmp(subcmd,"add") || !strcmp(subcmd,"a")) {
        if (!arg[0]) { vga_puts("Usage: todo add <task>\n"); return; }
        if (count >= TODO_MAX) { vga_puts("todo: list full (max 32)\n"); return; }
        strncpy(tasks[count++], arg, 79);
        todo_save(tasks, count);
        vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
        vga_printf("Added [%d]: %s\n", count, arg);
        vga_set_color(VGA_WHITE, VGA_BLACK);
    } else if (!strcmp(subcmd,"done") || !strcmp(subcmd,"del") || !strcmp(subcmd,"rm")) {
        if (!arg[0]) { vga_puts("Usage: todo done <number>\n"); return; }
        int n = atoi(arg) - 1;
        if (n < 0 || n >= count) { vga_printf("todo: invalid item %d\n", n+1); return; }
        vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
        vga_printf("Done: [%d] %s\n", n+1, tasks[n]);
        vga_set_color(VGA_WHITE, VGA_BLACK);
        for (int i = n; i < count-1; i++) strcpy(tasks[i], tasks[i+1]);
        count--;
        todo_save(tasks, count);
    } else if (!strcmp(subcmd,"clear") || !strcmp(subcmd,"clr")) {
        vfs_delete(TODO_FILE);
        vga_puts("TODO list cleared.\n");
    } else {
        vga_puts("Usage: todo [list|add <task>|done <n>|clear]\n");
    }
}

/* ── LOCK — lock the screen ─────────────────────────────────── */
extern void screensaver_run_matrix(void);

void cmd_lock_v3(void) {
    /* v0.9.7.1: the Shell's `lock` is the Start menu's Lock -- the one
       sign-in screen, the whole display, the same rules for apps left
       open (shell/login.c). This had its own 80x25 black screen, a
       second password check and a recursive retry; on the HP it sat in
       the top-left corner of 128x48 with the Shell still around it. */
    extern void login_screen(void);
    extern void toast_clear(void);
    login_screen();
    vga_set_color(VGA_WHITE, VGA_BLACK);
    vga_clear();
    toast_clear();
}

/* ── WC standalone ────────────────────────────────────────────── */
void cmd_wc_v3(const char *path) {
    if (!path||!path[0]) { vga_puts("Usage: wc <file>\n"); return; }
    char fp[64]; make_path(fp, path);
    /* v0.9.7.1: the whole file. A 4 KB buffer counted the first 4 KB
       and printed that as the answer for any file longer. */
    extern void *kmalloc(size_t); extern void kfree(void *);
    uint32_t cap = 65536; char *buf = 0; int r = -1;
    for (;;) {
        buf = (char *)kmalloc(cap + 1);
        if (!buf) { vga_puts("wc: not enough memory\n"); return; }
        r = vfs_read(fp, buf, cap);
        if (r < 0) { kfree(buf); vga_printf("wc: %s: not found\n", fp); return; }
        if ((uint32_t)r < cap || cap >= 16u*1024u*1024u) break;
        kfree(buf); cap *= 2;
    }
    buf[r] = 0;
    int lines=0, words=0, chars=r;
    int in_word=0;
    for (int i=0;i<r;i++){
        if (buf[i]=='\n') lines++;
        if (buf[i]==' '||buf[i]=='\n'||buf[i]=='\t') in_word=0;
        else if (!in_word) { words++; in_word=1; }
    }
    vga_set_color(VGA_LIGHT_CYAN, VGA_BLACK);
    vga_printf("  %6d lines  %6d words  %6d chars  %s\n", lines, words, chars, path);
    vga_set_color(VGA_WHITE, VGA_BLACK);
    kfree(buf);
}

/* ── zip and unzip: real .zip files since v0.9.21 (shell/ziparc.c) ── */
#include "../include/ziparc.h"
static void zip_line(const char *t) { vga_puts(t); vga_puts("\n"); }
/* the folder a path is in and its last part, without the ending */
static void zip_split(const char *path, char *dir, char *base)
{
    int c = -1, l = 0;
    for (int i = 0; path[i]; i++) if (path[i] == '/') c = i;
    memcpy(dir, path, (size_t)(c < 0 ? 0 : c)); dir[c < 0 ? 0 : c] = 0;
    strncpy(base, path + c + 1, 63); base[63] = 0;
    for (int i = 1; base[i]; i++) if (base[i] == '.') l = i;
    if (l) base[l] = 0;
}
void cmd_zip_v3(const char *src, const char *dst_arg) {
    char sfp[64], dfp[224], dir[64], base[64];
    if (!src || !src[0]) { vga_puts("Usage: zip <file or folder> [name.zip]\n"); return; }
    make_path(sfp, src);
    if (!vfs_exists(sfp)) { vga_printf("zip: %s: not found\n", sfp); return; }
    if (dst_arg && dst_arg[0]) {
        make_path(dfp, dst_arg);
        if (vfs_exists(dfp)) { vga_printf("zip: %s is already there\n", dfp); return; }
    } else { zip_split(sfp, dir, base); zip_free_name(dfp, sizeof dfp, dir, base, ".zip"); }
    zip_command(1, sfp, dfp, zip_line);
}

void cmd_unzip_v3(const char *src, const char *dst_arg) {
    if (!src||!src[0]) { vga_puts("Usage: unzip <file.zip> [folder]\n"); return; }
    char sfp[64], dfp[64];
    make_path(sfp, src);
    {   char h[2] = { 0, 0 }, to[224], dir[64], base[64];
        if (vfs_read(sfp, h, 2) < 0) { vga_printf("unzip: %s: not found\n", sfp); return; }
        if (h[0] == 'P' && h[1] == 'K') {
            if (dst_arg && dst_arg[0]) make_path(to, dst_arg);
            else { zip_split(sfp, dir, base); zip_free_name(to, sizeof to, dir, base, ""); }
            zip_command(0, sfp, to, zip_line);
            return;
        }
    }
    /* what `zip` made before 0.9.21: one file, run lengths */
    if (dst_arg&&dst_arg[0]) make_path(dfp, dst_arg);
    else {
        /* v0.7.12 FIX — strncpy() does not terminate when the source is at
           least as long as n.  make_path() can fill sfp[] to 63 characters, so
           dfp[] was left with no NUL, strlen() then walked off the end of the
           64-byte array, and strcat() appended ".out" past whatever length it
           invented.  Stack smash on any long path. */
        strncpy(dfp, sfp, 59);
        dfp[59] = 0;
        /* Remove .z extension */
        int l = strlen(dfp);
        if (l > 2 && dfp[l-2]=='.' && dfp[l-1]=='z') dfp[l-2]=0;
        else strncat(dfp, ".out", sizeof(dfp)-strlen(dfp)-1);
    }

    static char inbuf[8192], outbuf[4096];
    int r = vfs_read(sfp, inbuf, 8191);
    if (r < 0) { vga_printf("unzip: %s: not found\n", sfp); return; }
    if (r < 2 || inbuf[0]!='Z' || inbuf[1]!='R') {
        vga_puts("unzip: that is not a zip file\n"); return;
    }
    int oi = 0;
    for (int i = 2; i+1 < r && oi < 4090; i+=2) {
        uint8_t cnt = (uint8_t)inbuf[i];
        uint8_t b   = (uint8_t)inbuf[i+1];
        for (int j=0;j<cnt&&oi<4090;j++) outbuf[oi++]=(char)b;
    }
    vfs_write(dfp, outbuf, oi);
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_printf("unzip: %s -> %s  (%d -> %d bytes)\n", sfp, dfp, r, oi);
    vga_set_color(VGA_WHITE, VGA_BLACK);
}
