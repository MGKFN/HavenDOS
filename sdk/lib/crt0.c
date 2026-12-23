/* crt0.c -- where the system enters an app. Keeps the table it is given
   and calls main(). hvbuild.py puts the 16-byte header (haven_note_t) in
   front of the linked file; the stack size in it is HV_STACK's. */
#include <haven.h>
#include <stdlib.h>

const haven_abi_t *hv_sys;
extern int main(int argc, char **argv);
__attribute__((weak)) HV_STACK(256 * 1024);
/* C++: what to run before main (the linker makes these two) */
extern void (*__init_array_start[])(void) __attribute__((weak, visibility("hidden")));
extern void (*__init_array_end[])(void) __attribute__((weak, visibility("hidden")));

int32_t __attribute__((used, visibility("default"))) hv_start(const haven_abi_t *abi)
{
    static char name[] = "app";
    static char *argv[2] = { name, 0 };
    hv_sys = abi;
    __asm__ volatile("" : : "r"(&hv_stack_note));      /* keeps it in the file */
    for (void (**f)(void) = __init_array_start; f != __init_array_end; f++) (*f)();
    exit(main(1, argv));
}
