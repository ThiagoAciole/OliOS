/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SPPAD_H
#define ZYPEROS_SPPAD_H

/* The TrimUI Smart Pro's controls (tools/sppad.c): every button and both
 * sticks come from two small controllers, one in each half of the body, on
 * serial ports (the left on /dev/ttyS4, the right on /dev/ttyS3, 19200 baud,
 * 8N1). Each sends 8-byte frames: 0xFF, a byte not read, the buttons (a bit
 * a button), the stick's X and Y (each high byte first), 0xFE. The format and
 * the bits are from Jpe230's Trimui_Inputd (GPL-3.0, as ZyperOS).
 *
 * The part here has no device in it, so tools/sppad-check.c holds it on a
 * computer: frames found in a stream of bytes however the reads cut it, the
 * buttons as the GKD Pixel 2's key codes (as the Brick's brick-pad sends
 * them, so the launcher and Diatom read all three alike), and a stick's raw
 * reading as an axis, its centre learned at rest. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __linux__
#include <linux/input.h>
#else
/* The codes as linux/input-event-codes.h has them, for the check on a
 * computer that has no such header */
#define BTN_SOUTH      0x130
#define BTN_EAST       0x131
#define BTN_NORTH      0x133
#define BTN_WEST       0x134
#define BTN_TL         0x136
#define BTN_TR         0x137
#define BTN_TL2        0x138
#define BTN_TR2        0x139
#define BTN_SELECT     0x13a
#define BTN_START      0x13b
#define BTN_MODE       0x13c
#define BTN_DPAD_UP    0x220
#define BTN_DPAD_DOWN  0x221
#define BTN_DPAD_LEFT  0x222
#define BTN_DPAD_RIGHT 0x223
#endif

#define SP_FRAME_LEN 8
#define SP_HEAD      0xFF
#define SP_TAIL      0xFE

typedef enum { SP_LEFT, SP_RIGHT, SP_HALVES } sp_half;

/* One frame of a half: its buttons and its stick's raw reading */
typedef struct {
	uint8_t  buttons;
	uint16_t x, y;
} sp_frame;

/* A half's stream, read as it comes */
typedef struct {
	uint8_t       buf[SP_FRAME_LEN];
	int           n;         /* bytes of the frame so far */
	unsigned long frames;    /* frames found */
	unsigned long skipped;   /* bytes passed over finding them */
	unsigned long lost;      /* frames found with no room in `out` */
} sp_reader;

void sp_reader_init(sp_reader *r);

/* `n` bytes from a half's port: each whole frame among them, in order, into
 * `out` (at most `max`, the rest counted in r->lost), and their count. A
 * frame cut across two reads is kept until its end comes. Bytes
 * before a frame's head, and a run of 8 that does not end in the tail, are
 * passed over and the next head is looked for in what was held, so the junk
 * before a frame never costs the frame. */
int sp_feed(sp_reader *r, const uint8_t *p, size_t n, sp_frame *out, int max);

/* A button: which half, which bit of its frame, the key it is sent as, and
 * its name as printed */
typedef struct {
	sp_half     half;
	uint8_t     bit;
	int         code;
	const char *name;
} sp_button;

extern const sp_button sp_buttons[];
extern const int sp_n_buttons;

/* The keys that changed between a half's buttons `was` and `now`: each
 * one's code into codes[] and 1 (down) or 0 (up) into values[], at most
 * `max`; their count */
int sp_key_changes(sp_half half, uint8_t was, uint8_t now, int *codes, int *values, int max);

/* A stick's axis: its raw reading to -SP_AXIS_MAX..SP_AXIS_MAX, the
 * controller's direction turned (its axes run the other way), with a dead
 * zone round the centre.
 *
 * The centre is learned at rest: SP_CENTRE_READS readings in a row that
 * spread no more than SP_STILL_SPREAD, their mean. A reading further from
 * the others starts the count again from it, so a stick moving as the
 * handheld starts is no centre (it reads 0 until it rests).
 *
 * How far it goes each way: the stick calibration's gain for that way, where
 * the launcher gave one (src/stickcal.h, src/device/sppad_sticks.c): percent
 * of a reading's distance from the centre, as the calibration measured it,
 * so a push to 98% of the way measured is the end. A way with none is
 * learned as it goes: a third of the centre's own value until the stick has
 * gone further, then the furthest reading seen, so a push to the end is
 * always the end. A third is inside the shorter side of TrimUI's own
 * reader's factory travel (at rest 2150, from 1050 to 2900, in trimui_inputd
 * of firmware 1.1.1, for a stick with no calibration of its own): a first
 * reach further out than the stick goes would leave its end out of reach.
 *
 * While the calibration measures (`measure`), a reading is its distance
 * from the centre as it is, turned, with no dead zone and no gain, up to
 * full scale: what the calibration keeps. */
/* Full scale each way: the stick calibration's (src/stickcal.h,
 * STICKCAL_FULL), so it reads every handheld's sticks alike */
#define SP_AXIS_MAX     1800
#define SP_CENTRE_READS 8      /* readings averaged for the centre */
/* The most the readings of a stick at rest spread. TrimUI's own calibration
 * takes a stick for moved once its readings spread over 200 raw on each
 * axis (MainUI of firmware 1.1.1, left_thread at 0x5167b8: the compares at
 * 0x516e04 and 0x516e14). sppad logs each centre's spread, so the logs say
 * how far inside it a stick at rest stays. */
#define SP_STILL_SPREAD 200
#define SP_DEAD_PCT     10     /* the dead zone, percent of the way to the end */
#define SP_FIRST_REACH(centre) ((centre) / 3)   /* each way, raw, until seen */
#define SP_GAIN_MAX     1000   /* the gains taken: 1 to this, percent */

typedef struct {
	int  sum, reads;          /* the readings at rest so far, while the centre is learned */
	int  rest_lo, rest_hi;    /* and their spread */
	int  moves;               /* readings too far from the others: the count started again */
	int  centre;
	int  still;               /* the spread of the readings the centre came from */
	int  lo, hi;              /* the furthest seen each way, raw */
	bool learned;
	/* Each way's gain from the calibration, percent: [0] the way reported
	 * negative, [1] positive; 0: learned as it goes */
	int  gain[2];
	bool measure;             /* the calibration measures: readings as they are */
} sp_axis;

void sp_axis_init(sp_axis *a);
int sp_axis_value(sp_axis *a, int raw);

/* The gain way `way` (0 the one reported negative, 1 positive) works out to
 * now, percent: its own gain, or, learned as it goes, the one its reach so
 * far comes to, negative; 0 before the centre is learned */
int sp_axis_gain(const sp_axis *a, int way);

/* The launcher talks to sppad on SP_SOCK (src/device/sppad_sticks.c), one
 * connection a command: a line in, a line back, closed. As the launcher's
 * own command socket is (src/ctl.c): the socket is in SP_SOCK_DIR, a folder
 * sppad makes 0700 and owns, root, so no other user can reach it, and is
 * 0600 itself; and a peer of any user but SP_PEER_UID is closed unanswered,
 * its command not taken (tools/sppad_ctl.c). The asker needs no socket file
 * of its own.
 *
 *   state            nothing but the reply
 *   measure          every axis read as it is, for the calibration
 *   gains G0 ... G7  each way's gain, in the calibration's order (x neg,
 *                    x pos, y neg, y pos, rx neg, rx pos, ry neg, ry pos:
 *                    ABS_X, ABS_Y, ABS_RX, ABS_RY as reported): 1 to
 *                    SP_GAIN_MAX that gain, below 0 learned as it goes,
 *                    anything else left as it is; the measure ends
 *
 * The reply to each: "gains G0 ... G7", each way's sp_axis_gain, then
 * " measure" while measuring; "?" to anything else. */
#define SP_SOCK_DIR "/run/sppad"
#define SP_SOCK     SP_SOCK_DIR "/sppad.sock"
#define SP_PEER_UID 0    /* the launcher's user, root, as sppad's */
#define SP_PEER_MS  100  /* the longest a peer's line is waited for */
#define SP_AXES     4    /* x, y (the left stick), rx, ry (the right) */
#define SP_WAYS     (SP_AXES * 2)
#define SP_LINE     128  /* room for the longest command, its newline too */
#define SP_REPLY    96   /* room for the longest reply */

/* One command on axes[] (x, y, rx, ry): the reply into `reply`; false for
 * one not known, its reply "?" */
bool sp_command(sp_axis *const axes[SP_AXES], const char *cmd, char *reply, size_t cap);

/* The command socket at `path` (tools/sppad_ctl.c): its folder made 0700, or
 * taken only when it is a folder of this user's and closed to others; the
 * socket 0600, listening, not blocking. -1, the reason on stderr, when it
 * cannot be made so. */
int sp_listen(const char *path);

/* Every peer waiting on `lfd`: a peer of user `allowed` has its command
 * done on axes[] and answered; any other is closed unanswered, its command
 * not read. A command whose asker is gone before it is done is not done. */
void sp_serve(int lfd, sp_axis *const axes[SP_AXES], unsigned allowed);

/* Whether a half has gone silent: no frame for `quiet_ms` and more */
bool sp_silent(unsigned long last_frame_ms, unsigned long now_ms, unsigned long quiet_ms);

#endif
