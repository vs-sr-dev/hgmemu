/* hgmemu - Hartung Game Master: what the frontend uses besides the core interface */
#ifndef GM_GMASTER_H
#define GM_GMASTER_H

#include <stdio.h>

/* the screen: 61 segments x 64 lines (two SED1520, top and bottom half) */
#define GM_LCD_W 61
#define GM_LCD_H 64

/* every instruction executed to f (NULL: stop) */
void gm_trace(FILE *f);

#endif
