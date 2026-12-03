/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-splashbright: the word plastron's splash lights the panel at
 * (package/splash/src/bright.h, zybright on the kernel's line, from the
 * launcher's theme.txt, src/boottheme.h): a backlight value within the
 * backlight's maximum, and none for anything else, so the kernel's own
 * level stays. The same for splash-fb.c's display engine (the TrimUI
 * Brick's and Smart Pro's /dev/disp, splash_bright_disp): its ioctl's
 * arguments, within 255. And each splash sets it before its first light,
 * read from their sources as they ship: splash.c before its mode-set,
 * splash-fb.c before its first pan. */
#include "../plastron/buildroot/package/splash/src/bright.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

#define CHECK(cond, what) do { \
	if (cond) printf("  ok   %s\n", what); \
	else { printf("  FAIL %s\n", what); fails++; } \
} while (0)

/* `word` gives the display engine's arguments {0, value, 0, 0} and value */
static int disp_is(const char *word, int value)
{
	unsigned long a[4] = { 9, 9, 9, 9 };

	return splash_bright_disp(word, a) == value && a[0] == 0 && a[1] == (unsigned long)value &&
	       a[2] == 0 && a[3] == 0;
}

/* `word` gives none, and leaves the arguments alone */
static int disp_none(const char *word)
{
	unsigned long a[4] = { 9, 9, 9, 9 };

	return splash_bright_disp(word, a) == -1 && a[0] == 9 && a[1] == 9 && a[2] == 9 && a[3] == 9;
}

/* The source at `path`, whole, or NULL */
static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	char *text = NULL;
	long n;

	if (!f) return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
	    (text = malloc((size_t)n + 1))) {
		if (fread(text, 1, (size_t)n, f) != (size_t)n) { free(text); text = NULL; }
		else text[n] = 0;
	}
	fclose(f);
	return text;
}

/* In `path`'s main, the call `first` comes before the first `then` */
static int before_in_main(const char *path, const char *first, const char *then)
{
	char *text = slurp(path), *m, *a, *b;
	int ok;

	if (!text) { printf("  (cannot read %s)\n", path); return 0; }
	m = strstr(text, "\nint main(");
	a = m ? strstr(m, first) : NULL;
	b = m ? strstr(m, then) : NULL;
	ok = a && b && a < b;
	free(text);
	return ok;
}

#define SPLASH "plastron/buildroot/package/splash/src/"

int main(void)
{
	printf("check-splashbright:\n");
	CHECK(splash_bright_value("74", 255) == 74, "a value within the maximum");
	CHECK(splash_bright_value("255", 255) == 255 && splash_bright_value("1", 255) == 1, "the maximum and the least light");
	CHECK(splash_bright_value("256", 255) == -1, "above the maximum: none");
	CHECK(splash_bright_value("99999999999999999999", 255) == -1, "a number too long to read: none");
	CHECK(splash_bright_value("-", 255) == -1 && splash_bright_value("", 255) == -1 &&
	      splash_bright_value(NULL, 255) == -1, "none kept, an older theme.txt, an older boot.scr: none");
	CHECK(splash_bright_value("0", 255) == -1, "0, no light at all: none");
	CHECK(splash_bright_value("017", 255) == -1 && splash_bright_value("7x", 255) == -1 &&
	      splash_bright_value(" 7", 255) == -1, "a leading zero, a word, a space: none");
	CHECK(splash_bright_value("74", 0) == -1, "a backlight with no maximum: none");

	printf("  splash-fb.c's display engine (/dev/disp, DISP_LCD_SET_BRIGHTNESS):\n");
	CHECK(SPLASH_DISP_LCD_SET_BRIGHTNESS == 0x102 && SPLASH_DISP_BRIGHT_MAX == 255,
	      "the ioctl ZyperOS's src/device/brick.c sets the backlight with, 0 to 255");
	CHECK(disp_is("72", 72), "a rung of the Brick's ladder: screen 0 and the value");
	CHECK(disp_is("2", 2) && disp_is("255", 255), "the ladder's floor and its top");
	CHECK(disp_none("256"), "above 255: none, the arguments untouched");
	CHECK(disp_none("-") && disp_none("") && disp_none(NULL), "none kept, an older boot.scr: none");
	CHECK(disp_none("0"), "0, no light at all: none");
	CHECK(disp_none("017") && disp_none("7x") && disp_none(" 7"), "a leading zero, a word, a space: none");

	printf("  set before the first light, in the sources as they ship:\n");
	CHECK(before_in_main(SPLASH "splash-fb.c", "bright_apply();", "FBIOPAN_DISPLAY"),
	      "splash-fb.c: before its first frame's pan");
	CHECK(before_in_main(SPLASH "splash.c", "bright_apply();", "drmModeSetCrtc("),
	      "splash.c: before its mode-set");
	if (fails) { printf("check-splashbright: %d failed\n", fails); return 1; }
	printf("check-splashbright: all passed\n");
	return 0;
}
