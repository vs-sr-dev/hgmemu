/* hgmemu - NEC uPD78C11 CPU core (see upd7810.h)
 *
 * Opcodes, state counts and skip conditions follow the instruction table of the
 * uPD78C10A/11A/12A data sheet; flag behaviour follows table 3-2 and chapter 14 of the
 * 87AD series user's manual. 1 state = 3 oscillator cycles. */
#include <string.h>
#include "upd7810.h"

enum { RV, RA, RB, RC, RD, RE, RH, RL };

#define REG_A c->r[RA]
#define REG_V c->r[RV]

static uint16_t pair(const upd7810 *c, int i) { return (uint16_t)(c->r[i] << 8 | c->r[i + 1]); }
static void set_pair(upd7810 *c, int i, uint16_t v) { c->r[i] = (uint8_t)(v >> 8); c->r[i + 1] = (uint8_t)v; }

/* ---- memory ---- */

static uint8_t rd(upd7810 *c, uint16_t a)
{
	if (a < 0x1000)
		return c->irom[a];
	if (a >= 0xFF00 && (c->mm & 8))
		return c->iram[a & 0xFF];
	return c->read(c->ctx, a);
}

static void wr(upd7810 *c, uint16_t a, uint8_t v)
{
	if (a < 0x1000)
		return;
	if (a >= 0xFF00 && (c->mm & 8))
	{
		c->iram[a & 0xFF] = v;
		return;
	}
	c->write(c->ctx, a, v);
}

uint8_t upd_peek(upd7810 *c, uint16_t a) { return rd(c, a); }

static uint8_t fetch(upd7810 *c) { return rd(c, c->pc++); }

static uint16_t fetch16(upd7810 *c)
{
	const uint8_t lo = fetch(c);
	return (uint16_t)(lo | fetch(c) << 8);
}

static void push(upd7810 *c, uint8_t v) { wr(c, --c->sp, v); }
static uint8_t pop(upd7810 *c) { return rd(c, c->sp++); }

static void push16(upd7810 *c, uint16_t v) { push(c, (uint8_t)(v >> 8)); push(c, (uint8_t)v); }

static uint16_t pop16(upd7810 *c)
{
	const uint8_t lo = pop(c);
	return (uint16_t)(lo | pop(c) << 8);
}

static uint16_t rd16(upd7810 *c, uint16_t a) { return (uint16_t)(rd(c, a) | rd(c, (uint16_t)(a + 1)) << 8); }
static void wr16(upd7810 *c, uint16_t a, uint16_t v) { wr(c, a, (uint8_t)v); wr(c, (uint16_t)(a + 1), (uint8_t)(v >> 8)); }

/* working register: V.wa */
static uint16_t wa(upd7810 *c) { return (uint16_t)(REG_V << 8 | fetch(c)); }

/* rpa / rpa2 addressing (A3..A0); the auto-increments happen here */
static uint16_t rpa(upd7810 *c, int code)
{
	uint16_t a;
	switch (code)
	{
	case 1: return pair(c, RB);
	case 2: return pair(c, RD);
	case 3: return pair(c, RH);
	case 4: a = pair(c, RD); set_pair(c, RD, (uint16_t)(a + 1)); return a;
	case 5: a = pair(c, RH); set_pair(c, RH, (uint16_t)(a + 1)); return a;
	case 6: a = pair(c, RD); set_pair(c, RD, (uint16_t)(a - 1)); return a;
	case 7: a = pair(c, RH); set_pair(c, RH, (uint16_t)(a - 1)); return a;
	case 11: return (uint16_t)(pair(c, RD) + fetch(c));
	case 12: return (uint16_t)(pair(c, RH) + REG_A);
	case 13: return (uint16_t)(pair(c, RH) + c->r[RB]);
	case 14: return (uint16_t)(pair(c, RH) + c->ea);
	case 15: return (uint16_t)(pair(c, RH) + fetch(c));
	}
	return 0;
}

/* rpa3 (LDEAX, STEAX): (DE) (HL) (DE)++ (HL)++ and the indexed forms */
static uint16_t rpa3(upd7810 *c, int code)
{
	uint16_t a;
	switch (code)
	{
	case 4: a = pair(c, RD); set_pair(c, RD, (uint16_t)(a + 2)); return a;
	case 5: a = pair(c, RH); set_pair(c, RH, (uint16_t)(a + 2)); return a;
	}
	return rpa(c, code);
}

/* ---- ports and special registers ---- */

static uint8_t port_read(upd7810 *c, int p)
{
	const uint8_t pins = c->port_in ? c->port_in(c->ctx, p) : 0xFF;
	uint8_t in = 0xFF;                       /* 1 = the pin is read */
	switch (p)
	{
	case UPD_PA: in = c->ma; break;
	case UPD_PB: in = c->mb; break;
	case UPD_PC: in = c->mc | c->mcc; break;
	case UPD_PD: in = (c->mm & 7) ? 0xFF : 0x00; break;
	case UPD_PF: in = c->mf; break;
	}
	return (uint8_t)((c->latch[p] & ~in) | (pins & in));
}

static void port_write(upd7810 *c, int p, uint8_t v)
{
	c->latch[p] = v;
	if (c->port_out)
		c->port_out(c->ctx, p, v);
}

static void tmm_write(upd7810 *c, uint8_t v)
{
	if (v & 0x10)
		c->cnt0 = 0;
	if (v & 0x80)
		c->cnt1 = 0;
	if ((v & 3) == 3)
		c->tff = 0;
	c->tmm = v;
}

static void eom_write(upd7810 *c, uint8_t v)
{
	if (v & 0x04) c->lv0 = 0;
	if (v & 0x08) c->lv0 = 1;
	if (v & 0x01) c->co0 = c->lv0;
	if (v & 0x40) c->lv1 = 0;
	if (v & 0x80) c->lv1 = 1;
	if (v & 0x10) c->co1 = c->lv1;
	c->eom = v & 0x22;                       /* LO and LRE bits return to 0 by themselves */
}

static const int8_t s_sr_port[41] = {
	[0] = UPD_PA + 1, [1] = UPD_PB + 1, [2] = UPD_PC + 1, [3] = UPD_PD + 1, [5] = UPD_PF + 1
};

static uint8_t sr_read(upd7810 *c, int sr)
{
	if (sr <= 5 && s_sr_port[sr])
		return port_read(c, s_sr_port[sr] - 1);
	switch (sr)
	{
	case 6: return c->mkh;
	case 7: return c->mkl;
	case 8: return c->anm;
	case 9: return c->smh;
	case 10: return c->sml;
	case 11: return c->eom;
	case 12: return c->etmm;
	case 13: return c->tmm;
	case 16: return c->mm;
	case 17: return c->mcc;
	case 18: return c->ma;
	case 19: return c->mb;
	case 20: return c->mc;
	case 23: return c->mf;
	case 24: return c->txb;
	case 25: return c->rxb;
	case 26: return c->tm0;
	case 27: return c->tm1;
	case 32: case 33: case 34: case 35: return c->cr[sr - 32];
	case 40: return c->zcm;
	}
	return 0xFF;
}

static void sr_write(upd7810 *c, int sr, uint8_t v)
{
	if (sr <= 5 && s_sr_port[sr])
	{
		port_write(c, s_sr_port[sr] - 1, v);
		return;
	}
	switch (sr)
	{
	case 6: c->mkh = v; break;
	case 7: c->mkl = v; break;
	case 8: c->anm = v; break;
	case 9: c->smh = v; break;
	case 10: c->sml = v; break;
	case 11: eom_write(c, v); break;
	case 12: c->etmm = v; break;
	case 13: tmm_write(c, v); break;
	case 16: c->mm = v; break;
	case 17: c->mcc = v; port_write(c, UPD_PC, c->latch[UPD_PC]); break;
	case 18: c->ma = v; port_write(c, UPD_PA, c->latch[UPD_PA]); break;
	case 19: c->mb = v; port_write(c, UPD_PB, c->latch[UPD_PB]); break;
	case 20: c->mc = v; port_write(c, UPD_PC, c->latch[UPD_PC]); break;
	case 23: c->mf = v; break;
	case 24: c->txb = v; break;
	case 26: c->tm0 = v; break;
	case 27: c->tm1 = v; break;
	case 40: c->zcm = v; break;
	}
}

int upd_pc4(const upd7810 *c)
{
	if (c->mcc & 0x10)
		return c->tff;
	if (c->mc & 0x10)
		return 0;                            /* input: not driven */
	return c->latch[UPD_PC] >> 4 & 1;
}

/* ---- timers, event counter ---- */

static void co_output(upd7810 *c, int ch)
{
	if (ch == 0)
	{
		c->co0 = c->lv0;
		if (c->eom & 0x02)
			c->lv0 ^= 1;
	}
	else
	{
		c->co1 = c->lv1;
		if (c->eom & 0x20)
			c->lv1 ^= 1;
	}
}

static void tick(upd7810 *c, int n)
{
	while (n-- > 0)
	{
		const uint32_t pre = c->pre++;
		const int clk12 = (pre & 3) == 0, clk384 = (pre & 127) == 0;
		const uint8_t tmm = c->tmm;
		int m0 = 0, m1 = 0;

		if (!(tmm & 0x10))
		{
			const int ck = tmm >> 2 & 3;
			if (((ck == 0 && clk12) || (ck == 1 && clk384)) && ++c->cnt0 == c->tm0)
			{
				c->cnt0 = 0;
				m0 = 1;
				c->irq |= 1u << IRF_FT0;
			}
		}
		if (!(tmm & 0x80))
		{
			const int ck = tmm >> 5 & 3;
			if (((ck == 0 && clk12) || (ck == 1 && clk384) || (ck == 3 && m0)) && ++c->cnt1 == c->tm1)
			{
				c->cnt1 = 0;
				m1 = 1;
				c->irq |= 1u << IRF_FT1;
			}
		}
		const uint8_t to_was = c->tff;
		switch (tmm & 3)
		{
		case 0: c->tff ^= (uint8_t)m0; break;
		case 1: c->tff ^= (uint8_t)m1; break;
		case 2: c->tff ^= 1; break;
		case 3: c->tff = 0; break;
		}

		const uint8_t etmm = c->etmm;
		const int em = etmm >> 2 & 3, et = etmm & 3;
		if (to_was && !c->tff && et >= 2)
		{
			/* TO falling edge: capture, INTEIN, and the clear of mode 10 */
			c->irq |= 1u << IRF_FEIN;
			c->ecpt = c->ecnt;
			if (em == 2)
				c->ecnt = 0;
		}
		if (em == 0)
			c->ecnt = 0;
		else if (et <= 1 && clk12)           /* CI is not connected: taken as high */
		{
			if (++c->ecnt == 0)
				c->irq |= 1u << IRF_OV;
			const int e0 = c->ecnt == c->etm0, e1 = c->ecnt == c->etm1;
			if (e0)
				c->irq |= 1u << IRF_FE0;
			if (e1)
			{
				c->irq |= 1u << IRF_FE1;
				if (em == 3)
					c->ecnt = 0;
			}
			if (e0 || e1)
			{
				const int t0 = etmm >> 4 & 3, t1 = etmm >> 6 & 3;
				if ((e0 && t0 != 1) || (e1 && t0 == 3))
					co_output(c, 0);
				if ((e1 && t1 != 1) || (e0 && t1 == 3))
					co_output(c, 1);
			}
		}
		c->to_high += (uint32_t)upd_pc4(c);
	}
}

/* ---- arithmetic ---- */

static void set_z(upd7810 *c, unsigned v)
{
	if (v)
		c->psw &= (uint8_t)~PSW_Z;
	else
		c->psw |= PSW_Z;
}

static void set_flag(upd7810 *c, uint8_t f, int on)
{
	if (on)
		c->psw |= f;
	else
		c->psw &= (uint8_t)~f;
}

static void skip_if(upd7810 *c, int cond)
{
	if (cond)
		c->psw |= PSW_SK;
}

/* the 15 ALU operations, numbered as in their opcodes: 1 AN 2 XR 3 OR 4 ADDNC 5 GT
 * 6 SUBNB 7 LT 8 ADD 9 ON 10 ADC 11 OFF 12 SUB 13 NE 14 SBB 15 EQ (0 is a move).
 * Returns 1 if the result is to be stored. */
static int alu8(upd7810 *c, int op, uint8_t x, uint8_t y, uint8_t *out)
{
	unsigned r;
	int cin = 0, sub = 0;
	switch (op)
	{
	case 0: *out = y; return 1;
	case 1: *out = x & y; set_z(c, *out); return 1;
	case 2: *out = x ^ y; set_z(c, *out); return 1;
	case 3: *out = x | y; set_z(c, *out); return 1;
	case 9: set_z(c, x & y); skip_if(c, (x & y) != 0); return 0;
	case 11: set_z(c, x & y); skip_if(c, (x & y) == 0); return 0;
	case 4: case 8: break;
	case 10: cin = c->psw & PSW_CY; break;
	case 5: cin = 1; sub = 1; break;
	case 14: cin = c->psw & PSW_CY; sub = 1; break;
	default: sub = 1; break;
	}
	if (sub)
	{
		r = (unsigned)x - y - cin;
		set_flag(c, PSW_HC, (x & 15) < (y & 15) + cin);
	}
	else
	{
		r = (unsigned)x + y + cin;
		set_flag(c, PSW_HC, (x & 15) + (y & 15) + cin > 15);
	}
	const int carry = (r & 0x100) != 0;
	set_flag(c, PSW_CY, carry);
	set_z(c, r & 0xFF);
	*out = (uint8_t)r;
	switch (op)
	{
	case 4: case 6: skip_if(c, !carry); return 1;
	case 5: skip_if(c, !carry); return 0;
	case 7: skip_if(c, carry); return 0;
	case 13: skip_if(c, (r & 0xFF) != 0); return 0;
	case 15: skip_if(c, (r & 0xFF) == 0); return 0;
	}
	return 1;
}

static int alu16(upd7810 *c, int op, uint16_t x, uint16_t y, uint16_t *out)
{
	uint32_t r;
	int cin = 0, sub = 0;
	switch (op)
	{
	case 1: *out = x & y; set_z(c, *out); return 1;
	case 2: *out = x ^ y; set_z(c, *out); return 1;
	case 3: *out = x | y; set_z(c, *out); return 1;
	case 9: set_z(c, x & y); skip_if(c, (x & y) != 0); return 0;
	case 11: set_z(c, x & y); skip_if(c, (x & y) == 0); return 0;
	case 4: case 8: break;
	case 10: cin = c->psw & PSW_CY; break;
	case 5: cin = 1; sub = 1; break;
	case 14: cin = c->psw & PSW_CY; sub = 1; break;
	default: sub = 1; break;
	}
	if (sub)
	{
		r = (uint32_t)x - y - cin;
		set_flag(c, PSW_HC, (x & 15) < (y & 15) + cin);
	}
	else
	{
		r = (uint32_t)x + y + cin;
		set_flag(c, PSW_HC, (x & 15) + (y & 15) + cin > 15);
	}
	const int carry = (r & 0x10000) != 0;
	set_flag(c, PSW_CY, carry);
	set_z(c, r & 0xFFFF);
	*out = (uint16_t)r;
	switch (op)
	{
	case 4: case 6: skip_if(c, !carry); return 1;
	case 5: skip_if(c, !carry); return 0;
	case 7: skip_if(c, carry); return 0;
	case 13: skip_if(c, (r & 0xFFFF) != 0); return 0;
	case 15: skip_if(c, (r & 0xFFFF) == 0); return 0;
	}
	return 1;
}

static uint8_t inr(upd7810 *c, uint8_t v)
{
	const uint8_t r = (uint8_t)(v + 1);
	set_flag(c, PSW_HC, (v & 15) == 15);
	set_z(c, r);
	skip_if(c, r == 0);
	return r;
}

static uint8_t dcr(upd7810 *c, uint8_t v)
{
	const uint8_t r = (uint8_t)(v - 1);
	set_flag(c, PSW_HC, (v & 15) == 0);
	set_z(c, r);
	skip_if(c, v == 0);
	return r;
}

static void daa(upd7810 *c)
{
	const uint8_t a = REG_A, lo = a & 15, hi = a >> 4;
	const int cy = c->psw & PSW_CY, hc = c->psw & PSW_HC;
	uint8_t add;
	if (hc)
		add = (hi <= 9 && !cy) ? 0x06 : 0x66;
	else if (lo <= 9)
		add = (hi <= 9 && !cy) ? 0x00 : 0x60;
	else
		add = (hi < 9 && !cy) ? 0x06 : 0x66;
	const unsigned r = (unsigned)a + add;
	set_flag(c, PSW_HC, (a & 15) + (add & 15) > 15);
	set_flag(c, PSW_CY, (r > 0xFF) || (add & 0x60));
	REG_A = (uint8_t)r;
	set_z(c, REG_A);
}

/* ---- instruction lengths, for skipping ---- */

static int len_main(uint8_t op)
{
	switch (op)
	{
	case 0x04: case 0x14: case 0x24: case 0x34: case 0x44:
	case 0x05: case 0x15: case 0x25: case 0x35: case 0x45: case 0x55: case 0x65: case 0x75:
	case 0x40: case 0x54: case 0x71:
		return 3;
	case 0x01: case 0x07: case 0x16: case 0x17: case 0x26: case 0x27: case 0x36: case 0x37:
	case 0x46: case 0x47: case 0x56: case 0x57: case 0x66: case 0x67: case 0x76: case 0x77:
	case 0x20: case 0x30: case 0x49: case 0x4A: case 0x4B: case 0x4E: case 0x4F: case 0x63:
	case 0xAB: case 0xAF: case 0xBB: case 0xBF:
		return 2;
	}
	if ((op >= 0x58 && op <= 0x5F) || (op >= 0x68 && op <= 0x6F) || (op >= 0x78 && op <= 0x7F))
		return 2;
	return 1;
}

static int is_word_mov(uint8_t b1)                /* 70 xx with a 16-bit address */
{
	return (b1 & 0xCE) == 0x0E || (b1 >= 0x68 && b1 <= 0x6F) || (b1 >= 0x78 && b1 <= 0x7F);
}

/* the skipped instruction's bytes are passed over: returns the idle states */
static int skip(upd7810 *c, uint8_t op)
{
	uint8_t b1;
	switch (op)
	{
	case 0x48:
		b1 = fetch(c);
		if ((b1 & 0xE0) == 0x80 && ((b1 & 15) == 11 || (b1 & 15) == 15))
		{
			c->pc++;
			return 11;
		}
		return 8;
	case 0x4C: case 0x4D: case 0x60:
		c->pc++;
		return 8;
	case 0x64:
		c->pc += 2;
		return 11;
	case 0x70:
		b1 = fetch(c);
		if (is_word_mov(b1))
		{
			c->pc += 2;
			return 14;
		}
		return 8;
	case 0x74:
		b1 = fetch(c);
		if (!(b1 & 0x80) || !(b1 & 7))
		{
			c->pc++;
			return 11;
		}
		return 8;
	}
	const int n = len_main(op);
	c->pc = (uint16_t)(c->pc + n - 1);
	return n == 1 ? 4 : n == 2 ? 7 : 10;
}

/* ---- the prefixed groups ---- */

static uint8_t *r2(upd7810 *c, int i) { return &c->r[i & 3]; }  /* 1 A, 2 B, 3 C */

static int op48(upd7810 *c)
{
	const uint8_t b = fetch(c);
	uint8_t *r = r2(c, b);
	uint8_t v, cy;
	uint16_t a;

	switch (b)
	{
	case 0x01: case 0x02: case 0x03:           /* SLRC */
		set_flag(c, PSW_CY, *r & 1); *r >>= 1; skip_if(c, c->psw & PSW_CY); return 8;
	case 0x05: case 0x06: case 0x07:           /* SLLC */
		set_flag(c, PSW_CY, *r >> 7); *r <<= 1; skip_if(c, c->psw & PSW_CY); return 8;
	case 0x0A: skip_if(c, c->psw & PSW_CY); return 8;   /* SK */
	case 0x0B: skip_if(c, c->psw & PSW_HC); return 8;
	case 0x0C: skip_if(c, c->psw & PSW_Z); return 8;
	case 0x1A: skip_if(c, !(c->psw & PSW_CY)); return 8;  /* SKN */
	case 0x1B: skip_if(c, !(c->psw & PSW_HC)); return 8;
	case 0x1C: skip_if(c, !(c->psw & PSW_Z)); return 8;
	case 0x21: case 0x22: case 0x23:           /* SLR */
		set_flag(c, PSW_CY, *r & 1); *r >>= 1; return 8;
	case 0x25: case 0x26: case 0x27:           /* SLL */
		set_flag(c, PSW_CY, *r >> 7); *r <<= 1; return 8;
	case 0x28: c->pc = c->ea; return 8;        /* JEA */
	case 0x29: push16(c, c->pc); c->pc = pair(c, RB); return 17;  /* CALB */
	case 0x2A: c->psw &= (uint8_t)~PSW_CY; return 8;  /* CLC */
	case 0x2B: c->psw |= PSW_CY; return 8;     /* STC */
	case 0x2D: case 0x2E: case 0x2F:           /* MUL */
		c->ea = (uint16_t)(REG_A * *r); return 32;
	case 0x31: case 0x32: case 0x33:           /* RLR */
		cy = c->psw & PSW_CY;
		set_flag(c, PSW_CY, *r & 1); *r = (uint8_t)(*r >> 1 | cy << 7); return 8;
	case 0x35: case 0x36: case 0x37:           /* RLL */
		cy = c->psw & PSW_CY;
		set_flag(c, PSW_CY, *r >> 7); *r = (uint8_t)(*r << 1 | cy); return 8;
	case 0x38:                                 /* RLD */
		a = pair(c, RH); v = rd(c, a);
		wr(c, a, (uint8_t)(v << 4 | (REG_A & 15)));
		REG_A = (uint8_t)((REG_A & 0xF0) | v >> 4);
		return 17;
	case 0x39:                                 /* RRD */
		a = pair(c, RH); v = rd(c, a);
		wr(c, a, (uint8_t)(REG_A << 4 | v >> 4));
		REG_A = (uint8_t)((REG_A & 0xF0) | (v & 15));
		return 17;
	case 0x3A: REG_A = (uint8_t)-REG_A; return 8;      /* NEGA */
	case 0x3B: c->halt = 1; return 12;         /* HLT */
	case 0x3D: case 0x3E: case 0x3F:           /* DIV */
		if (*r == 0)
		{
			*r = (uint8_t)c->ea;
			c->ea = 0xFFFF;
		}
		else
		{
			const uint8_t rem = (uint8_t)(c->ea % *r);
			c->ea = (uint16_t)(c->ea / *r);
			*r = rem;
		}
		return 59;
	case 0xA0: set_flag(c, PSW_CY, c->ea & 1); c->ea >>= 1; return 8;        /* DSLR */
	case 0xA4: set_flag(c, PSW_CY, c->ea >> 15); c->ea <<= 1; return 8;      /* DSLL */
	case 0xA8:                                 /* TABLE */
		a = (uint16_t)(c->pc + 1 + REG_A);
		c->r[RC] = rd(c, a);
		c->r[RB] = rd(c, (uint16_t)(a + 1));
		return 17;
	case 0xB0:                                 /* DRLR */
		cy = c->psw & PSW_CY;
		set_flag(c, PSW_CY, c->ea & 1); c->ea = (uint16_t)(c->ea >> 1 | cy << 15); return 8;
	case 0xB4:                                 /* DRLL */
		cy = c->psw & PSW_CY;
		set_flag(c, PSW_CY, c->ea >> 15); c->ea = (uint16_t)(c->ea << 1 | cy); return 8;
	case 0xBB: c->halt = 2; return 12;         /* STOP */
	case 0xC0: c->ea = c->ecnt; return 14;     /* DMOV EA,ECNT */
	case 0xC1: c->ea = c->ecpt; return 14;     /* DMOV EA,ECPT */
	case 0xD2: c->etm0 = c->ea; return 14;     /* DMOV ETM0,EA */
	case 0xD3: c->etm1 = c->ea; return 14;     /* DMOV ETM1,EA */
	}
	if (b >= 0x40 && b <= 0x54)                /* SKIT */
	{
		const uint32_t bit = 1u << (b - 0x40);
		if (b == 0x40)
			skip_if(c, 1);                     /* NMI pin: high, nothing pulls it */
		else
		{
			skip_if(c, (c->irq & bit) != 0);
			c->irq &= ~bit;
		}
		return 8;
	}
	if (b >= 0x60 && b <= 0x74)                /* SKNIT */
	{
		const uint32_t bit = 1u << (b - 0x60);
		if (b != 0x60)
		{
			skip_if(c, !(c->irq & bit));
			c->irq &= ~bit;
		}
		return 8;
	}
	if ((b & 0xE0) == 0x80)                    /* LDEAX, STEAX */
	{
		const int code = b & 15;
		if (code >= 2 && code != 6 && code != 7 && code != 8 && code != 9 && code != 10)
		{
			a = rpa3(c, code);
			if (b & 0x10)
				wr16(c, a, c->ea);
			else
				c->ea = rd16(c, a);
			return code >= 11 ? 20 : 14;
		}
	}
	return 8;                                  /* not an instruction */
}

static int op60(upd7810 *c)
{
	const uint8_t b = fetch(c);
	const int op = b >> 3 & 15;
	uint8_t *r = &c->r[b & 7], res;
	if (b & 0x80)
	{
		if (op && alu8(c, op, REG_A, *r, &res))
			REG_A = res;
	}
	else if (op && op != 9 && op != 11 && alu8(c, op, *r, REG_A, &res))
		*r = res;
	return 8;
}

static int op64(upd7810 *c)
{
	const uint8_t b = fetch(c), imm = fetch(c);
	const int sr = (b >> 4 & 8) | (b & 7), op = b >> 3 & 15;
	uint8_t res;
	if (op == 0)
	{
		sr_write(c, sr, imm);
		return 14;
	}
	if (alu8(c, op, sr_read(c, sr), imm, &res))
	{
		sr_write(c, sr, res);
		return 20;
	}
	return 14;
}

static int op70(upd7810 *c)
{
	const uint8_t b = fetch(c);
	uint16_t a;
	uint8_t res;
	switch (b)
	{
	case 0x0E: wr16(c, fetch16(c), c->sp); return 20;          /* SSPD */
	case 0x0F: c->sp = rd16(c, fetch16(c)); return 20;         /* LSPD */
	case 0x1E: wr16(c, fetch16(c), pair(c, RB)); return 20;    /* SBCD */
	case 0x1F: set_pair(c, RB, rd16(c, fetch16(c))); return 20;
	case 0x2E: wr16(c, fetch16(c), pair(c, RD)); return 20;    /* SDED */
	case 0x2F: set_pair(c, RD, rd16(c, fetch16(c))); return 20;
	case 0x3E: wr16(c, fetch16(c), pair(c, RH)); return 20;    /* SHLD */
	case 0x3F: set_pair(c, RH, rd16(c, fetch16(c))); return 20;
	case 0x41: case 0x42: case 0x43: case 0x61: case 0x62: case 0x63:  /* EADD, ESUB */
	{
		uint16_t r16;
		alu16(c, b & 0x20 ? 12 : 8, c->ea, c->r[b & 3], &r16);
		c->ea = r16;
		return 11;
	}
	}
	if (b >= 0x68 && b <= 0x6F)
	{
		c->r[b & 7] = rd(c, fetch16(c));
		return 17;
	}
	if (b >= 0x78 && b <= 0x7F)
	{
		wr(c, fetch16(c), c->r[b & 7]);
		return 17;
	}
	if ((b & 0x80) && (b & 7) && (b >> 3 & 15))  /* ADDX ... EQAX */
	{
		a = rpa(c, b & 7);
		if (alu8(c, b >> 3 & 15, REG_A, rd(c, a), &res))
			REG_A = res;
		return 11;
	}
	return 8;
}

static int op74(upd7810 *c)
{
	const uint8_t b = fetch(c);
	const int op = b >> 3 & 15;
	uint8_t res;
	if (!(b & 0x80))
	{
		const uint8_t imm = fetch(c);
		uint8_t *r = &c->r[b & 7];
		if (op && alu8(c, op, *r, imm, &res))
			*r = res;
		return 11;
	}
	if ((b & 7) == 0)                          /* A op (V.wa) */
	{
		if (op && alu8(c, op, REG_A, rd(c, wa(c)), &res))
			REG_A = res;
		return 14;
	}
	if ((b & 4) && (b & 3) && op)              /* EA op rp3 */
	{
		uint16_t r16;
		if (alu16(c, op, c->ea, pair(c, (b & 3) * 2), &r16))
			c->ea = r16;
		return 11;
	}
	return 8;
}

/* ---- the main opcode map ---- */

static uint16_t get_rp(upd7810 *c, int i)  /* rp/rp2: SP BC DE HL EA */
{
	switch (i)
	{
	case 0: return c->sp;
	case 4: return c->ea;
	}
	return pair(c, i * 2);
}

static void set_rp(upd7810 *c, int i, uint16_t v)
{
	switch (i)
	{
	case 0: c->sp = v; return;
	case 4: c->ea = v; return;
	}
	set_pair(c, i * 2, v);
}

static uint16_t get_rp1(upd7810 *c, int i)  /* rp1: VA BC DE HL EA */
{
	return i == 4 ? c->ea : pair(c, i * 2);
}

static void set_rp1(upd7810 *c, int i, uint16_t v)
{
	if (i == 4)
		c->ea = v;
	else
		set_pair(c, i * 2, v);
}

static uint8_t get_r1(upd7810 *c, int i)  /* r1: EAH EAL B C D E H L */
{
	return i == 0 ? (uint8_t)(c->ea >> 8) : i == 1 ? (uint8_t)c->ea : c->r[i];
}

static void set_r1(upd7810 *c, int i, uint8_t v)
{
	if (i == 0)
		c->ea = (uint16_t)((c->ea & 0x00FF) | v << 8);
	else if (i == 1)
		c->ea = (uint16_t)((c->ea & 0xFF00) | v);
	else
		c->r[i] = v;
}

static void swap8(uint8_t *x, uint8_t *y) { const uint8_t t = *x; *x = *y; *y = t; }

static int execute(upd7810 *c)
{
	const uint8_t op = fetch(c);
	uint16_t a;
	uint8_t v, res;

	if (c->psw & PSW_SK)
	{
		c->psw &= (uint8_t)~PSW_SK;
		return skip(c, op);
	}
	/* stacked MVI A / MVI L, LXI H: only the first of a run is executed */
	if (op == 0x69 && (c->psw & PSW_L1))
	{
		c->pc++;
		return 7;
	}
	if ((op == 0x6F && (c->psw & PSW_L0)) || (op == 0x34 && (c->psw & PSW_L0)))
	{
		c->pc = (uint16_t)(c->pc + (op == 0x34 ? 2 : 1));
		return op == 0x34 ? 10 : 7;
	}
	c->psw &= (uint8_t)~(PSW_L0 | PSW_L1);

	switch (op)
	{
	case 0x00: return 4;                                         /* NOP */
	case 0x01: REG_A = rd(c, wa(c)); return 10;                  /* LDAW */
	case 0x02: case 0x12: case 0x22: case 0x32:                  /* INX rp */
		set_rp(c, op >> 4, (uint16_t)(get_rp(c, op >> 4) + 1)); return 7;
	case 0x03: case 0x13: case 0x23: case 0x33:                  /* DCX rp */
		set_rp(c, op >> 4, (uint16_t)(get_rp(c, op >> 4) - 1)); return 7;
	case 0x04: case 0x14: case 0x24: case 0x34: case 0x44:       /* LXI */
		set_rp(c, op >> 4, fetch16(c));
		if (op == 0x34)
			c->psw |= PSW_L0;
		return 10;
	case 0x05: case 0x15: case 0x25: case 0x35:                  /* ANIW ... */
	case 0x45: case 0x55: case 0x65: case 0x75:
	{
		const int aop = (op >> 4) << 1 | 1;
		a = wa(c);
		v = fetch(c);
		if (alu8(c, aop, rd(c, a), v, &res))
		{
			wr(c, a, res);
			return 19;
		}
		return 13;
	}
	case 0x07: case 0x16: case 0x17: case 0x26: case 0x27: case 0x36: case 0x37:  /* A,byte */
	case 0x46: case 0x47: case 0x56: case 0x57: case 0x66: case 0x67: case 0x76: case 0x77:
		v = fetch(c);
		if (alu8(c, (op >> 4) << 1 | (op & 1), REG_A, v, &res))
			REG_A = res;
		return 7;
	case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0E: case 0x0F:
		REG_A = get_r1(c, op & 7); return 4;                     /* MOV A,r1 */
	case 0x10:                                                   /* EXA */
	{
		swap8(&c->r[RV], &c->alt[RV]);
		swap8(&c->r[RA], &c->alt[RA]);
		const uint16_t t = c->ea;
		c->ea = c->ea_alt;
		c->ea_alt = t;
		return 4;
	}
	case 0x11:                                                   /* EXX */
		for (int i = RB; i <= RL; i++)
			swap8(&c->r[i], &c->alt[i]);
		return 4;
	case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
		set_r1(c, op & 7, REG_A); return 4;                      /* MOV r1,A */
	case 0x20: a = wa(c); wr(c, a, inr(c, rd(c, a))); return 16; /* INRW */
	case 0x30: a = wa(c); wr(c, a, dcr(c, rd(c, a))); return 16; /* DCRW */
	case 0x21: c->pc = pair(c, RB); return 4;                    /* JB */
	case 0x31:                                                   /* BLOCK, a byte at a time */
		a = pair(c, RH);
		wr(c, pair(c, RD), rd(c, a));
		set_pair(c, RH, (uint16_t)(a + 1));
		set_pair(c, RD, (uint16_t)(pair(c, RD) + 1));
		if (c->r[RC]-- != 0)
			c->pc--;
		return 13;
	case 0x40: a = fetch16(c); push16(c, c->pc); c->pc = a; return 16;   /* CALL */
	case 0x41: case 0x42: case 0x43: c->r[op & 3] = inr(c, c->r[op & 3]); return 4;
	case 0x51: case 0x52: case 0x53: c->r[op & 3] = dcr(c, c->r[op & 3]); return 4;
	case 0x48: return op48(c);
	case 0x49: case 0x4A: case 0x4B:                             /* MVIX */
		v = fetch(c); wr(c, rpa(c, op & 3), v); return 10;
	case 0x4C: v = fetch(c); REG_A = sr_read(c, v & 0x3F); return 10;   /* MOV A,sr1 */
	case 0x4D: v = fetch(c); sr_write(c, v & 0x3F, REG_A); return 10;   /* MOV sr,A */
	case 0x4E: case 0x4F:                                        /* JRE */
	{
		int d = (op & 1) << 8 | fetch(c);
		if (d & 0x100)
			d -= 0x200;
		c->pc = (uint16_t)(c->pc + d);
		return 10;
	}
	case 0x50: swap8(&c->r[RH], &c->alt[RH]); swap8(&c->r[RL], &c->alt[RL]); return 4;  /* EXH */
	case 0x54: c->pc = fetch16(c); return 10;                    /* JMP */
	case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
		skip_if(c, rd(c, wa(c)) >> (op & 7) & 1); return 10;     /* BIT */
	case 0x60: return op60(c);
	case 0x61: daa(c); return 4;
	case 0x62:                                                   /* RETI */
		c->pc = pop16(c);
		c->psw = pop(c);
		return 13;
	case 0x63: wr(c, wa(c), REG_A); return 10;                   /* STAW */
	case 0x64: return op64(c);
	case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
		c->r[op & 7] = fetch(c);                                 /* MVI r */
		if (op == 0x69)
			c->psw |= PSW_L1;
		else if (op == 0x6F)
			c->psw |= PSW_L0;
		return 7;
	case 0x70: return op70(c);
	case 0x71: a = wa(c); wr(c, a, fetch(c)); return 13;        /* MVIW */
	case 0x72:                                                   /* SOFTI */
		push(c, c->psw);
		push16(c, c->pc);
		c->pc = 0x0060;
		return 16;
	case 0x74: return op74(c);
	case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
		a = (uint16_t)(0x0800 | (op & 7) << 8 | fetch(c));       /* CALF */
		push16(c, c->pc);
		c->pc = a;
		return 13;
	case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA4:
		set_rp1(c, op & 7, pop16(c)); return 10;                 /* POP */
	case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4:
		push16(c, get_rp1(c, op & 7)); return 13;                /* PUSH */
	case 0xA5: case 0xA6: case 0xA7: c->ea = pair(c, (op & 3) * 2); return 4;   /* DMOV EA,rp3 */
	case 0xB5: case 0xB6: case 0xB7: set_pair(c, (op & 3) * 2, c->ea); return 4;
	case 0xA8: c->ea++; return 7;                                /* INX EA */
	case 0xA9: c->ea--; return 7;                                /* DCX EA */
	case 0xAA: c->ie = 2; return 4;                              /* EI (takes effect after the next) */
	case 0xBA: c->ie = 0; return 4;                              /* DI */
	case 0xB8: c->pc = pop16(c); return 10;                      /* RET */
	case 0xB9: c->pc = pop16(c); c->psw |= PSW_SK; return 10;    /* RETS */
	}
	if (op >= 0x80 && op <= 0x9F)                                /* CALT */
	{
		a = rd16(c, (uint16_t)(0x80 + 2 * (op & 0x1F)));
		push16(c, c->pc);
		c->pc = a;
		return 16;
	}
	if (op >= 0xC0)                                              /* JR */
	{
		int d = op & 0x3F;
		if (d & 0x20)
			d -= 0x40;
		c->pc = (uint16_t)(c->pc + d);
		return 10;
	}
	if ((op & 0x78) == 0x28 || (op & 0x78) == 0x38)              /* LDAX, STAX */
	{
		const int code = (op >> 4 & 8) | (op & 7);
		if ((code >= 1 && code <= 7) || code >= 11)
		{
			a = rpa(c, code);
			if (op & 0x10)
				wr(c, a, REG_A);
			else
				REG_A = rd(c, a);
			return code >= 11 ? 13 : 7;
		}
	}
	return 4;                                                    /* not an instruction */
}

/* ---- interrupts ---- */

static uint32_t unmasked(const upd7810 *c)
{
	const uint32_t mask = (uint32_t)c->mkl | (uint32_t)(c->mkh & 7) << 8;
	return c->irq & ~mask & 0x7FEu;
}

static int interrupt(upd7810 *c)
{
	static const uint16_t vec[5] = { 0x0008, 0x0010, 0x0018, 0x0020, 0x0028 };
	if (c->ie != 1)
	{
		if (c->ie == 2)
			c->ie = 1;
		return 0;
	}
	const uint32_t pend = unmasked(c);
	if (!pend)
		return 0;
	const uint32_t mask = (uint32_t)c->mkl | (uint32_t)(c->mkh & 7) << 8;
	for (int g = 0; g < 5; g++)
	{
		const uint32_t two = 3u << (1 + 2 * g);
		if (!(pend & two))
			continue;
		/* with both sources of a vector unmasked the software tells them apart (SKIT) */
		if ((~mask & two) != two)
			c->irq &= ~(pend & two);
		/* a pending skip or stacking belongs to the interrupted code: RETI brings it back */
		push(c, c->psw);
		push16(c, c->pc);
		c->psw &= (uint8_t)~(PSW_SK | PSW_L0 | PSW_L1);
		c->ie = 0;
		c->pc = vec[g];
		return 16;
	}
	return 0;
}

int upd_step(upd7810 *c)
{
	int st;
	if (c->halt)
	{
		if (c->halt == 1 && unmasked(c))
			c->halt = 0;
		else
		{
			tick(c, 4);
			c->states += 4;
			return 4;
		}
	}
	st = interrupt(c);
	if (!st)
		st = execute(c);
	tick(c, st);
	c->states += (uint64_t)st;
	return st;
}

void upd_reset(upd7810 *c)
{
	c->pc = 0;
	c->psw = 0;
	c->ie = 0;
	c->halt = 0;
	c->irq = 0;
	c->mkl = c->mkh = 0xFF;
	c->ma = c->mb = c->mc = c->mf = 0xFF;
	c->mcc = 0;
	c->mm &= 8;                                  /* RAE is kept */
	c->tmm = 0xFF;
	c->cnt0 = c->cnt1 = 0;
	c->tff = 0;
	c->etmm = c->eom = 0;
	c->ecnt = 0;
	c->smh = 0;
	c->sml = 0x48;
	c->anm = 0;
	c->zcm = 0x06;
	c->r[RV] = c->alt[RV] = 0xFF;   /* table 3-1 */
	c->ea = c->ea_alt = 0;
	if (c->port_out)
		for (int p = 0; p < 5; p++)
			c->port_out(c->ctx, p, c->latch[p]);
}
