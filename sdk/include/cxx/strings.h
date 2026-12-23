/* strings.h for C++: the same functions, with C names. */
#define restrict __restrict
extern "C" {
#include_next <strings.h>
}
#undef restrict
