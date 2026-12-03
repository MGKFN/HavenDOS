/* include/trash.h -- v0.9.13: the Trash (shell/trash.c) */
#ifndef TRASH_H
#define TRASH_H

/* Moves a file into the Trash; 1 if it went, 0 with *why saying why not. */
int  trash_move(const char *path, const char **why);
/* How many files are in it. */
int  trash_count(void);
/* The Trash window. */
void app_trash(void);

#endif
