/* include/filepick.h -- the Open and Save As window (shell/filepick.c) */
#pragma once
/* save 0: pick a file, 1: a folder and a name for one. exts: the kinds it
   shows, "docx txt" (the first is added to a name without one), or "".
   path: where to begin ("" for the last folder), and the answer. 1: yes. */
int file_pick(int save, const char *title, const char *exts, char *path, int cap);
int file_pick_ext(const char *name, const char *exts);
int file_pick_name_ok(const char *name);
