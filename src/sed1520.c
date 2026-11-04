/* hgmemu - SED1520 LCD controller (see sed1520.h) */
#include <string.h>
#include "sed1520.h"

void sed_reset(sed1520 *s)
{
	/* the software reset's settings (E2h): display RAM is kept */
	s->on = 0;
	s->start = 0;
	s->all_on = 0;
	s->col = 0;
	s->page = 3;
	s->adc = 0;
	s->rmw = 0;
}

static void advance(sed1520 *s)
{
	if (s->col < 80)
		s->col++;
}

void sed_write(sed1520 *s, int a0, uint8_t v)
{
	if (a0)
	{
		if (s->col < 80)
			s->ram[s->page][s->col] = v;
		advance(s);
		return;
	}
	if (v < 0x50)
		s->col = v;
	else if ((v & 0xFE) == 0xAE)
		s->on = v & 1;
	else if ((v & 0xE0) == 0xC0)
		s->start = v & 31;
	else if ((v & 0xFC) == 0xB8)
		s->page = v & 3;
	else if ((v & 0xFE) == 0xA0)
		s->adc = v & 1;
	else if ((v & 0xFE) == 0xA4)
		s->all_on = v & 1;
	else if ((v & 0xFE) == 0xA8)
		s->duty32 = v & 1;
	else if (v == 0xE0)
	{
		s->rmw = 1;
		s->rmw_col = s->col;
	}
	else if (v == 0xEE)
	{
		if (s->rmw)
			s->col = s->rmw_col;
		s->rmw = 0;
	}
	else if (v == 0xE2)
		sed_reset(s);
}

uint8_t sed_read(sed1520 *s, int a0)
{
	if (!a0)
		return (uint8_t)((s->adc ? 0 : 0x40) | (s->on ? 0 : 0x20));  /* never busy, never resetting */
	const uint8_t out = s->latch;
	s->latch = s->col < 80 ? s->ram[s->page][s->col] : 0xFF;
	if (!s->rmw)
		advance(s);
	return out;
}

int sed_pixel(const sed1520 *s, int seg, int com)
{
	if (!s->on)
		return 0;
	if (s->all_on)
		return 1;
	const int col = s->adc ? 79 - seg : seg;
	const int line = (s->start + com) & 31;
	return s->ram[line >> 3][col] >> (line & 7) & 1;
}
