/* include/pxdoc.h -- text to read, in pixels (shell/pxdoc.c), v0.9.19.5:
   the User Guide, the Manual, the Terms and the Privacy Policy. */
#pragma once
#include "types.h"
#include "pxui.h"

/* The guide's light markup, wrapped to w pixels:
     # Heading     - bullet     > command<TAB>what it does
     plain lines are one paragraph; an empty line is a gap.
   Returns the height; draws only when `draw`. */
int  md_draw(const char *t, int x, int y, int w, int fp, uint32_t bg, int draw);

/* A reader in the current window: a list of n names on the left (head[i]
   1: a heading in the list), the text of the chosen one on the right.
   `search`: a field that filters the names. 0 when there is no window to
   draw in -- the caller shows its text version. */
int  px_reader(const char *title, const char *const *names, const uint8_t *head, int n,
               int start, const char *(*text)(int i), int search);
