/* SPDX-License-Identifier: GPL-3.0-only */
/* The R36S: the GKD Pixel 2's device file (src/device/pixel2.c), whose RK3326,
 * RK817, Panfrost and DRM handover it shares, with what tells the two apart
 * (docs/devices/r36s.md, "The hardware"):
 *
 * - its folder on the card, .userdata/r36s;
 * - its keys and its two sticks, its profile's table (src/device/
 *   r36s_input.h): the A cap BTN_EAST and the B cap BTN_SOUTH (the Pixel 2's
 *   the other way round), FN BTN_MODE, L2 and R2 plain keys (it has no
 *   light that can flash four levels for them), the left stick the d-pad, the right
 *   one its own four, their clicks L3 and R3;
 * - its headphone jack read as on the Pixel 2 (pixel2.c's RK_JACK): the
 *   line active low as the R36S's own device tree has it (plastron's
 *   rk3326-gameconsole-r36s-zyperos.dts); ROCKNIX's active high read
 *   "plugged" with nothing in it on board R36S-V12 (Sylver, 2026-11-26). The
 *   output stays held at HP (plastron's board/r36s etc/default/jackswitch),
 *   which plays the speaker and the headphones both, so the jack moves the
 *   volume's window, the status bar's headphones and Audio Output only;
 * - its charger: the DC port, which its stock device tree watches on a GPIO
 *   of its own (the BSP charger's dc_det_gpio, gpio0 PB3, high with a
 *   charger in) and the RK817's plug-in bit does not follow. plastron's tree
 *   makes that line a gpio-charger, dc-charger, whose online is the cable
 *   (RK_DC_ONLINE): for the status bar's charging, the charging screen and
 *   the power-off onto it (docs/devices/r36s.md, "Charging");
 * - its levels (RK_LEVELS_H, src/device/r36s_levels.h): the volume's windows
 *   for a speaker on the headphone output through an amplifier of its own,
 *   the top where distortion began on Tarik's V21; its profile's four boost
 *   cells come from there too.
 *
 * Its panel scans 640x480 as it is seen, so pixel2.c's turn, which follows
 * the panel's mode, is none here. Nothing in this file was run on an R36S
 * yet: the key codes are the device tree's, not measured (evtest on a real
 * one says; docs/devices/r36s.md, "For a tester"). */
#define RK_ID            "r36s"
#define RK_DC_ONLINE     "/sys/class/power_supply/dc-charger/online"
#define RK_LEVELS_H      "r36s_levels.h"

#include "pixel2.c"

/* ---- the OTG port (src/usbport.h) ----------------------------------------
 *
 * A USB host by default, as ArkOS, dArkOSRE-R36 and ArkOS4Clone have it: a
 * USB Wi-Fi adapter (the R36S has no Wi-Fi of its own) works on a plain
 * USB-C to USB-A adapter with no question and no setting, and it charges from
 * its DC port. USB pads and drives would need USB HID and usb-storage, which
 * its kernel, the Pixel 2's (board/px2/linux.config), leaves out on both.
 * Its board agrees: the OTG port's CC lines say "source" (test.2 fed a Mac
 * that took the sink side) and nothing reads an ID pin. plastron's usbrole
 * holds it a host (board/r36s's etc/default/usbrole, ROLE=host) and makes it
 * a computer's device only while File Transfer over the cable or the Link
 * Cable holds it.
 *
 * While it is held, a computer is what the computer did to the gadget, the
 * controller's state (usbport_udc_peer, src/udcpeer.h): its PHY's otg-port
 * is off in every tree it has and its RK817 reads no power there (test.3,
 * 2026-11-28). Each change is said in the log with the kernel's clock, to
 * read beside its lines (sd/r36s/device.sh).
 *
 * And File Transfer says which cable: a USB-A to USB-C one from the computer,
 * whose A end always gives power and never asks a C port's CC lines (a USB-C
 * to USB-C cable meets the R36S's "source" and the Mac waits as a sink). */
#include "usbport.h"

const usb_port *plat_usb_port(void)
{
	static const usb_port port = { true, usbport_udc_peer, S_XFER_CABLE_A_TO_C };

	return &port;
}
