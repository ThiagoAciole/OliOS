/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>

#include "stickcal.h"

/* The sticks of a joypad driver with a gain for each direction in sysfs
 * (src/device/rocknix_sticks.c): rocknix-singleadc-joypad with plastron's
 * kernel patch 8-px2-joypad-stick-tuning, the R36S's. Its reader for the
 * stick calibration (src/stickcal.h) is plat_stick_gains; the folder's
 * functions are here too, for tools/stickcal-check.c, which holds them
 * against a folder standing for the driver's. */

/* The gain the driver takes when its device tree names none for a
 * direction (5-rocknix-joypad.patch, ADC_TUNING_DEFAULT) */
#define ROCKNIX_TREE_DEFAULT 180

/* The folder holding the driver's files ("" when no joypad has them: no
 * sticks), found once; or the one rocknix_sticks_at gave */
const char *rocknix_sticks_dir(void);

/* The folder the reader works on from now: `dir`, or, NULL, the driver's
 * own again (a check's stand-in folder) */
void rocknix_sticks_at(const char *dir);

/* Every direction at gain 100 in dir's files, for the calibration to
 * measure; how many written */
int rocknix_sticks_measure(const char *dir);

/* The eight gains in dir's files now, into g; true when all eight were
 * read */
bool rocknix_sticks_read(const char *dir, int g[STICKCAL_DIRS]);

/* g written into dir's files, each of 1..1000 (others left as they are);
 * how many */
int rocknix_sticks_write(const char *dir, const int g[STICKCAL_DIRS]);

/* The gains the device tree gives, by reported direction, into g: the
 * joypad's of_node (dir/of_node, the driver's own link), its
 * abs_{x,y,rx,ry}-{p,n}-tuning each a big-endian u32, one it lacks the
 * driver's ROCKNIX_TREE_DEFAULT. The driver reports an axis negated where
 * its invert-abs{x,y,rx,ry} is there, after the gain, so a reported
 * direction's gain is the tree's of the same side (n for negative) unless
 * that axis is inverted, then the other side's. False when dir has no
 * of_node. */
bool rocknix_sticks_tree(const char *dir, int g[STICKCAL_DIRS]);

/* The device tree's gains written into dir's files: the driver's own, as
 * before any calibration; how many */
int rocknix_sticks_own(const char *dir);
