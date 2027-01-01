#ifndef HB_TEXT_H
#define HB_TEXT_H
/* The SDK font is ASCII. The DOM keeps UTF-8; what is drawn goes through here. */
#define HB_FOLD 8
/* Read one character at *p (UTF-8, or Windows-1252 where it isn't valid UTF-8),
   step over it, and write how to show it in ASCII. Returns the length of out,
   0 for a character that shows nothing. */
int hb_fold(const char **p,char out[HB_FOLD]);
/* A whole string, for titles and form fields. */
void hb_fold_string(const char *s,char *out,int cap);
#endif
