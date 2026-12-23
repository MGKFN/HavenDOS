/* include/http_types.h -- one copy of http_resp_t, for net/http.c and the
 * Python module `haven` (see include/pxui_types.h for why). */
#pragma once
#include <stdint.h>

typedef struct {
    uint8_t    *body;            /* NULL = do not keep the body in memory   */
    int         body_max;        /* capacity of body[]                      */
    const char *file_path;       /* NULL/"" = do not stream to disk         */
    int         follow_redirect; /* 1 = follow 301/302/303/307/308          */
    void      (*progress)(int cur, int total);
    int         status;          /* out: HTTP status code                   */
    int         body_len;        /* out: bytes actually stored              */
} http_resp_t;
