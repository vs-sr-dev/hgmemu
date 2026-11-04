/* hgmemu - Epson SED1520 dot matrix LCD controller/driver (from the SED152A data sheet):
 * 4 pages x 80 columns of display RAM, 61 segment outputs */
#ifndef GM_SED1520_H
#define GM_SED1520_H

#include <stdint.h>

typedef struct sed1520
{
	uint8_t ram[4][80];
	uint8_t page, col;
	uint8_t start;              /* display start line, 0-31 */
	uint8_t on;                 /* display on */
	uint8_t adc;                /* 1: segment n shows column 79-n */
	uint8_t all_on;             /* static drive: every pixel on */
	uint8_t duty32;             /* 1/32 duty (else 1/16) */
	uint8_t rmw;                /* read-modify-write: reads do not advance the column */
	uint8_t rmw_col;
	uint8_t latch;              /* output latch: reads return the previous access */
} sed1520;

void sed_reset(sed1520 *s);
void sed_write(sed1520 *s, int a0, uint8_t v);
uint8_t sed_read(sed1520 *s, int a0);
/* the pixel shown at segment seg (0-60), common line com (0-31) */
int sed_pixel(const sed1520 *s, int seg, int com);

#endif
