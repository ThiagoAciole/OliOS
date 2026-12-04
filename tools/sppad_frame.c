/* SPDX-License-Identifier: GPL-3.0-only */
/* The Smart Pro's controls with no device in them (tools/sppad.h): frames,
 * buttons as keys, sticks as axes. tools/sppad.c reads the ports with them,
 * tools/sppad-check.c holds them on a computer. */
#include <stdbool.h>
#include "sppad.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sp_reader_init(sp_reader *r)
{
	memset(r, 0, sizeof *r);
}

/* What was held is no frame: its head goes, and what follows is kept from
 * the next head in it, if there is one */
static void resync(sp_reader *r)
{
	int i;

	for (i = 1; i < r->n && r->buf[i] != SP_HEAD; i++) ;
	r->skipped += (unsigned long)i;
	memmove(r->buf, r->buf + i, (size_t)(r->n - i));
	r->n -= i;
}

int sp_feed(sp_reader *r, const uint8_t *p, size_t n, sp_frame *out, int max)
{
	int got = 0;
	size_t i;

	for (i = 0; i < n; i++) {
		if (r->n == 0 && p[i] != SP_HEAD) {
			r->skipped++;
			continue;
		}
		r->buf[r->n++] = p[i];
		if (r->n < SP_FRAME_LEN) continue;
		if (r->buf[SP_FRAME_LEN - 1] != SP_TAIL) {
			resync(r);
			continue;
		}
		r->frames++;
		if (got < max) {
			out[got].buttons = r->buf[2];
			out[got].x = (uint16_t)(r->buf[3] << 8 | r->buf[4]);
			out[got].y = (uint16_t)(r->buf[5] << 8 | r->buf[6]);
			got++;
		} else {
			r->lost++;
		}
		r->n = 0;
	}
	return got;
}

/* The bits as Trimui_Inputd reads them, the right half's face buttons as a
 * real Smart Pro sends them (moroboshi69's, 2026-11-30: read the other way
 * round, A and B and X and Y came out swapped); the keys the GKD Pixel 2's
 * pad sends, as the Brick's brick-pad does (plastron's patch 0039) */
const sp_button sp_buttons[] = {
	{ SP_LEFT,  0x01, BTN_TL,         "L1" },
	{ SP_LEFT,  0x02, BTN_TL2,        "L2" },
	{ SP_LEFT,  0x04, BTN_DPAD_UP,    "Up" },
	{ SP_LEFT,  0x08, BTN_DPAD_LEFT,  "Left" },
	{ SP_LEFT,  0x10, BTN_DPAD_RIGHT, "Right" },
	{ SP_LEFT,  0x20, BTN_DPAD_DOWN,  "Down" },
	{ SP_LEFT,  0x80, BTN_MODE,       "Menu" },
	{ SP_RIGHT, 0x01, BTN_TR,         "R1" },
	{ SP_RIGHT, 0x02, BTN_TR2,        "R2" },
	{ SP_RIGHT, 0x04, BTN_NORTH,      "X" },
	{ SP_RIGHT, 0x08, BTN_WEST,       "Y" },
	{ SP_RIGHT, 0x10, BTN_SOUTH,      "A" },
	{ SP_RIGHT, 0x20, BTN_EAST,       "B" },
	{ SP_RIGHT, 0x40, BTN_SELECT,     "Select" },
	{ SP_RIGHT, 0x80, BTN_START,      "Start" },
};
const int sp_n_buttons = (int)(sizeof sp_buttons / sizeof sp_buttons[0]);

/* One frame carries every key of a half at once, so a chord pressed together
 * (MENU+L2, the lock) arrives in one frame. Said in the table's order, L2
 * came before MENU, and the launcher saw a lone L2 and then MENU. So, in one
 * frame: the other keys' releases, MENU going down, the other keys' presses,
 * MENU coming up. MENU is held under whatever goes down with it, and still
 * held under whatever comes up with it. */
int sp_key_changes(sp_half half, uint8_t was, uint8_t now, int *codes, int *values, int max)
{
	uint8_t changed = was ^ now;
	int pass, i, n = 0;

	for (pass = 0; pass < 4; pass++)
		for (i = 0; i < sp_n_buttons && n < max; i++) {
			const sp_button *b = &sp_buttons[i];
			int down = (now & b->bit) ? 1 : 0;
			bool menu = b->code == BTN_MODE;

			if (b->half != half || !(changed & b->bit)) continue;
			if (pass == 0 && (menu || down)) continue;    /* the others' releases */
			if (pass == 1 && (!menu || !down)) continue;  /* MENU down */
			if (pass == 2 && (menu || !down)) continue;   /* the others' presses */
			if (pass == 3 && (!menu || down)) continue;   /* MENU up */
			codes[n] = b->code;
			values[n] = down;
			n++;
		}
	return n;
}

void sp_axis_init(sp_axis *a)
{
	memset(a, 0, sizeof *a);
}

/* A reading while the centre is learned: true once it is */
static bool learn_centre(sp_axis *a, int raw)
{
	const int lo = raw < a->rest_lo ? raw : a->rest_lo, hi = raw > a->rest_hi ? raw : a->rest_hi;

	if (a->reads && hi - lo > SP_STILL_SPREAD) {
		/* Moved: the count starts again from this reading */
		a->moves++;
		a->reads = 0;
	}
	if (!a->reads) {
		a->sum = 0;
		a->rest_lo = a->rest_hi = raw;
	} else {
		a->rest_lo = lo;
		a->rest_hi = hi;
	}
	a->sum += raw;
	if (++a->reads < SP_CENTRE_READS) return false;
	a->centre = a->sum / a->reads;
	a->still = a->rest_hi - a->rest_lo;
	a->lo = a->centre - SP_FIRST_REACH(a->centre);
	a->hi = a->centre + SP_FIRST_REACH(a->centre);
	a->learned = true;
	return true;
}

int sp_axis_value(sp_axis *a, int raw)
{
	int r, g, v;
	long full;
	const long dead = (long)SP_AXIS_MAX * SP_DEAD_PCT / 100;

	if (!a->learned && !learn_centre(a, raw)) return 0;
	if (raw < a->lo) a->lo = raw;
	if (raw > a->hi) a->hi = raw;
	/* As reported: the controller's axes run the other way */
	r = a->centre - raw;
	if (a->measure) return r > SP_AXIS_MAX ? SP_AXIS_MAX : r < -SP_AXIS_MAX ? -SP_AXIS_MAX : r;
	if ((g = a->gain[r < 0 ? 0 : 1]) > 0) {
		full = (long)(r < 0 ? -r : r) * g / 100;
	} else {
		/* Learned as it goes: the furthest seen that way is the end */
		const int span = r < 0 ? a->hi - a->centre : a->centre - a->lo;

		if (span < 1) return 0;
		full = (long)(r < 0 ? -r : r) * SP_AXIS_MAX / span;
	}
	/* The dead zone taken off the start, the rest stretched to the end */
	if (full <= dead) return 0;
	full = (full - dead) * SP_AXIS_MAX / (SP_AXIS_MAX - dead);
	v = full > SP_AXIS_MAX ? SP_AXIS_MAX : (int)full;
	return r < 0 ? -v : v;
}

int sp_axis_gain(const sp_axis *a, int way)
{
	int span;

	if (!a->learned) return 0;
	if (a->gain[way ? 1 : 0] > 0) return a->gain[way ? 1 : 0];
	span = way ? a->centre - a->lo : a->hi - a->centre;
	if (span < 1) return 0;
	return -(int)(((long)SP_AXIS_MAX * 100 + span / 2) / span);
}

bool sp_command(sp_axis *const axes[SP_AXES], const char *cmd, char *reply, size_t cap)
{
	size_t k = 0;
	int i;
	bool known = true;

	if (!strncmp(cmd, "gains ", 6)) {
		long g[SP_WAYS];
		const char *p = cmd + 6;

		for (i = 0; i < SP_WAYS; i++) {
			char *end;

			g[i] = strtol(p, &end, 10);
			if (end == p) break;
			p = end;
		}
		while (*p == ' ' || *p == '\n') p++;
		if (i < SP_WAYS || *p) {
			known = false;
		} else {
			for (i = 0; i < SP_WAYS; i++) {
				int *way = &axes[i / 2]->gain[i % 2];

				if (g[i] >= 1 && g[i] <= SP_GAIN_MAX) *way = (int)g[i];
				else if (g[i] < 0) *way = 0;
			}
			for (i = 0; i < SP_AXES; i++) axes[i]->measure = false;
		}
	} else if (!strcmp(cmd, "measure") || !strcmp(cmd, "measure\n")) {
		for (i = 0; i < SP_AXES; i++) axes[i]->measure = true;
	} else if (strcmp(cmd, "state") && strcmp(cmd, "state\n")) {
		known = false;
	}
	if (!known) {
		snprintf(reply, cap, "?");
		return false;
	}
	k = (size_t)snprintf(reply, cap, "gains");
	for (i = 0; i < SP_WAYS && k < cap; i++)
		k += (size_t)snprintf(reply + k, cap - k, " %d", sp_axis_gain(axes[i / 2], i % 2));
	if (axes[0]->measure && k < cap) snprintf(reply + k, cap - k, " measure");
	return true;
}

bool sp_silent(unsigned long last_frame_ms, unsigned long now_ms, unsigned long quiet_ms)
{
	return now_ms >= last_frame_ms && now_ms - last_frame_ms >= quiet_ms;
}
