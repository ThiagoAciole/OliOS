/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4 on the Pixel 2's USB DAC, against the mix plastron's asound.conf
 * gives it (pcm.usbmixed), and its underruns in one line a burst:
 *
 *     make check-usbmix
 *
 * The music through a USB-C DAC crackled on a busy console (rc.3, every
 * dongle the tester had), and rc.1's half second decoded ahead did not help:
 * a dmix gives no program more buffer than its own buffer_size (alsa-lib's
 * src/pcm/pcm_direct.c, "make sure buffer size does not exceed slave buffer
 * size"), and mixes a program's sound into the card no further ahead than
 * that, skipping what came too late (pcm_dmix.c's sync_area, "just skip not
 * catched writes"). The USB mix's 2048 frames held MP4 to 43 ms of the
 * 200 ms it asks for (MP4D_LATENCY_US), and the menu music to 43 of its 120:
 * rc.3's own log says "bgm: usb open at 48000 Hz, 2048 frames".
 *
 * So, with the mix's numbers read from the file:
 *   - MP4 and the menu music get the buffer they ask for;
 *   - a game (Diatom's 1024-frame periods, two of them) and the menu's sounds
 *     (40 ms) get no more than before: a dmix program's latency is its own
 *     buffer, so theirs stays what it was;
 *   - MP4's writer kept off the CPU for 100 ms, five times what Diatom's SDL
 *     device in the same log missed 200 times, loses no sound, where at 2048
 *     frames it lost most of it (a model of dmix's window, in frames, no ALSA);
 * and src/xrunburst.h makes 230 underruns one line that says how many, how
 * long and on which output, a burst on another output a line of its own. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/mp4d/pcm.h"
#include "../src/xrunburst.h"

#define RATE 48000

static int fails;

static void report(int ok, const char *name)
{
	printf("  %s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) fails++;
}

/* `key` inside the block that starts at the line "pcm.<pcm> {": its number,
 * or -1. Blocks nest one level (slave { ... }), which is all the file has. */
static long conf_value(const char *path, const char *pcm, const char *key)
{
	char head[64], line[256];
	int depth = 0;
	bool in = false;
	long v = -1;
	FILE *f = fopen(path, "r");

	if (!f) return -1;
	snprintf(head, sizeof head, "pcm.%s {", pcm);
	while (fgets(line, sizeof line, f)) {
		char *s = line, *k;

		while (*s == ' ' || *s == '\t') s++;
		if (*s == '#') continue;
		if (!in) {
			in = !strncmp(s, head, strlen(head));
			if (in) depth = 1;
			continue;
		}
		if (strchr(s, '{')) depth++;
		if (strchr(s, '}') && --depth == 0) break;
		k = s;
		if (!strncmp(k, key, strlen(key)) && (k[strlen(key)] == ' ' || k[strlen(key)] == '\t'))
			v = strtol(k + strlen(key), NULL, 10);
	}
	fclose(f);
	return v;
}

/* What a program asking for `want` frames of buffer gets from a dmix whose
 * card side is `slave` frames in `period`-frame periods: at least two
 * periods, at most the card's buffer, a whole number of periods */
static long granted(long want, long slave, long period)
{
	long g = (want + period / 2) / period * period;

	if (g < 2 * period) g = 2 * period;
	if (g > slave) g = slave;
	return g;
}

/* Frames played without MP4's sound in two seconds, when its writer misses
 * `stall` ms starting half a second in. The writer wakes with the mix's
 * period, as dmix's timer wakes it, and writes a quarter of its buffer at a
 * time (set_params' four periods) while there is room; dmix mixes what it
 * wrote into the card up to one card buffer past the current period, and
 * what the card has already played by the time it comes is skipped. The
 * decoder is never short: the half second ahead (ahead.h) sees to that. */
static long lost_frames(long slave, long period, long buffer, long stall_ms)
{
	const long chunk = buffer / 4, end = 2 * RATE;
	const long s0 = RATE / 2, s1 = s0 + stall_ms * RATE / 1000;
	long appl = 0, mixed = 0, lost = 0, t;

	for (t = 0; t <= end; t += period) {
		long room;

		if (t > s0 && t < s1) continue;                 /* kept off the CPU */
		if (mixed < t) { lost += t - mixed; mixed = t; }  /* played without it */
		if (appl < t) appl = t;                         /* an underrun: started again */
		while (appl + chunk - t <= buffer) appl += chunk;
		room = t - t % period + slave;
		mixed = appl < room ? appl : room;
	}
	return lost;
}

static void check_mix(const char *conf)
{
	long period = conf_value(conf, "usbmixed", "period_size");
	long slave = conf_value(conf, "usbmixed", "buffer_size");
	long mp4_want = (long)((long long)RATE * MP4D_LATENCY_US / 1000000);
	long mp4, bgm, game, ui, lost, lost_old;
	char name[160];

	printf("check-usbmix: %s: pcm.usbmixed %ld frames in %ld-frame periods\n", conf, slave, period);
	report(period > 0 && slave > 0 && slave % period == 0,
	       "the USB mix has a period and a buffer of whole periods");
	if (period <= 0 || slave <= 0) return;

	mp4  = granted(mp4_want, slave, period);
	bgm  = granted(RATE * 120 / 1000, slave, period);     /* src/bgm_out.c: BGM_LATENCY_US */
	game = granted(2 * 1024, slave, period);              /* diatom/port/pixel2.c: want.samples, two periods */
	ui   = granted(RATE * 40 / 1000, slave, period);      /* src/uisound_out.c: 40 ms */

	snprintf(name, sizeof name, "MP4 gets the %ld frames it asks for (%ld)", mp4_want, mp4);
	report(mp4 >= mp4_want - period / 2, name);
	snprintf(name, sizeof name, "the menu music gets its 120 ms (%ld frames)", bgm);
	report(bgm >= RATE * 120 / 1000 - period / 2, name);
	snprintf(name, sizeof name, "a game keeps its 2048 frames, 43 ms (%ld)", game);
	report(game == 2048, name);
	snprintf(name, sizeof name, "the menu's sounds keep no more than 43 ms (%ld frames)", ui);
	report(ui <= 2048, name);

	lost = lost_frames(slave, period, mp4, 100);
	lost_old = lost_frames(2048, 512, granted(mp4_want, 2048, 512), 100);
	snprintf(name, sizeof name,
	         "MP4's writer 100 ms late loses no sound (%ld frames lost; %ld at 2048 frames)",
	         lost, lost_old);
	report(lost == 0, name);
	snprintf(name, sizeof name, "...and on time loses none either (%ld)",
	         lost_frames(slave, period, mp4, 0));
	report(lost_frames(slave, period, mp4, 0) == 0, name);
}

static void check_bursts(void)
{
	xrun_burst b;
	char line[128];
	long long t;
	int said = 0, i;
	bool got;

	memset(&b, 0, sizeof b);
	printf("check-usbmix: underruns in bursts (src/xrunburst.h)\n");
	for (i = 0, t = 1000; i < 230; i++, t += 20)
		said += xrun_hit(&b, "usb", t, line, sizeof line);
	report(said == 0 && !xrun_due(&b, t - 20 + 999, line, sizeof line),
	       "230 underruns 20 ms apart say nothing while they come, nor 999 ms after");
	got = xrun_due(&b, t - 20 + 1000, line, sizeof line);
	printf("    \"%s\"\n", got ? line : "");
	report(got && !strcmp(line, "230 underruns on usb in 4580 ms (230 since the start)"),
	       "a quiet second after, one line: how many, how long, on which output");
	report(!xrun_due(&b, t + 5000, line, sizeof line), "...and only one");

	t += 10000;
	xrun_hit(&b, "usb", t, line, sizeof line);
	got = xrun_hit(&b, "", t + 10, line, sizeof line);
	report(got && !strcmp(line, "1 underrun on usb in 0 ms (231 since the start)"),
	       "an underrun on another output says the burst on the first one");
	got = xrun_say(&b, line, sizeof line);
	report(got && !strcmp(line, "1 underrun on the default device in 0 ms (232 since the start)"),
	       "a close says the open burst, the default device by that name");
	report(!xrun_say(&b, line, sizeof line), "...and nothing when none is open");
}

int main(int argc, char **argv)
{
	const char *conf = argc > 1 ? argv[1]
	                 : "plastron/buildroot/board/px2/rootfs-overlay/etc/asound.conf";

	check_mix(conf);
	check_bursts();
	if (fails) {
		printf("check-usbmix: %d FAILED\n", fails);
		return 1;
	}
	printf("check-usbmix: all passed\n");
	return 0;
}
