/* SPDX-License-Identifier: GPL-3.0-only */
/* The R36S's sticks for the stick calibration (src/stickcal.h): its joypad
 * driver, rocknix-singleadc-joypad, scales each direction by a gain of its
 * own (plastron's kernel patch 8-px2-joypad-stick-tuning, the files
 * abs_{x,y,rx,ry}_{neg,pos}_tuning, percent, 1 to 1000), before its clamp at
 * full scale and its invert, so every program reading the pad gets what the
 * driver gives. A device with this file in its build (src/device/build.h,
 * `sticks`) has these sticks; the folder is found as the driver makes it,
 * so a handheld on the same kernel without sticks (the Pixel 2) has none.
 * The declarations: src/device/rocknix_sticks.h. */
#include "rocknix_sticks.h"

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *given;   /* rocknix_sticks_at's folder, NULL for the driver's */

static const char *found(void)
{
	static char dir[256];
	static bool looked;
	glob_t g;

	if (looked) return dir;
	looked = true;
	if (glob("/sys/bus/platform/drivers/rocknix-singleadc-joypad/*/abs_x_neg_tuning", 0, NULL, &g) == 0) {
		char *slash;

		snprintf(dir, sizeof dir, "%s", g.gl_pathv[0]);
		if ((slash = strrchr(dir, '/'))) *slash = '\0';
		globfree(&g);
	}
	return dir;
}

const char *rocknix_sticks_dir(void)
{
	return given ? given : found();
}

void rocknix_sticks_at(const char *dir)
{
	given = dir;
}

/* One direction's file: true when the driver took it */
static bool put(const char *dir, int i, int gain)
{
	char path[320], text[16];
	int fd, n;
	bool ok;

	snprintf(path, sizeof path, "%s/%s_tuning", dir, stickcal_name(i));
	n = snprintf(text, sizeof text, "%d\n", gain);
	if ((fd = open(path, O_WRONLY | O_CLOEXEC)) < 0) {
		fprintf(stderr, "stickcal: %s: %s\n", path, strerror(errno));
		return false;
	}
	ok = write(fd, text, (size_t)n) == n;
	if (!ok) fprintf(stderr, "stickcal: %s %d: %s\n", path, gain, strerror(errno));
	close(fd);
	return ok;
}

int rocknix_sticks_measure(const char *dir)
{
	int i, n = 0;

	if (!*dir) return 0;
	for (i = 0; i < STICKCAL_DIRS; i++) n += put(dir, i, 100);
	return n;
}

bool rocknix_sticks_read(const char *dir, int g[STICKCAL_DIRS])
{
	int i, n = 0;

	for (i = 0; i < STICKCAL_DIRS; i++) {
		char path[320], text[16];
		int fd;
		ssize_t k;

		g[i] = 0;
		if (!*dir) continue;
		snprintf(path, sizeof path, "%s/%s_tuning", dir, stickcal_name(i));
		if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) continue;
		k = read(fd, text, sizeof text - 1);
		close(fd);
		if (k <= 0) continue;
		text[k] = '\0';
		g[i] = atoi(text);
		if (g[i] > 0) n++;
	}
	return n == STICKCAL_DIRS;
}

int rocknix_sticks_write(const char *dir, const int g[STICKCAL_DIRS])
{
	int i, n = 0;

	if (!*dir) return 0;
	for (i = 0; i < STICKCAL_DIRS; i++)
		if (g[i] >= 1 && g[i] <= STICKCAL_GAIN_MAX) n += put(dir, i, g[i]);
	return n;
}

/* A device tree property of one big-endian u32, or `fallback` where the
 * node has none */
static int tree_u32(const char *node, const char *prop, int fallback)
{
	char path[384];
	unsigned char b[4];
	int fd;
	ssize_t k;

	snprintf(path, sizeof path, "%s/%s", node, prop);
	if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return fallback;
	k = read(fd, b, sizeof b);
	close(fd);
	if (k != (ssize_t)sizeof b) return fallback;
	return (int)((unsigned)b[0] << 24 | (unsigned)b[1] << 16 | (unsigned)b[2] << 8 | b[3]);
}

bool rocknix_sticks_tree(const char *dir, int g[STICKCAL_DIRS])
{
	/* The driver's names: abs_x-p-tuning, invert-absx (probe and
	 * joypad_dt_parse in 5-rocknix-joypad.patch) */
	static const char *const axis[4] = { "x", "y", "rx", "ry" };
	char node[320];
	int a;

	snprintf(node, sizeof node, "%s/of_node", dir);
	if (!*dir || access(node, R_OK) != 0) return false;
	for (a = 0; a < 4; a++) {
		char prop[32], path[384];
		int p, n;
		bool inv;

		snprintf(prop, sizeof prop, "abs_%s-p-tuning", axis[a]);
		p = tree_u32(node, prop, ROCKNIX_TREE_DEFAULT);
		snprintf(prop, sizeof prop, "abs_%s-n-tuning", axis[a]);
		n = tree_u32(node, prop, ROCKNIX_TREE_DEFAULT);
		/* A flag with no value: there or not */
		snprintf(path, sizeof path, "%s/invert-abs%s", node, axis[a]);
		inv = access(path, F_OK) == 0;
		/* The invert comes after the gain: an inverted axis reports its
		 * ADC's positive side as negative */
		g[a * 2]     = inv ? p : n;
		g[a * 2 + 1] = inv ? n : p;
	}
	return true;
}

int rocknix_sticks_own(const char *dir)
{
	int g[STICKCAL_DIRS];

	if (!*dir) return 0;
	if (!rocknix_sticks_tree(dir, g)) {
		fprintf(stderr, "stickcal: %s has no of_node, so the device tree's gains are not known; left as they are\n",
		        dir);
		return 0;
	}
	fprintf(stderr, "stickcal: reset, the device tree's gains %d %d %d %d %d %d %d %d\n",
	        g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
	return rocknix_sticks_write(dir, g);
}

/* ---- the reader -------------------------------------------------------- */

static bool here(void)                            { return *rocknix_sticks_dir() != '\0'; }
static int  measure(void)                         { return rocknix_sticks_measure(rocknix_sticks_dir()); }
static bool read_gains(int g[STICKCAL_DIRS])      { return rocknix_sticks_read(rocknix_sticks_dir(), g); }
static int  write_gains(const int g[STICKCAL_DIRS]) { return rocknix_sticks_write(rocknix_sticks_dir(), g); }
static int  own(void)                             { return rocknix_sticks_own(rocknix_sticks_dir()); }

static const stickcal_gains reader = {
	.here = here, .measure = measure, .read = read_gains, .write = write_gains, .own = own,
};

const stickcal_gains *plat_stick_gains(void)
{
	return &reader;
}
