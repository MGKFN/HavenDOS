#undef assert
#ifdef NDEBUG
#define assert(x) ((void)0)
#else
void hv_assert_fail(const char *what, const char *file, int line) __attribute__((noreturn));
#define assert(x) ((x) ? (void)0 : hv_assert_fail(#x, __FILE__, __LINE__))
#endif
