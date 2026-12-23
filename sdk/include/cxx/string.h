/* string.h for C++: the same functions, with C names. */
#define restrict __restrict
extern "C" {
#include_next <string.h>
}
#undef restrict
