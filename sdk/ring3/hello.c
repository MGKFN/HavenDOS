/* hello.c -- the example: what a ring 3 program can do, and what it cannot. */
#include "ring3.h"

static char text[64];

int main(void)
{
    r3_print("Hello from ring 3!\n");

    u32 *n = r3_alloc(1000 * sizeof(u32));
    if(!n){ r3_print("no memory\n"); return 1; }
    long sum = 0;
    for(u32 i = 0; i < 1000; i++) n[i] = i;
    for(u32 i = 0; i < 1000; i++) sum += n[i];
    r3_print("0 + 1 + ... + 999 = "); r3_print_num(sum); r3_print("\n");
    r3_free(n);

    const char *note = "written by hello.c";
    if(r3_write_file("hello.txt", note, r3_strlen(note)) >= 0 && r3_read_file("hello.txt", text, sizeof text - 1) > 0){
        r3_print("RING3/hello.txt says: "); r3_print(text); r3_print("\n");
    }

    /* the kernel starts at 0x100000: it may not print that for us ... */
    r3_print("Printing the kernel's memory: "); r3_print(r3_write((void *)0x100000, 16) < 0 ? "refused\n" : "it did!\n");
    /* ... nor load a file over itself ... */
    r3_print("Loading a file over the kernel: "); r3_print(r3_read_file("hello.txt", (void *)0x100000, 16) < 0 ? "refused\n" : "it did!\n");
    /* ... nor open anything outside our folder */
    r3_print("Opening the accounts file: "); r3_print(r3_read_file("../.accounts", text, 16) < 0 ? "refused\n" : "it did!\n");

    r3_print("And now this program writes to the kernel itself.\n");
    *(volatile u32 *)0x100000 = 0;
    r3_print("That worked, which it should not.\n");
    return 1;
}
