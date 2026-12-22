/* tests/test_hlang.c -- the H language (shell/boot_lang.c), v0.9.19.6.
 *
 * The interpreter is COMPILED here and runs real programs; what they print
 * is compared. `println "Line " + str(n)` said "Line 0" for every n on
 * 0.9.19.5: str() was read only at the start of a value, and brackets were
 * skipped by the lexer.
 */
#include <stdio.h>

#include <stdint.h>
#include "../include/types.h"
#include "../include/vga.h"

void vga_puts(const char *s){ (void)s; }
void vga_clear(void){}
void vga_set_color(vga_color_t f, vga_color_t b){ (void)f; (void)b; }
static char t_out[8192]; static int t_n;
static char t_file[128], t_name[64];
static const char *t_in = "";

void sleep_ms(uint32_t ms){ (void)ms; }
int  keyboard_waitchar(void){ return '\n'; }
int  vfs_read(const char *p, char *b, uint32_t n){ if(strcmp(p,t_name)) return -1; uint32_t l=(uint32_t)strlen(t_file); if(l>n) l=n; memcpy(b,t_file,l); return (int)l; }
int  vfs_write(const char *p, const char *b, uint32_t n){ strcpy(t_name,p); memcpy(t_file,b,n); t_file[n]=0; return (int)n; }
int  vfs_exists(const char *p){ return !strcmp(p,t_name); }
void utoa(uint32_t v, char *b, int base){ (void)base; sprintf(b,"%u",v); }
void itoa(int v, char *b, int base){ (void)base; sprintf(b,"%d",v); }
int      task_current(void){ return 1; }
uint32_t task_id(int s){ return (uint32_t)s; }
int      task_find_id(uint32_t id){ return (int)id; }

#include "../shell/boot_lang.c"

static void t_print(const char *s, int n){ if(t_n+n<(int)sizeof t_out){ memcpy(t_out+t_n,s,(size_t)n); t_n+=n; t_out[t_n]=0; } }
static int  t_read(char *b, int cap){ strncpy(b,t_in,(size_t)cap-1); b[cap-1]=0; return 1; }
static int  t_stop(void){ return 0; }

static int fails, total;
static void ck(const char *prog, const char *want){
    t_n=0; t_out[0]=0;
    boot_run_source(prog);
    total++;
    if(!strcmp(t_out,want)) printf("  ok    %.60s\n", want[0]?want:"(nothing)");
    else { fails++; printf("  FAIL  %s\n        wanted [%s]\n        got    [%s]\n", prog, want, t_out); }
}

int main(void){
    boot_set_io(t_print,t_read,t_stop);
    /* the report */
    ck("var n = 0\nwhile n < 3 do\nn = n + 1\nprintln \"Line \" + str(n)\nend\n", "Line 1\nLine 2\nLine 3\n");
    ck("var n = 4\nprintln str(n) + \" items\"\n", "4 items\n");
    ck("var n = 4\nprintln \"a\" + n + \"b\" + n * 2 + \"c\"\n", "a4b8c\n");
    /* what worked has to go on working */
    ck("rem hi\nvar name = \"kyan\"\nprintln \"Hello, \" + name + \"!\"\nwait 1000\n", "Hello, kyan!\n");
    ck("print \"a\"\nprint 5\nprintln \"b\"\n", "a5b\n");
    ck("println 2 + 3 * 4 - 1\n", "13\n");
    ck("println 7 / 2\nprintln 7 % 4\nprintln 1 / 0\n", "3\n3\n0\n");
    ck("var s = \"four\"\nprintln len s\nprintln len(s) + 1\n", "4\n5\n");
    ck("println abs -5\nprintln abs(3 - 9)\n", "5\n6\n");
    ck("if 3 > 2 and 1 < 2 then\nprintln \"y\"\nelse\nprintln \"n\"\nend\n", "y\n");
    ck("if not 1 == 1 then\nprintln \"y\"\nelse\nprintln \"n\"\nend\n", "n\n");
    ck("var a = \"x\"\nif a == \"x\" then\nprintln \"same\"\nend\n", "same\n");
    ck("# note\nprintln 1 # and here\n", "1\n");
    /* numbers */
    ck("var i = 5\nprintln i + 1\n", "6\n");
    ck("var i = 5\nprintln i-1\nprintln i -1\nprintln -i\n", "4\n4\n-5\n");
    ck("println (1 + 2) * 3\nprintln ((2))\n", "9\n2\n");
    ck("println (0-2147483647-1) / -1\nprintln (0-2147483647-1) % -1\n", "-2147483648\n0\n");
    /* text */
    ck("var a = 2\nvar s = \"n=\" + a\ns = s + \"!\"\nprintln s\n", "n=2!\n");
    ck("print(\"in brackets\")\nprintln\n", "in brackets\n");
    ck("var s = \"0123456789012345678901234567890123456789\"\nprintln s + s\n",
       "01234567890123456789012345678901234567890123456789012345678901234567890123456789\n");
    ck("var s = \"0123456789012345678901234567890123456789\"\nvar t = s + s\nprintln len t\n", "63\n");
    /* conditions with brackets, and a bare one on one line */
    ck("var a = 3\nif (a > 1) then\nprintln \"y\"\nend\n", "y\n");
    ck("var a = 3\nif (a > 5 or a == 3) and (a < 9) then\nprintln \"y\"\nend\n", "y\n");
    ck("var a = 3\nif (a + 1) * 2 == 8 then\nprintln \"y\"\nend\n", "y\n");
    ck("var a = 1\nif a then println \"y\" end\nprintln \"after\"\n", "y\nafter\n");
    ck("var a = \"\"\nif a then\nprintln \"y\"\nelse\nprintln \"empty\"\nend\n", "empty\n");
    /* input and files */
    t_in="Kyan"; ck("input n\nprintln \"Hi \" + n\n", "Hi Kyan\n");
    t_in="7";    ck("input(n)\nprintln n * 2\n", "14\n");
    ck("var i = 9\nwritefile \"F.TXT\" \"v\" + i\nreadfile \"F.TXT\" x\nprintln x\nexists \"F.TXT\" e\nprintln e\n", "v9\n1\n");
    ck("var d = \"F\"\nreadfile (d + \".TXT\") x\nprintln x\nreadfile(\"F.TXT\", y)\nprintln y\n", "v9\nv9\n");
    /* mistakes say so and stop */
    ck("println (1 + 2\nprintln \"no\"\n", "\nH error: expected ) (line 2)\n");
    {   /* deep brackets are refused, not a stack overflow */
        static char d[4096]; strcpy(d,"println "); for(int i=0;i<2000;i++) strcat(d,"("); strcat(d,"1\n");
        ck(d, "\nH error: too many brackets (line 1)\n");
        strcpy(d,"if "); for(int i=0;i<2000;i++) strcat(d,"("); strcat(d,"1 then\nend\n");
        ck(d, "\nH error: too many brackets (line 1)\n");
    }
    printf("\n%d/%d passed\n", total-fails, total);
    return fails?1:0;
}
