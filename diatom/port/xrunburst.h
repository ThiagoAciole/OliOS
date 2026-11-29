/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/xrunburst.h, which is where it is changed: MP4 and
 * Diatom count their underruns with the same code. Copy it back here whole;
 * tools/check-copies.py compares. */
#ifndef ZYPEROS_XRUNBURST_H
#define ZYPEROS_XRUNBURST_H

/* Underruns, counted into bursts: one line in the log for a burst, with how
 * many there were, how long it lasted and the output it was on, where alsa-lib
 * says one line for each. MP4 (src/mp4d/pcm.c) and Diatom's Pixel 2 port
 * (diatom/port/xrunburst.h, a copy of this file) count theirs with it.
 *
 * Why: a tester's log (rc.3, 2026-11-28) had 232 lines of alsa-lib's
 * "underrun occurred" from the SDL sound device Diatom keeps open on a USB
 * DAC, and nothing in them said which program, which output or when a run of
 * them began and ended.
 *
 * A burst is over after a second with none. Nothing here reads a clock or
 * prints: the caller passes the time and logs the line, so the whole of it
 * runs in tools/usbmix-check.c with made-up times. */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define XRUN_QUIET_MS 1000   /* a second with no underrun ends a burst */

typedef struct {
	long      n;          /* underruns in the burst still open; 0 when none is */
	long      total;      /* since the start */
	long long first;      /* ms: the open burst's first underrun */
	long long last;       /* ms: its latest */
	char      sink[32];   /* the output it is on */
} xrun_burst;

/* The open burst said into `line` and closed: "N underruns on SINK in T ms
 * (M since the start)". False, and nothing said, when none is open. */
static inline bool xrun_say(xrun_burst *b, char *line, size_t cap)
{
	if (!b->n) return false;
	snprintf(line, cap, "%ld underrun%s on %s in %lld ms (%ld since the start)",
	         b->n, b->n == 1 ? "" : "s", b->sink[0] ? b->sink : "the default device",
	         b->last - b->first, b->total);
	b->n = 0;
	return true;
}

/* An open burst that is over by `now` said into `line`, for a caller that
 * looks now and then: true when there is a line. */
static inline bool xrun_due(xrun_burst *b, long long now, char *line, size_t cap)
{
	if (!b->n || now - b->last < XRUN_QUIET_MS) return false;
	return xrun_say(b, line, cap);
}

/* One underrun at `now` on `sink`. A burst it does not belong to (over by
 * now, or on another output) is said into `line` first: true when there is a
 * line. */
static inline bool xrun_hit(xrun_burst *b, const char *sink, long long now,
                            char *line, size_t cap)
{
	bool said = false;

	if (!sink) sink = "";
	if (b->n && (now - b->last >= XRUN_QUIET_MS || strcmp(sink, b->sink)))
		said = xrun_say(b, line, cap);
	if (!b->n) {
		b->first = now;
		snprintf(b->sink, sizeof b->sink, "%s", sink);
	}
	b->n++;
	b->total++;
	b->last = now;
	return said;
}

#endif
