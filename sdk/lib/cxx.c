/* cxx.c -- the little that C++ needs from a library: new and delete, and
   the hooks the compiler calls by itself. No exceptions: new gives 0 when
   the memory is gone, like malloc. */
#include <haven.h>
#include <stdlib.h>

#ifdef __x86_64__
#define SZ "m"
#else
#define SZ "j"
#endif
void *hv_new(size_t n) __asm__("_Znw" SZ);
void *hv_new_array(size_t n) __asm__("_Zna" SZ);
void  hv_del(void *p) __asm__("_ZdlPv");
void  hv_del_array(void *p) __asm__("_ZdaPv");
void  hv_del_sized(void *p, size_t n) __asm__("_ZdlPv" SZ);
void  hv_del_array_sized(void *p, size_t n) __asm__("_ZdaPv" SZ);
void *hv_new(size_t n) { return malloc(n ? n : 1); }
void *hv_new_array(size_t n) { return malloc(n ? n : 1); }
void  hv_del(void *p) { free(p); }
void  hv_del_array(void *p) { free(p); }
void  hv_del_sized(void *p, size_t n) { (void)n; free(p); }
void  hv_del_array_sized(void *p, size_t n) { (void)n; free(p); }

void *__dso_handle __attribute__((visibility("hidden")));
/* A global's destructor: the app's memory goes back as a whole at the end */
int  __cxa_atexit(void (*fn)(void *), void *arg, void *dso) { (void)fn; (void)arg; (void)dso; return 0; }
void __cxa_pure_virtual(void) { hv_log("a pure virtual function was called"); abort(); }
