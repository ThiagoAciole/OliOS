/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-r36s-levels: the R36S's volume steps (src/device/r36s_levels.h)
 * and the boost past their top.
 *
 * The speaker's window: its top test.7's step 15 (the Pixel 2's speaker
 * window, read from src/device/pixel2_levels.h), where Tarik heard
 * distortion begin on his V21; the Pixel 2's speaker span under it, so each
 * press is the same number of dB; every press a step up and none bigger than
 * another by more than one raw step. The boost: four of every handheld's
 * 3 dB cells, so the top and the cells together are test.7's first cell
 * past its step 20, to the register's step; the limiter under full scale, so
 * a loud sound's peaks with every cell open stay under step 15's. The jack's:
 * the Pixel 2's EarPods floor, its top the stock kernel's ceiling. No window
 * past that ceiling. The brightness rungs the Pixel 2's, as test.7 had them.
 * And the profile taking the cells from here, Diatom's R36S port holding the
 * same numbers, and the launcher's R36S file naming this header. */
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/device/r36s_levels.h"
#include "../src/boost.h"
#include "../src/eqdsp.h"

static int fails, checks;

static void ck(int cond, const char *fmt, ...)
{
	va_list ap;

	checks++;
	if (cond) return;
	fails++;
	fprintf(stderr, "FAIL: ");
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* A #define's number in a source file, -1 when it has none */
static long define_in(const char *path, const char *name)
{
	FILE *f = fopen(path, "r");
	char line[256], key[64];
	long v;

	if (!f) return -1;
	while (fgets(line, sizeof line, f))
		if (sscanf(line, "#define %63s %ld", key, &v) == 2 && !strcmp(key, name)) {
			fclose(f);
			return v;
		}
	fclose(f);
	return -1;
}

/* A #define's text (its rest of the line), "" when none */
static void define_text(const char *path, const char *name, char *out, size_t n)
{
	FILE *f = fopen(path, "r");
	char line[512], key[64];
	int at;

	out[0] = '\0';
	if (!f) return;
	while (fgets(line, sizeof line, f))
		if (sscanf(line, "#define %63s %n", key, &at) == 1 && !strcmp(key, name)) {
			snprintf(out, n, "%s", line + at);
			out[strcspn(out, "\r\n")] = '\0';
			break;
		}
	fclose(f);
}

static double db_of(long raw)   /* the codec's dB for a raw value: -95 dB to 0 dB, a line */
{
	return -95.0 + 95.0 * (double)raw / GAIN_RAW_MAX;
}

/* The register's own dB for a raw value: DDAC_VOL is 0.375 dB a step of
 * attenuation (the BSP's and ArkOS's -6.75 dB at 0x12 is 18 of them) */
static double reg_db(long raw) { return -0.375 * (double)(GAIN_RAW_MAX - raw); }

/* test.7's raw value at step v: the Pixel 2's speaker window, which it had */
static long test7_raw(int v)
{
	long top = define_in("src/device/pixel2_levels.h", "SPK_ATT_TOP");
	long bot = define_in("src/device/pixel2_levels.h", "SPK_ATT_BOTTOM");

	return v == 0 ? 0 : GAIN_RAW_MAX - aout_level_to_raw(v, VOL_MAX, (int)top, (int)bot);
}

static void the_speaker(void)
{
	long p_top = define_in("src/device/pixel2_levels.h", "SPK_ATT_TOP");
	long p_bot = define_in("src/device/pixel2_levels.h", "SPK_ATT_BOTTOM");
	long lo = 1000, hi = 0;
	int v;

	ck(p_top >= 0 && p_bot > p_top, "speaker: the Pixel 2's window read (%ld-%ld)", p_top, p_bot);
	ck(px2_gain_raw(0, 0) == 0, "speaker: position 0 is the cut, raw 0");
	ck(px2_gain_raw(20, 0) == test7_raw(15),
	   "speaker: step 20 is test.7's step 15 (raw %ld), where distortion began; got %ld",
	   test7_raw(15), px2_gain_raw(20, 0));
	ck(px2_gain_raw(20, 0) == 231 && fabs(reg_db(px2_gain_raw(20, 0)) + 9.0) < 1e-9,
	   "speaker: top raw 231, -9.0 dB; got %ld", px2_gain_raw(20, 0));
	ck(px2_gain_raw(1, 0) == 139, "speaker: step 1 raw 139; got %ld", px2_gain_raw(1, 0));
	ck(SPK_ATT_BOTTOM - SPK_ATT_TOP == p_bot - p_top,
	   "speaker: the Pixel 2's span under the top (%ld steps); got %d", p_bot - p_top,
	   SPK_ATT_BOTTOM - SPK_ATT_TOP);
	for (v = 1; v < VOL_MAX; v++) {
		long d = px2_gain_raw(v + 1, 0) - px2_gain_raw(v, 0);

		ck(d > 0, "speaker: position %d louder than %d", v + 1, v);
		if (d < lo) lo = d;
		if (d > hi) hi = d;
	}
	ck(hi - lo <= 1, "speaker: even steps, %ld to %ld raw a press", lo, hi);
	ck(fabs((db_of(px2_gain_raw(20, 0)) - db_of(px2_gain_raw(1, 0))) / 19 - 1.8) < 0.1,
	   "speaker: about 1.8 dB a press, as the Pixel 2's; got %.2f",
	   (db_of(px2_gain_raw(20, 0)) - db_of(px2_gain_raw(1, 0))) / 19);
}

static void the_jack(void)
{
	long p_bot = define_in("src/device/pixel2_levels.h", "HP_ATT_BOTTOM");
	int v;

	ck(px2_gain_raw(0, 1) == 0, "jack: position 0 is the cut, raw 0");
	ck(HP_ATT_TOP == STOCK_ATT_CEIL, "jack: the top is the stock kernel's ceiling (%d); got %d",
	   STOCK_ATT_CEIL, HP_ATT_TOP);
	ck(px2_gain_raw(20, 1) == 237, "jack: top raw 237 (-6.75 dB); got %ld", px2_gain_raw(20, 1));
	ck(HP_ATT_BOTTOM == p_bot, "jack: the Pixel 2's EarPods floor (%ld); got %d", p_bot, HP_ATT_BOTTOM);
	ck(px2_gain_raw(1, 1) == 75, "jack: position 1 raw 75; got %ld", px2_gain_raw(1, 1));
	for (v = 1; v < VOL_MAX; v++)
		ck(px2_gain_raw(v + 1, 1) > px2_gain_raw(v, 1), "jack: position %d louder than %d", v + 1, v);
}

/* No window past the stock kernel's ceiling (ArkOS's "Playback Volume",
 * 0x12 to 0xff on DDAC_VOL, inverted: raw 237 here), and the boost's top
 * test.7's first cell */
static void the_ceiling(void)
{
	int v, hp;
	double lim_db = 20 * log10(EQ_LIM_T / 32768.0);
	double top = reg_db(px2_gain_raw(20, 0)), t7_21 = reg_db(test7_raw(20)) + BOOST_DB_CELL;

	ck(STOCK_ATT_CEIL == 0x12, "ceiling: the stock kernel's minimum register 0x12; got %d", STOCK_ATT_CEIL);
	for (hp = 0; hp <= 1; hp++)
		for (v = 0; v <= VOL_MAX; v++)
			ck(px2_gain_raw(v, hp) <= GAIN_RAW_MAX - STOCK_ATT_CEIL,
			   "ceiling: %s position %d raw %ld, past the stock ceiling %d", hp ? "jack" : "speaker",
			   v, px2_gain_raw(v, hp), GAIN_RAW_MAX - STOCK_ATT_CEIL);
	ck(SPK_ATT_TOP > STOCK_ATT_CEIL, "ceiling: the speaker's top under the stock ceiling");
	/* The boost: four of every handheld's cells, to test.7's "21" */
	ck(R36S_BOOST_VOL_CELLS == 4 && R36S_BOOST_VOL_CELLS < BOOST_VOL_CELLS,
	   "boost: four cells, fewer than every handheld's %d", BOOST_VOL_CELLS);
	ck(BOOST_DB_CELL == 3, "boost: each cell every handheld's 3 dB; got %d", BOOST_DB_CELL);
	ck(fabs(t7_21 - 3.0) < 1e-9, "boost: test.7's 21 was raw 255 and one cell, +3.0 dB; got %+.2f", t7_21);
	ck(fabs(top + R36S_BOOST_VOL_CELLS * BOOST_DB_CELL - t7_21) < 1e-9,
	   "boost: the top (%.2f dB) and every cell (%d dB) are test.7's 21 (%+.2f dB); got %+.2f",
	   top, R36S_BOOST_VOL_CELLS * BOOST_DB_CELL, t7_21, top + R36S_BOOST_VOL_CELLS * BOOST_DB_CELL);
	ck(top + (R36S_BOOST_VOL_CELLS + 1) * BOOST_DB_CELL > t7_21,
	   "boost: a fifth cell would pass test.7's 21");
	/* The limiter: peaks under full scale whatever the gain, so with every
	 * cell open no peak reaches past step 20's, test.7's step 15's */
	ck(lim_db < 0, "boost: the limiter's ceiling under full scale; got %.2f dB", lim_db);
	ck(top + lim_db < reg_db(test7_raw(15)), "boost: the peaks with every cell open (%.2f dB) under "
	   "test.7's step 15 at full scale (%.2f dB)", top + lim_db, reg_db(test7_raw(15)));
}

/* The brightness as test.7 had it, which Tarik's V21 called good: the Pixel
 * 2's rungs, read from src/device/pixel2_levels.h */
static void the_backlight(void)
{
	FILE *f = fopen("src/device/pixel2_levels.h", "r");
	char line[256];
	int got[16], n = 0, i, in = 0;

	while (f && fgets(line, sizeof line, f) && n == 0) {
		if (strstr(line, "bright_ladder[]")) { in = 1; continue; }
		if (in) {
			char *p = line;
			int v, used;

			while (n < 16 && sscanf(p, " %d ,%n", &v, &used) == 1) { got[n++] = v; p += used; }
			if (n < 16 && sscanf(p, " %d", &v) == 1) got[n++] = v;
		}
	}
	if (f) fclose(f);
	ck(n == BRIGHT_MAX + 1, "backlight: the Pixel 2's twelve rungs read; got %d", n);
	for (i = 0; i < n && i <= BRIGHT_MAX; i++)
		ck(bright_ladder[i] == got[i], "backlight: rung %d is the Pixel 2's %d; got %d", i, got[i],
		   bright_ladder[i]);
	ck(BOOST_BRIGHT_CELLS == 3, "boost: the brightness's three cells, every handheld's");
}

static void the_copies(void)
{
	static const char *const names[] = { "SPK_ATT_TOP", "SPK_ATT_BOTTOM", "HP_ATT_TOP", "HP_ATT_BOTTOM",
	                                     "RK_BOOST_VOL_CELLS" };
	const long mine[] = { SPK_ATT_TOP, SPK_ATT_BOTTOM, HP_ATT_TOP, HP_ATT_BOTTOM, R36S_BOOST_VOL_CELLS };
	char text[256];
	size_t i;

	for (i = 0; i < sizeof names / sizeof names[0]; i++)
		ck(define_in("diatom/port/r36s.c", names[i]) == mine[i],
		   "copies: Diatom's R36S port has %s %ld, as the launcher; got %ld",
		   names[i], mine[i], define_in("diatom/port/r36s.c", names[i]));
	ck(define_in("diatom/port/r36s.c", "RK_LEVELS") == 1, "copies: Diatom's R36S port has RK_LEVELS 1");
	define_text("src/device/r36s.c", "RK_LEVELS_H", text, sizeof text);
	ck(!strcmp(text, "\"r36s_levels.h\""), "copies: src/device/r36s.c names r36s_levels.h; got %s", text);
	{
		FILE *f = fopen("src/device/r36s_profile.c", "r");
		char line[256];
		bool found = false;

		while (f && fgets(line, sizeof line, f))
			if (strstr(line, ".boost_vol_cells = R36S_BOOST_VOL_CELLS")) found = true;
		if (f) fclose(f);
		ck(found, "copies: the R36S's profile takes its boost cells from here");
	}
}

int main(void)
{
	the_speaker();
	the_jack();
	the_ceiling();
	the_backlight();
	the_copies();
	if (fails) {
		fprintf(stderr, "check-r36s-levels: %d of %d failed\n", fails, checks);
		return 1;
	}
	printf("check-r36s-levels: %d checks passed (speaker raw %ld-%ld, jack %ld-%ld, %d boost cells)\n",
	       checks, px2_gain_raw(1, 0), px2_gain_raw(20, 0), px2_gain_raw(1, 1), px2_gain_raw(20, 1),
	       R36S_BOOST_VOL_CELLS);
	return 0;
}
