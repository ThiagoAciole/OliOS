/* SPDX-License-Identifier: GPL-3.0-only */
/* The Smart Pro's controls on a computer (tools/sppad.h): frames found in a
 * stream however the reads cut it and whatever junk comes before them, every
 * press reported, even one that lasts a frame, the buttons as the keys the
 * launcher and Diatom read, a stick's axis with its centre learned at rest
 * only, and the stick calibration's commands: each way's own gain, the
 * readings as they are while it measures, the reach learned as it goes
 * again.
 *
 *   make check-sppad
 */
#include "sppad.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { fails++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

/* A frame as a half sends it */
static void frame_bytes(uint8_t *b, uint8_t buttons, uint16_t x, uint16_t y)
{
	b[0] = SP_HEAD;
	b[1] = 0x00;
	b[2] = buttons;
	b[3] = (uint8_t)(x >> 8);
	b[4] = (uint8_t)x;
	b[5] = (uint8_t)(y >> 8);
	b[6] = (uint8_t)y;
	b[7] = SP_TAIL;
}

static bool is(const sp_frame *f, uint8_t buttons, uint16_t x, uint16_t y)
{
	return f->buttons == buttons && f->x == x && f->y == y;
}

static void frames(void)
{
	sp_reader r;
	sp_frame out[16];
	uint8_t b[64];
	int n, cut;

	printf("sppad-check: frames\n");
	sp_reader_init(&r);
	frame_bytes(b, 0x21, 2000, 2048);
	n = sp_feed(&r, b, 8, out, 16);
	CHECK(n == 1 && is(&out[0], 0x21, 2000, 2048), "a whole frame: its buttons, X and Y (high byte first)");
	CHECK(r.frames == 1 && r.skipped == 0, "one frame, nothing passed over");

	for (cut = 1; cut < SP_FRAME_LEN; cut++) {
		int got;

		sp_reader_init(&r);
		got = sp_feed(&r, b, (size_t)cut, out, 16);
		got += sp_feed(&r, b + cut, (size_t)(SP_FRAME_LEN - cut), out + got, 16 - got);
		CHECK(got == 1 && is(&out[0], 0x21, 2000, 2048), "a frame cut after byte %d: found once, whole", cut);
	}

	/* Junk first, a stray head among it */
	sp_reader_init(&r);
	b[0] = 0x12; b[1] = SP_HEAD; b[2] = 0x40; b[3] = 0x00;
	frame_bytes(b + 4, 0x80, 1, 2);
	n = sp_feed(&r, b, 12, out, 16);
	CHECK(n == 1 && is(&out[0], 0x80, 1, 2), "junk with a stray head before a frame: the frame (%d)", n);
	CHECK(r.skipped == 4, "the 4 bytes of junk passed over (%lu)", r.skipped);

	/* Head bytes inside a frame: every button down, an axis at 0xFF */
	sp_reader_init(&r);
	frame_bytes(b, 0xFF, 0x00FF, 0xFFFF);
	b[7] = SP_TAIL;
	n = sp_feed(&r, b, 8, out, 16);
	CHECK(n == 1 && is(&out[0], 0xFF, 0x00FF, 0xFFFF), "0xFF inside a frame is data");

	/* A frame cut short (its tail lost), then a whole one */
	sp_reader_init(&r);
	frame_bytes(b, 0x01, 10, 20);
	frame_bytes(b + 5, 0x02, 30, 40);
	n = sp_feed(&r, b, 13, out, 16);
	CHECK(n == 1 && is(&out[0], 0x02, 30, 40), "a frame cut short, then a whole one: the whole one (%d)", n);

	/* More frames than room: the room's worth, the rest counted */
	sp_reader_init(&r);
	for (n = 0; n < 4; n++) frame_bytes(b + n * 8, (uint8_t)n, 0, 0);
	n = sp_feed(&r, b, 32, out, 3);
	CHECK(n == 3 && out[2].buttons == 2 && r.lost == 1, "4 frames, room for 3: 3, and 1 lost (%lu)", r.lost);
}

/* 200 frames, junk between some, fed in reads of every size from 1 to 11:
 * every frame found, in order */
static void stream(void)
{
	static uint8_t s[200 * 12];
	sp_reader r;
	sp_frame out[16];
	size_t len = 0, at = 0;
	unsigned seed = 7;
	int i, found = 0, in_order = 1, step = 1;

	printf("sppad-check: a stream\n");
	for (i = 0; i < 200; i++) {
		seed = seed * 1103515245u + 12345u;
		if (seed >> 28 < 4) {   /* junk: a byte or three, heads among them */
			int k = 1 + (int)(seed >> 26 & 3) % 3;

			while (k--) s[len++] = (seed & 1) ? SP_HEAD : (uint8_t)(seed >> 8);
		}
		frame_bytes(s + len, (uint8_t)i, (uint16_t)(i * 7), (uint16_t)(i * 11));
		len += 8;
	}
	sp_reader_init(&r);
	while (at < len) {
		size_t take = (size_t)step < len - at ? (size_t)step : len - at;
		int n = sp_feed(&r, s + at, take, out, 16), k;

		for (k = 0; k < n; k++, found++)
			if (out[k].buttons != (uint8_t)found || out[k].x != (uint16_t)(found * 7)) in_order = 0;
		at += take;
		step = step % 11 + 1;
	}
	CHECK(found == 200 && in_order, "200 frames with junk between, reads of 1 to 11 bytes: all, in order (%d)",
	      found);
}

static int code_of(const char *name)
{
	int i;

	for (i = 0; i < sp_n_buttons; i++)
		if (!strcmp(sp_buttons[i].name, name)) return sp_buttons[i].code;
	return -1;
}

static void buttons(void)
{
	int codes[16], values[16], n, i, j;

	printf("sppad-check: the buttons\n");
	CHECK(sp_n_buttons == 15, "15 buttons: 7 on the left, 8 on the right (%d)", sp_n_buttons);
	for (i = 0; i < sp_n_buttons; i++)
		for (j = i + 1; j < sp_n_buttons; j++) {
			CHECK(sp_buttons[i].code != sp_buttons[j].code, "%s and %s send different keys",
			      sp_buttons[i].name, sp_buttons[j].name);
			CHECK(sp_buttons[i].half != sp_buttons[j].half || sp_buttons[i].bit != sp_buttons[j].bit,
			      "%s and %s are different bits", sp_buttons[i].name, sp_buttons[j].name);
		}
	/* The Pixel 2's codes, as brick-pad sends them: A, B, X, Y by their
	 * labels, the d-pad as keys, L2 and R2 as keys, MENU as BTN_MODE */
	CHECK(code_of("A") == BTN_SOUTH && code_of("B") == BTN_EAST && code_of("X") == BTN_NORTH &&
	      code_of("Y") == BTN_WEST, "A, B, X and Y as SOUTH, EAST, NORTH and WEST");
	CHECK(code_of("Up") == BTN_DPAD_UP && code_of("Down") == BTN_DPAD_DOWN &&
	      code_of("Left") == BTN_DPAD_LEFT && code_of("Right") == BTN_DPAD_RIGHT, "the d-pad as BTN_DPAD_*");
	CHECK(code_of("L1") == BTN_TL && code_of("R1") == BTN_TR && code_of("L2") == BTN_TL2 &&
	      code_of("R2") == BTN_TR2, "the shoulders as TL, TR, TL2 and TR2");
	CHECK(code_of("Select") == BTN_SELECT && code_of("Start") == BTN_START && code_of("Menu") == BTN_MODE,
	      "SELECT, START and MENU");

	n = sp_key_changes(SP_LEFT, 0x00, 0x04, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_DPAD_UP && values[0] == 1, "left 0x04 down: up");
	/* The right half's face bits as a real Smart Pro sends them
	 * (moroboshi69's, 2026-11-30: A and B, X and Y had been swapped) */
	n = sp_key_changes(SP_RIGHT, 0x00, 0x10, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_SOUTH && values[0] == 1, "right 0x10 down: A");
	n = sp_key_changes(SP_RIGHT, 0x10, 0x00, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_SOUTH && values[0] == 0, "and up again");
	n = sp_key_changes(SP_RIGHT, 0x00, 0x20, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_EAST && values[0] == 1, "right 0x20 down: B");
	n = sp_key_changes(SP_RIGHT, 0x00, 0x04, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_NORTH && values[0] == 1, "right 0x04 down: X");
	n = sp_key_changes(SP_RIGHT, 0x00, 0x08, codes, values, 16);
	CHECK(n == 1 && codes[0] == BTN_WEST && values[0] == 1, "right 0x08 down: Y");
	n = sp_key_changes(SP_LEFT, 0x81, 0x22, codes, values, 16);
	CHECK(n == 4, "MENU and L1 up, L2 and down down: four changes (%d)", n);
	/* MENU and L2 in one frame (the lock's chord, pressed together): MENU
	 * down first and up last, so the launcher sees MENU held under L2 */
	n = sp_key_changes(SP_LEFT, 0x00, 0x82, codes, values, 16);
	CHECK(n == 2 && codes[0] == BTN_MODE && values[0] == 1 && codes[1] == BTN_TL2 && values[1] == 1,
	      "MENU and L2 down in one frame: MENU first");
	n = sp_key_changes(SP_LEFT, 0x82, 0x00, codes, values, 16);
	CHECK(n == 2 && codes[0] == BTN_TL2 && values[0] == 0 && codes[1] == BTN_MODE && values[1] == 0,
	      "MENU and L2 up in one frame: MENU last");
	n = sp_key_changes(SP_LEFT, 0x02, 0x80, codes, values, 16);
	CHECK(n == 2 && codes[0] == BTN_TL2 && values[0] == 0 && codes[1] == BTN_MODE && values[1] == 1,
	      "L2 up and MENU down in one frame: L2 up, then MENU");
	n = sp_key_changes(SP_LEFT, 0x00, 0x40, codes, values, 16);
	CHECK(n == 0, "a bit no button is (left 0x40): nothing");
	n = sp_key_changes(SP_LEFT, 0x13, 0x13, codes, values, 16);
	CHECK(n == 0, "nothing changed: nothing");

	/* A press one frame long: down, then up, both said */
	{
		sp_reader r;
		sp_frame out[4];
		uint8_t b[24];
		uint8_t was = 0;
		int down = 0, up = 0, k;

		frame_bytes(b, 0x00, 0, 0);
		frame_bytes(b + 8, 0x20, 0, 0);
		frame_bytes(b + 16, 0x00, 0, 0);
		sp_reader_init(&r);
		n = sp_feed(&r, b, 24, out, 4);
		for (k = 0; k < n; k++) {
			int m = sp_key_changes(SP_RIGHT, was, out[k].buttons, codes, values, 16);

			for (i = 0; i < m; i++)
				if (codes[i] == BTN_EAST) { if (values[i]) down++; else up++; }
			was = out[k].buttons;
		}
		CHECK(down == 1 && up == 1, "B held for one frame in one read: down once and up once");
	}
}

static void axes(void)
{
	sp_axis a;
	int i, v;

	printf("sppad-check: a stick\n");
	sp_axis_init(&a);
	for (i = 0; i < SP_CENTRE_READS - 1; i++)
		CHECK(sp_axis_value(&a, 2040 + i % 3 * 8) == 0, "while the centre is learned: 0");
	sp_axis_value(&a, 2048);
	CHECK(a.learned && a.centre >= 2040 && a.centre <= 2056, "the centre, learned from %d readings (%d)",
	      SP_CENTRE_READS, a.centre);
	CHECK(sp_axis_value(&a, a.centre) == 0, "at the centre: 0");
	v = SP_FIRST_REACH(a.centre) * SP_DEAD_PCT / 100;
	CHECK(sp_axis_value(&a, a.centre + v) == 0 && sp_axis_value(&a, a.centre - v) == 0,
	      "inside the dead zone either way: 0");
	v = sp_axis_value(&a, a.centre - SP_FIRST_REACH(a.centre));
	CHECK(v == SP_AXIS_MAX, "a reading a third of the centre under it: the end, turned to + (%d)", v);
	v = sp_axis_value(&a, a.centre + SP_FIRST_REACH(a.centre));
	CHECK(v == -SP_AXIS_MAX, "and over it: the other end (%d)", v);
	v = sp_axis_value(&a, a.centre - SP_FIRST_REACH(a.centre) / 2);
	CHECK(v > SP_AXIS_MAX / 3 && v < SP_AXIS_MAX * 2 / 3, "half way: about half (%d)", v);
	/* A stick that goes further than first taken: the end moves out to it */
	v = sp_axis_value(&a, 50);
	CHECK(v == SP_AXIS_MAX && a.lo == 50, "further than taken: the end, and the end is there now (%d)", a.lo);
	v = sp_axis_value(&a, a.centre - SP_FIRST_REACH(a.centre));
	CHECK(v < SP_AXIS_MAX, "so where the end was is short of it now (%d)", v);
	CHECK(sp_axis_value(&a, a.centre + 100000) == -SP_AXIS_MAX, "never past the end");

	/* TrimUI's own reader's factory travel when a stick has no calibration
	 * of its own: at rest 2150, from 1050 to 2900 (trimui_inputd, firmware
	 * 1.1.1). A stick like that reaches both ends at its first push, so the
	 * first reach must be inside the shorter side */
	sp_axis_init(&a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(&a, 2150);
	CHECK(sp_axis_value(&a, 2900) == -SP_AXIS_MAX && sp_axis_value(&a, 1050) == SP_AXIS_MAX,
	      "TrimUI's factory travel (1050, 2150, 2900): both ends at the first push");

	/* A half that reads 0 at rest (a broken stick): no division by nothing */
	sp_axis_init(&a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(&a, 0);
	CHECK(sp_axis_gain(&a, 0) == 0 && sp_axis_gain(&a, 1) == 0, "a centre of 0: a gain worked out to");
	CHECK(sp_axis_value(&a, 0) == 0 && sp_axis_value(&a, 5) <= 0, "a centre of 0: 0 at rest, and no crash");
}

/* The centre from readings at rest only (SP_STILL_SPREAD, TrimUI's own line
 * between a stick at rest and one moved) */
static void rest(void)
{
	sp_axis a;
	int i;

	printf("sppad-check: a stick's centre, at rest only\n");
	/* Moving as the handheld starts (a thumb on it): 100 raw a reading, so
	 * no 8 in a row stay within 200; no centre, every reading 0 */
	sp_axis_init(&a);
	for (i = 0; i < 40; i++) CHECK(sp_axis_value(&a, 1300 + i * 100) == 0, "moving: %d read as a push", i);
	CHECK(!a.learned, "a moving stick's readings taken for its centre");
	CHECK(a.moves >= 40 / 3, "the count started again only %d times", a.moves);
	/* Let go: at rest from here, its readings within a few of 2040 */
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(&a, 2036 + i % 3 * 4);
	CHECK(a.learned && a.centre >= 2036 && a.centre <= 2044 && a.still == 8,
	      "let go, the centre is where it rests (%d, within %d)", a.centre, a.still);

	/* A spread of SP_STILL_SPREAD is still at rest; one more is moved */
	sp_axis_init(&a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(&a, i % 2 ? 2000 + SP_STILL_SPREAD : 2000);
	CHECK(a.learned && a.moves == 0 && a.still == SP_STILL_SPREAD, "a spread of %d not taken as rest",
	      SP_STILL_SPREAD);
	sp_axis_init(&a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(&a, i % 2 ? 2001 + SP_STILL_SPREAD : 2000);
	CHECK(!a.learned && a.moves == SP_CENTRE_READS - 1, "a spread of %d taken as rest (%d moves)",
	      SP_STILL_SPREAD + 1, a.moves);

	/* Pushed once in the middle of the count: the count starts again from
	 * the push, then again from the let go, so the centre is the rest's */
	sp_axis_init(&a);
	for (i = 0; i < 5; i++) sp_axis_value(&a, 2000);
	sp_axis_value(&a, 1000);
	for (i = 0; i < SP_CENTRE_READS - 1; i++) sp_axis_value(&a, 2000);
	CHECK(!a.learned, "a push in the count kept in it");
	sp_axis_value(&a, 2000);
	CHECK(a.learned && a.centre == 2000 && a.moves == 2, "after a push, the centre %d (%d moves), not 2000",
	      a.centre, a.moves);
}

/* A stick the calibration measured: at rest 2000, 700 raw down (reported +,
 * the controller's axes run the other way) and 500 up (reported -), as a
 * stick with one short side would be */
static void rested(sp_axis *a)
{
	int i;

	sp_axis_init(a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(a, 2000);
}

/* The gain src/stickcal.c keeps for a reach (stickcal_gain): full scale at
 * 98% of it */
static int kept_gain(int reach)
{
	return (100 * SP_AXIS_MAX * 100 + reach * 98 / 2) / (reach * 98);
}

static void gains(void)
{
	sp_axis a, b, c, d;
	sp_axis *const four[SP_AXES] = { &a, &b, &c, &d };
	char reply[SP_REPLY], cmd[128];
	int v, i, g_pos = kept_gain(700), g_neg = kept_gain(500);

	printf("sppad-check: the calibration's gains and its measure\n");
	rested(&a);
	a.gain[1] = g_pos;
	a.gain[0] = g_neg;
	/* Each way to its own end: 99% of each way measured is the end, 90% is
	 * short of it, and the long way's gain is not the short one's */
	CHECK(sp_axis_value(&a, 2000 - 693) == SP_AXIS_MAX, "99%% of the long way (down, +) not the end");
	CHECK(sp_axis_value(&a, 2000 + 495) == -SP_AXIS_MAX, "99%% of the short way (up, -) not the end");
	v = sp_axis_value(&a, 2000 - 630);
	CHECK(v > SP_AXIS_MAX * 85 / 100 && v < SP_AXIS_MAX, "90%% of the long way: %d, not under the end", v);
	v = sp_axis_value(&a, 2000 + 450);
	CHECK(v < -SP_AXIS_MAX * 85 / 100 && v > -SP_AXIS_MAX, "90%% of the short way: %d, not under the end", v);
	CHECK(sp_axis_value(&a, 2000 - 60) == 0 && sp_axis_value(&a, 2000 + 40) == 0,
	      "the dead zone at 10%% of each way with gains");
	/* Learning goes on under the gains: put back to learning, the furthest
	 * seen meanwhile is the end */
	a.gain[0] = a.gain[1] = 0;
	CHECK(sp_axis_value(&a, 2000 - 693) == SP_AXIS_MAX && a.lo == 2000 - 693,
	      "learning again, the furthest seen under the gains not kept (%d)", a.lo);

	/* The measure: the distance from the centre as it is, turned, no dead
	 * zone, up to full scale */
	rested(&a);
	a.measure = true;
	CHECK(sp_axis_value(&a, 2000) == 0 && sp_axis_value(&a, 2000 - 5) == 5 && sp_axis_value(&a, 2000 + 5) == -5,
	      "measuring, 5 either side read as other than 5");
	CHECK(sp_axis_value(&a, 2000 - 700) == 700 && sp_axis_value(&a, 2000 + 500) == -500,
	      "measuring, the ends read as other than their distance");
	CHECK(sp_axis_value(&a, 4095) == -SP_AXIS_MAX && sp_axis_value(&a, 0) == SP_AXIS_MAX,
	      "measuring, a reading past full scale not held at it");

	/* The commands, on the four axes in the calibration's order */
	for (i = 0; i < SP_AXES; i++) rested(four[i]);
	CHECK(sp_command(four, "state", reply, sizeof reply), "state not known");
	{
		/* Learning, each way says the gain its first reach works out to,
		 * negative: 1800 over 666 is 270% */
		int want = -(SP_AXIS_MAX * 100 + SP_FIRST_REACH(2000) / 2) / SP_FIRST_REACH(2000);

		snprintf(cmd, sizeof cmd, "gains %d %d %d %d %d %d %d %d", want, want, want, want, want, want, want, want);
		CHECK(!strcmp(reply, cmd), "learning, state says \"%s\", not \"%s\"", reply, cmd);
	}
	CHECK(sp_command(four, "measure", reply, sizeof reply) && strstr(reply, " measure") && a.measure && d.measure,
	      "measure not on every axis: \"%s\"", reply);
	snprintf(cmd, sizeof cmd, "gains %d %d 150 160 170 180 190 200", g_neg, g_pos);
	CHECK(sp_command(four, cmd, reply, sizeof reply), "gains not known");
	CHECK(!a.measure && !d.measure && !strstr(reply, "measure"), "gains left the measure on: \"%s\"", reply);
	CHECK(!strcmp(reply, cmd), "gains given, state says \"%s\", not \"%s\"", reply, cmd);
	CHECK(a.gain[0] == g_neg && a.gain[1] == g_pos && b.gain[0] == 150 && c.gain[1] == 180 && d.gain[1] == 200,
	      "the gains not on their ways: x %d/%d, y %d, rx %d, ry %d", a.gain[0], a.gain[1], b.gain[0], c.gain[1],
	      d.gain[1]);
	/* 0 and past 1000 leave a way as it is; below 0 learns it again */
	CHECK(sp_command(four, "gains 0 1001 -1 -270 0 0 0 0", reply, sizeof reply), "gains not known");
	CHECK(a.gain[0] == g_neg && a.gain[1] == g_pos && b.gain[0] == 0 && b.gain[1] == 0 && c.gain[0] == 170,
	      "0, 1001 and -1 not as they say: x %d/%d, y %d/%d, rx %d", a.gain[0], a.gain[1], b.gain[0], b.gain[1],
	      c.gain[0]);
	/* A command not known, or gains not eight: "?", nothing changed */
	CHECK(!sp_command(four, "gains 1 2 3", reply, sizeof reply) && !strcmp(reply, "?") && a.gain[0] == g_neg,
	      "three gains taken");
	CHECK(!sp_command(four, "gains 1 2 3 4 5 6 7 8 9", reply, sizeof reply) && a.gain[0] == g_neg,
	      "nine gains taken");
	CHECK(!sp_command(four, "reset", reply, sizeof reply) && !strcmp(reply, "?"), "an unknown command answered");
	CHECK(sp_command(four, "state\n", reply, sizeof reply), "a command's line end not taken");
}

static void silent(void)
{
	printf("sppad-check: a silent half\n");
	CHECK(!sp_silent(1000, 2999, 2000), "1999 ms since its last frame, 2000 allowed: not silent");
	CHECK(sp_silent(1000, 3000, 2000), "2000 ms: silent");
	CHECK(!sp_silent(5000, 4000, 2000), "a clock that went back: not silent");
}

int main(void)
{
	frames();
	stream();
	buttons();
	axes();
	rest();
	gains();
	silent();
	printf("sppad-check: %d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
