/* hgmemu - settings kept in hgmemu.ini next to the executable
 *
 * One "key = value" per line, '#' or ';' starts a comment. The window frontend reads it at
 * start and writes it back on exit, with what was chosen in the window. */
#ifndef GM_CONFIG_H
#define GM_CONFIG_H

typedef struct
{
	char game_dir[1024];      /* folder of the last cartridge opened, for the dialog */
	char bios[1024];          /* the CPU's ROM file (or a zip with it) */
	int volume;               /* 0..100 */
	int scale;                /* window height as a multiple of the system's lines */
} config;

extern config g_config;

int config_load(void);
int config_save(void);

#endif
