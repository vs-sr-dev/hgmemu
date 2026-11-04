/* hgmemu - NEC uPD78C11 (87AD series) CPU with its on-chip timers, event counter,
 * ports and interrupt controller. Written from the uPD78C10A/11A/12A data sheet and
 * the 87AD series user's manual. Serial interface and A/D converter: registers only. */
#ifndef GM_UPD7810_H
#define GM_UPD7810_H

#include <stdint.h>

enum { UPD_PA, UPD_PB, UPD_PC, UPD_PD, UPD_PF };

/* interrupt request and test flags, bit = the irf code of SKIT/SKNIT */
enum
{
	IRF_NMI, IRF_FT0, IRF_FT1, IRF_F1, IRF_F2, IRF_FE0, IRF_FE1, IRF_FEIN, IRF_FAD,
	IRF_FSR, IRF_FST, IRF_ER, IRF_OV, IRF_AN4 = 16, IRF_AN5, IRF_AN6, IRF_AN7, IRF_SB
};

/* PSW */
enum { PSW_CY = 0x01, PSW_L0 = 0x04, PSW_L1 = 0x08, PSW_HC = 0x10, PSW_SK = 0x20, PSW_Z = 0x40 };

typedef struct upd7810
{
	uint8_t r[8];               /* V A B C D E H L */
	uint8_t alt[8];             /* V' A' B' C' D' E' H' L' */
	uint16_t ea, ea_alt;
	uint16_t pc, sp;
	uint8_t psw;
	uint8_t ie;                 /* interrupt enable F/F */
	uint8_t halt;               /* 1 after HLT, 2 after STOP */

	/* ports: output latches PA PB PC PD PF, and the mode registers (1 = input) */
	uint8_t latch[5];
	uint8_t ma, mb, mc, mcc, mf, mm;

	uint32_t irq;               /* request and test flags (IRF_*) */
	uint8_t mkl, mkh;

	/* the two 8-bit timers and the timer F/F (its output is TO) */
	uint8_t tmm, tm0, tm1, cnt0, cnt1, tff;
	/* the 16-bit timer/event counter */
	uint8_t etmm, eom, lv0, lv1, co0, co1;
	uint16_t etm0, etm1, ecnt, ecpt;
	/* registers of the blocks that are not emulated */
	uint8_t smh, sml, txb, rxb, anm, zcm, cr[4];

	uint8_t iram[256];          /* FF00h-FFFFh */
	const uint8_t *irom;        /* 4 KB at 0000h */

	uint32_t pre;               /* states, for the /12 and /384 clocks */
	uint64_t states;            /* since reset; 1 state = 3 oscillator cycles */
	uint32_t to_high;           /* states with the TO pin high, for the sound */

	/* the board */
	void *ctx;
	uint8_t (*read)(void *ctx, uint16_t addr);
	void (*write)(void *ctx, uint16_t addr, uint8_t v);
	uint8_t (*port_in)(void *ctx, int port);            /* the levels on a port's pins */
	void (*port_out)(void *ctx, int port, uint8_t latch); /* a port's output latch changed */
} upd7810;

void upd_reset(upd7810 *c);
/* one instruction, or an interrupt, or a while in HALT; returns the states it took */
int upd_step(upd7810 *c);
/* the level the CPU drives on PC4: TO in control mode, the latch in output mode */
int upd_pc4(const upd7810 *c);
/* memory as the CPU sees it (internal ROM and RAM included), for the debugger */
uint8_t upd_peek(upd7810 *c, uint16_t addr);

/* debugging: the instruction at pc as text, returns its length (dis7810.c) */
int upd_disasm(uint8_t (*peek)(void *ctx, uint16_t addr), void *ctx, uint16_t pc,
	char *out, int n);

#endif
