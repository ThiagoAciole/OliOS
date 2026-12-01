/* R36S port: the GKD Pixel 2's (port/pixel2.c), whose RK3326, Panfrost, KMS
 * flip thread, RK817 sound and levels it shares, with the R36S's keys as
 * ROCKNIX's R36S device tree sends them (the A cap BTN_EAST, the B cap
 * BTN_SOUTH, FN BTN_MODE) and its folder on the card. Its panel scans
 * 640x480 as it is seen, so pixel2.c's turn, which follows the panel's mode,
 * is none here. Its keys are the launcher's own table of them (ZyperOS's
 * src/device/r36s_input.h).
 *
 * Its two sticks (RK_STICKS): the joypad reports ABS_X, ABS_Y, ABS_RX and
 * ABS_RY, read as the RetroPad's analog sticks, and L3 and R3 as BTN_THUMBL
 * and BTN_THUMBR.
 *
 * No headphone jack read (RK_JACK 0): its device tree's line read "plugged"
 * whatever was in the jack on board R36S-V12, so the volume keeps the
 * speaker's window, as ZyperOS's launcher does (its src/device/r36s.c).
 *
 * No DDR ceiling (RK_DMC 0): its DMC has one step, 528 MHz, as the R36S's
 * own firmware has it (rk3326-gameconsole-r36s-zyperos.dts), so a ceiling
 * would have nothing to lower it to. */
#define RK_PORT          "r36s"
#include "../../src/device/r36s_input.h"
#define RK_KEYS          R36S_KEYS
#define RK_STICKS        1
#define RK_JACK          0
#define RK_DMC           0

#include "pixel2.c"
