/* hgmemu - opening a cartridge (see game.h)
 *
 * A plain .bin or a zip with one in it (No-Intro and MAME sets are both fine as they are).
 * Cartridges are 8, 16 or 32 KB and start with AAh, the byte the BIOS checks. */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "game.h"
#include "zip.h"
#include "png.h"
#include "os.h"

#define MAX_ENTRIES 64

uint8_t *file_read(const char *path, size_t *size)
{
	FILE *f = os_fopen(path, "rb");
	if (!f)
		return NULL;
	os_fseek(f, 0, SEEK_END);
	long long n = os_ftell(f);
	os_fseek(f, 0, SEEK_SET);
	if (n <= 0 || n > 64 * 1024 * 1024)
	{
		fclose(f);
		return NULL;
	}
	uint8_t *p = malloc((size_t)n);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n)
	{
		free(p);
		p = NULL;
	}
	fclose(f);
	*size = (size_t)n;
	return p;
}

static const char *base_name(const char *p)
{
	const char *b = p;
	for (; *p; p++)
		if (*p == '/' || *p == '\\')
			b = p + 1;
	return b;
}

static int has_ext(const char *name, const char *ext)
{
	size_t n = strlen(name), e = strlen(ext);
	if (n < e)
		return 0;
	for (size_t i = 0; i < e; i++)
		if (tolower((unsigned char)name[n - e + i]) != ext[i])
			return 0;
	return 1;
}

/* "Dig Dug (Japan).zip" -> "Dig Dug" */
static void make_title(const char *path, char *out, size_t n)
{
	snprintf(out, n, "%s", base_name(path));
	char *dot = strrchr(out, '.');
	if (dot && strlen(dot) <= 5 && !strchr(dot, ' '))
		*dot = 0;
	char *paren = strstr(out, " (");
	if (paren && paren != out)
		*paren = 0;
}

/* decide what the image is; takes ownership of data */
static int classify(game *g, uint8_t *data, size_t size, const char *name, char *err, size_t errn)
{
	if (size == core_gmaster.bios_size && crc32_update(0, data, size) == core_gmaster.bios_crc)
	{
		snprintf(err, errn, "%s is the CPU's ROM: keep it beside the games and open a game", name);
		free(data);
		return 0;
	}
	/* 8, 16 or 32 KB, and the byte the BIOS looks for at 8000h */
	if (size < 0x800 || size > 0x8000 || (size & (size - 1)) || (data[0] != 0xaa && data[0] != 0x55))
	{
		snprintf(err, errn, "%s: not a Game Master cartridge (%u bytes)", name, (unsigned)size);
		free(data);
		return 0;
	}
	g->data = data;
	g->size = size;
	g->crc = crc32_update(0, data, size);
	g->sys = &core_gmaster;
	return 1;
}

static int ignorable(const char *name)
{
	static const char *const skip[] = { ".txt", ".nfo", ".diz", ".xml", ".dat", ".jpg", ".png", ".pdf", ".md" };
	for (size_t i = 0; i < sizeof(skip) / sizeof(skip[0]); i++)
		if (has_ext(name, skip[i]))
			return 1;
	return 0;
}

static int open_zip(const uint8_t *zip, size_t size, game *g, const char *path, char *err, size_t errn)
{
	static zip_entry e[MAX_ENTRIES];
	int n = zip_list(zip, size, e, MAX_ENTRIES);
	if (n < 0)
	{
		snprintf(err, errn, "%s: damaged zip file", base_name(path));
		return 0;
	}
	int roms = 0, zips = 0, pick = -1;
	for (int i = 0; i < n; i++)
	{
		const char *b = base_name(e[i].name);
		if (ignorable(b))
			continue;
		if (has_ext(b, ".zip"))
		{
			zips++;
			continue;
		}
		roms++;
		if (pick < 0)
			pick = i;
	}
	if (roms == 0)
	{
		if (zips > 1)
			snprintf(err, errn, "%s holds a whole collection: unpack it and open one game", base_name(path));
		else
			snprintf(err, errn, "%s: no cartridge inside", base_name(path));
		return 0;
	}
	if (roms > 1)
	{
		snprintf(err, errn, "%s holds more than one file: unpack it and open the game", base_name(path));
		return 0;
	}
	uint8_t *data = zip_extract(zip, size, &e[pick]);
	if (!data)
	{
		snprintf(err, errn, "%s: cannot unpack %s", base_name(path), e[pick].name);
		return 0;
	}
	return classify(g, data, e[pick].size, base_name(e[pick].name), err, errn);
}

int game_open(const char *path, game *g, char *err, size_t errn)
{
	memset(g, 0, sizeof(*g));
	size_t size;
	uint8_t *data = file_read(path, &size);
	if (!data)
	{
		snprintf(err, errn, "cannot read %s", base_name(path));
		return 0;
	}
	int ok;
	if (size >= 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4)
	{
		ok = open_zip(data, size, g, path, err, errn);
		free(data);
	}
	else
		ok = classify(g, data, size, base_name(path), err, errn);
	if (!ok)
		return 0;

	make_title(path, g->title, sizeof(g->title));
	return 1;
}

int bios_open(const char *path, uint32_t want_crc, size_t want_size, uint8_t **out, size_t *out_size,
	char *err, size_t errn)
{
	size_t size;
	uint8_t *data = file_read(path, &size);
	*out = NULL;
	if (!data)
	{
		snprintf(err, errn, "cannot read %s", base_name(path));
		return 0;
	}
	if (size >= 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4)
	{
		/* a zip (MAME's gmaster.zip, say): the entry with the right CRC, else the size */
		static zip_entry e[MAX_ENTRIES];
		const int n = zip_list(data, size, e, MAX_ENTRIES);
		int pick = -1;
		for (int i = 0; i < n && pick < 0; i++)
			if (e[i].crc == want_crc)
				pick = i;
		for (int i = 0; i < n && pick < 0; i++)
			if (e[i].size == want_size)
				pick = i;
		uint8_t *b = pick >= 0 ? zip_extract(data, size, &e[pick]) : NULL;
		free(data);
		if (!b)
		{
			snprintf(err, errn, "%s has no %u KB BIOS in it", base_name(path), (unsigned)(want_size / 1024));
			return 0;
		}
		data = b;
		size = e[pick].size;
	}
	if (size != want_size)
	{
		snprintf(err, errn, "%s is not the BIOS (%u KB, it should be %u KB)", base_name(path),
			(unsigned)(size / 1024), (unsigned)(want_size / 1024));
		free(data);
		return 0;
	}
	*out = data;
	*out_size = size;
	return crc32_update(0, data, size) == want_crc ? 1 : 2;
}

void game_free(game *g)
{
	free(g->data);
	memset(g, 0, sizeof(*g));
}
