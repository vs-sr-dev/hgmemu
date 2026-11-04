/* hgmemu - Hartung Game Master (1990)
 *
 * What the BIOS and the games show of the board (see docs/hardware.md):
 *  - NEC uPD78C11 at 12 MHz: 4 KB mask ROM (0000h), 256 bytes of RAM (FF00h)
 *  - cartridge ROM at 8000h, up to 32 KB; its first byte is AAh
 *  - 4000h-7FFFh: a device chosen by port C: PC0 the 2 KB RAM, PC1 and PC2 the two
 *    SED1520 LCD controllers (A0 = command/data), top and bottom half of the screen
 *  - port A: the eight buttons, active low
 *  - sound: the timer output TO (PC4) drives the speaker */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "gmaster.h"
#include "upd7810.h"
#include "sed1520.h"

#define CLOCK 12000000.0
#define STATES_PER_S (CLOCK / 3)
#define FPS 60.0
#define AUDIO_RATE 48000.0

static upd7810 s_cpu;
static sed1520 s_lcd[2];
static uint8_t s_bios[0x1000];
static uint8_t s_cart[0x8000];
static size_t s_cart_mask;
static uint8_t s_ram[0x800];
static uint32_t s_pad;                   /* PAD_* bits pressed */
static uint32_t s_fb[GM_LCD_W * GM_LCD_H];
static double s_frame_left, s_next_sample;
static uint64_t s_sample_start;
static uint32_t s_to_start;
static float s_hp_in, s_hp_out;
static int16_t s_audio[8192];
static int s_audio_n;
static FILE *s_trace;

/* ---- the bus ---- */

static uint8_t bus_read(void *ctx, uint16_t a)
{
	(void)ctx;
	if (a >= 0x8000)
		return s_cart[(a - 0x8000) & s_cart_mask];
	if (a >= 0x4000)
	{
		const uint8_t pc = s_cpu.latch[UPD_PC];
		uint8_t v = 0xFF;
		if (pc & 1)
			v &= s_ram[a & 0x7FF];
		if (pc & 2)
			v &= sed_read(&s_lcd[0], a & 1);
		if (pc & 4)
			v &= sed_read(&s_lcd[1], a & 1);
		return v;
	}
	return 0xFF;
}

static void bus_write(void *ctx, uint16_t a, uint8_t v)
{
	(void)ctx;
	if (a < 0x4000 || a >= 0x8000)
		return;
	const uint8_t pc = s_cpu.latch[UPD_PC];
	if (pc & 1)
		s_ram[a & 0x7FF] = v;
	if (pc & 2)
		sed_write(&s_lcd[0], a & 1, v);
	if (pc & 4)
		sed_write(&s_lcd[1], a & 1, v);
}

/* the buttons on port A from bit 0 (0 = pressed), as played in Kung Fu: up jumps, down
 * kneels, A kicks and B punches as its instructions screen says */
static const int s_pa_bit[8] = { PAD_RIGHT, PAD_LEFT, PAD_DOWN, PAD_UP, PAD_B, PAD_A, PAD_SELECT, PAD_START };

static uint8_t port_in(void *ctx, int port)
{
	(void)ctx;
	if (port == UPD_PA)
	{
		uint8_t v = 0xFF;
		for (int i = 0; i < 8; i++)
			if (s_pad >> s_pa_bit[i] & 1)
				v &= (uint8_t)~(1u << i);
		return v;
	}
	return 0xFF;
}

/* ---- core interface ---- */

static int gm_load_bios(const uint8_t *data, size_t size, char *err, size_t errn)
{
	if (size != sizeof(s_bios))
	{
		snprintf(err, errn, "not the uPD78C11 ROM: that one is 4096 bytes");
		return 0;
	}
	memcpy(s_bios, data, size);
	return 1;
}

static void gm_reset(void)
{
	memset(&s_cpu, 0, sizeof(s_cpu));
	s_cpu.irom = s_bios;
	s_cpu.read = bus_read;
	s_cpu.write = bus_write;
	s_cpu.port_in = port_in;
	upd_reset(&s_cpu);
	memset(s_lcd, 0, sizeof(s_lcd));
	sed_reset(&s_lcd[0]);
	sed_reset(&s_lcd[1]);
	s_frame_left = 0;
	s_next_sample = STATES_PER_S / AUDIO_RATE;
	s_sample_start = 0;
	s_to_start = 0;
	s_hp_in = s_hp_out = 0;
	s_audio_n = 0;
}

static int gm_load(const uint8_t *rom, size_t size, char *err, size_t errn)
{
	if (size == 0 || size > sizeof(s_cart) || (size & (size - 1)))
	{
		snprintf(err, errn, "not a Game Master cartridge: %u bytes", (unsigned)size);
		return 0;
	}
	memcpy(s_cart, rom, size);
	s_cart_mask = size - 1;
	gm_reset();
	return 1;
}

static void render(void)
{
	static const uint32_t off = 0x00a8b090, on = 0x00283020;
	for (int y = 0; y < GM_LCD_H; y++)
		for (int x = 0; x < GM_LCD_W; x++)
			s_fb[y * GM_LCD_W + x] = sed_pixel(&s_lcd[y >> 5], x, y & 31) ? on : off;
}

/* one sound sample: the share of the time the speaker pin was high, less its DC */
static void sample(void)
{
	const uint32_t high = s_cpu.to_high - s_to_start;
	const uint64_t n = s_cpu.states - s_sample_start;
	s_to_start = s_cpu.to_high;
	s_sample_start = s_cpu.states;
	const float x = n ? (float)high / (float)n : 0.0f;
	s_hp_out = x - s_hp_in + 0.995f * s_hp_out;
	s_hp_in = x;
	if (s_audio_n < (int)(sizeof(s_audio) / sizeof(s_audio[0])))
		s_audio[s_audio_n++] = (int16_t)(s_hp_out * 12000.0f);
}

static uint8_t peek(void *ctx, uint16_t a) { (void)ctx; return upd_peek(&s_cpu, a); }

static void trace(void)
{
	char t[64];
	upd_disasm(peek, NULL, s_cpu.pc, t, sizeof(t));
	const uint8_t *r = s_cpu.r;
	fprintf(s_trace, "%04X  %-22s V%02X A%02X B%02X C%02X D%02X E%02X H%02X L%02X EA%04X SP%04X PSW%02X\n",
		s_cpu.pc, t, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], s_cpu.ea, s_cpu.sp, s_cpu.psw);
}

static void gm_run_frame(void)
{
	s_frame_left += STATES_PER_S / FPS;
	while (s_frame_left > 0)
	{
		if (s_trace)
			trace();
		const int st = upd_step(&s_cpu);
		s_frame_left -= st;
		if ((double)s_cpu.states >= s_next_sample)
		{
			s_next_sample += STATES_PER_S / AUDIO_RATE;
			sample();
		}
	}
	render();
}

static const uint32_t *gm_framebuffer(void) { return s_fb; }

static int gm_audio_take(int16_t *out, int max)
{
	const int n = s_audio_n < max ? s_audio_n : max;
	memcpy(out, s_audio, (size_t)n * sizeof(int16_t));
	memmove(s_audio, s_audio + n, (size_t)(s_audio_n - n) * sizeof(int16_t));
	s_audio_n -= n;
	return n;
}

/* one player: whatever the frontend gives either pad (the keyboard goes to the second one
 * when a controller is plugged in) */
static uint32_t s_pads[2];

static void gm_set_pad(int pad, uint32_t buttons)
{
	if (pad == 0 || pad == 1)
		s_pads[pad] = buttons;
	s_pad = s_pads[0] | s_pads[1];
}

void gm_trace(FILE *f) { s_trace = f; }

static const char *const s_bios_names[] = { "d78c11agf_e19.u1", "gmaster.zip", NULL };

const core core_gmaster = {
	.name = "Hartung Game Master",
	.id = "gmaster",
	.width = GM_LCD_W,
	.height = GM_LCD_H,
	.aspect = (double)GM_LCD_W / GM_LCD_H,
	.fps = FPS,
	.audio_rate = AUDIO_RATE,
	.audio_channels = 1,
	.load = gm_load,
	.reset = gm_reset,
	.run_frame = gm_run_frame,
	.framebuffer = gm_framebuffer,
	.audio_take = gm_audio_take,
	.set_pad = gm_set_pad,
	.load_bios = gm_load_bios,
	.bios_crc = 0x05cc45e5,
	.bios_size = 0x1000,
	.bios_desc = "The Game Master needs the ROM inside its CPU, d78c11agf_e19.u1 (4 KB, "
		"also inside MAME's gmaster.zip). Please show where it is.",
	.bios_names = s_bios_names,
};
