/* include/fmpath.h -- how long a name and a path may be (v0.9.20.2)
 * Files kept 31 characters of a name and 63 of a path, so a file called
 * "Verslag biologie hoofdstuk 4 definitief.docx" was listed cut off and
 * would not open. Everything Files hands a path to uses these. */
#ifndef FMPATH_H
#define FMPATH_H
#define FM_NAME 128
#define FM_PATH 224
#endif
