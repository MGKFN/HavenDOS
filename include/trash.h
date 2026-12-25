/* include/trash.h -- v0.9.13: the Trash (shell/trash.c). v0.9.21.1: a folder in
   File Manager, not an app */
#ifndef TRASH_H
#define TRASH_H
#include "types.h"

/* Moves a file into the Trash; 1 if it went, 0 with *why saying why not. */
int  trash_move(const char *path, const char **why);
/* How many files are in it. */
int  trash_count(void);

/* Is this path the Trash's folder? */
int  trash_is(const char *path);
/* Reads what is in it; the calls below are about that, 0 .. count - 1, the
   oldest first. Restoring and deleting close the gap. */
int         trash_load(void);
const char *trash_name(int i);          /* what the file was called */
const char *trash_from(int i);          /* its whole path then, "" when not known */
uint32_t    trash_size(int i);
int         trash_restore(int i, const char **why);
int         trash_delete(int i);        /* for good */
int         trash_empty(void);          /* the same for all; how many would not go */
uint32_t    trash_seq(void);            /* another number after every change */

#endif
