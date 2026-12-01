/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_R36S_LEVELS_H
#define ZYPEROS_R36S_LEVELS_H

/* The R36S's volume and brightness, as numbers: which window of the RK817's
 * control the twenty-one volume positions span on its speaker and on the
 * jack, how many boost cells open past the top, and the backlight's rungs.
 * The control, a USB-C DAC's and the arithmetic are the Pixel 2's
 * (src/device/rk817_levels.h): the same chip and driver. The launcher's
 * src/device/pixel2.c reads this in the R36S's build (src/device/r36s.c's
 * RK_LEVELS_H), its profile takes the cells from here, and Diatom's R36S
 * port holds the same numbers (diatom/port/r36s.c), checked by make
 * check-r36s-levels.
 *
 * No SDL here, and nothing of the launcher's. */

/* THE SPEAKER. The R36S plays it on the codec's headphone output ("Playback
 * Mux" held at HP, plastron's board/r36s etc/default/jackswitch), through
 * an amplifier of its own: ROCKNIX plays it there too, and the stock
 * firmware holds "Playback Path" at SPK_HP. The Pixel 2's speaker window
 * (0-97) was set by ear for the Pixel 2's speaker, on the codec's own class D
 * output (jackswitch's SPK); the R36S's amplifier makes the same raw value
 * louder, and the top of that window, raw 255 (0 dB), is past what its
 * speaker plays clean.
 *
 * Measured on test.7, which had the Pixel 2's speaker window (attenuation 0
 * to 97) and the six 3 dB boost cells:
 *
 * - Tarik, his V21, Mario Kart 64 on the speaker (2026-11-30): "the audio
 *   seemed pretty accurate. i started seeing distortions on level 15. so i
 *   would have regular volume go up to the 15 db level, and boost go up to
 *   what we have in 21". Step 15 was attenuation 24, raw 231: 24 register
 *   steps of 0.375 dB, -9.0 dB (mainline's line says -8.9). "21", the first
 *   cell past step 20, was raw 255 (0 dB) and 3 dB of the boost's software
 *   gain: +3 dB.
 * - moroboshi69, his V21 (2026-11-30): "at 1 bar it is what should be about
 *   33% volume. at 10 bars it is at maximum safe volume". Step 10 was
 *   attenuation 49, raw 206, about -18 dB: 9.4 dB under Tarik's step 15.
 *
 * The top is Tarik's: attenuation 24, raw 231, his step 15, the loudest he
 * heard clean, and on the unit the PR is tested on. Under it is the Pixel 2's
 * speaker span of 97 steps, the same 1.8 dB a press and 34 dB from step 1 to
 * 20 the Pixel 2's players settled on (1.0.6), so each press is as even to
 * the ear as there. Step 1 is raw 139.
 *
 * THE BOOST, past the top (src/boost.h, DESIGN.md 11.6): R36S_BOOST_VOL_CELLS
 * cells of BOOST_DB_CELL dB each, the same cells as every handheld but four
 * of them: 12 dB over the top's -9 dB is +3 dB, test.7's "21", the most
 * Tarik asked for. The limiter stays as it is, every peak under -1 dB of full
 * scale before the codec, so a loud sound's peaks with every cell open are
 * no higher than step 20 gives it: -10 dB at the codec, under step 15's on
 * test.7, where the distortion began. The fourth cell compresses as every
 * handheld's fourth does (src/eqdsp.h's EQ_COMP_TAB).
 *
 * The stock firmware's own ceiling: its kernel's "Playback Volume" (ArkOS's
 * rk817_codec.c, the stock card's asound.state: range 0-237, -95 dB to
 * -6.75 dB) stops the same register 18 steps under its top, attenuation 18
 * here (raw 237). The speaker's top is 6 steps, 2.25 dB, under that.
 *
 * THE JACK. The Pixel 2's EarPods window (11-188, src/device/
 * pixel2_levels.h): the same codec, driver and headphone output. Its top is
 * held at the stock ceiling, attenuation 18 (raw 237, -6.75 dB), where the
 * Pixel 2's goes to 11: the stock firmware never drives this register past
 * it on any output, and the speaker shares the output, so a speaker that
 * plays on with a plug in gets no more than the stock firmware gives it.
 * Step 1 is raw 75, the Pixel 2's 76 to a step.
 *
 * Kept as ATTENUATION from 255 (rk817_levels.h says why). */
#define SPK_ATT_TOP    24     /* attenuation at step 20: test.7's step 15, Tarik's V21 */
#define SPK_ATT_BOTTOM 121    /* and at step 0: the Pixel 2's 97 steps under it */
#define HP_ATT_TOP     18     /* the stock kernel's ceiling */
#define HP_ATT_BOTTOM  188    /* the Pixel 2's EarPods floor */
#define R36S_BOOST_VOL_CELLS 4   /* x 3 dB: test.7's "21" over the top */

/* The stock kernel's ceiling on this register, as attenuation: ArkOS's
 * "Playback Volume" is DDAC_VOLL/R from 0x12 to 0xff, inverted. No window's
 * top goes past it (make check-r36s-levels). */
#define STOCK_ATT_CEIL 18

#include "rk817_levels.h"

/* sysfs, 0-255, 0 dark: the Pixel 2's rungs (src/device/pixel2_levels.h
 * says how they were found), with the display's gamma table taking the two
 * bottom ones, 9 and 13, the rest of the way. test.7 had them, and Tarik's
 * V21 with it (2026-11-30): "brightness looks good". */
static const unsigned char bright_ladder[] __attribute__((unused)) = {
	9, 13, 17, 23, 31, 42, 57, 77, 103, 140, 189, 255
};
#define BRIGHT_MAX ((int)(sizeof bright_ladder / sizeof bright_ladder[0]) - 1)

#endif
