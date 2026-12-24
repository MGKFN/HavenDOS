#pragma once
/* fs/cdvol.c -- a CD (data or audio) as the read-only folder /CD, v0.9.17 */
#include "types.h"

int  cdv_present(void);
const char *cdv_label(void);
int  cdv_is_audio(void);
int  cdv_path(const char *p, const char **rest);
void cdv_list_dir(const char *rest, void (*cb)(const char *, int, uint32_t));
int  cdv_is_dir(const char *rest);
int  cdv_exists(const char *rest);
int  cdv_read(const char *rest, char *buf, uint32_t max);
int  cdv_read_at(const char *rest, uint32_t off, char *buf, uint32_t len);
int  cdv_size(const char *rest);
const char *cdv_source(void);
int  cdv_tracks(void);
