/* SPDX-License-Identifier: GPL-3.0-only */
/* The R36S: the GKD Pixel 2's device file (src/device/pixel2.c), whose RK3326,
 * RK817, Panfrost and DRM handover it shares, with what tells the two apart
 * (docs/devices/r36s.md, "The hardware"):
 *
 * - its folder on the card, .userdata/r36s;
 * - its keys and its two sticks, its profile's table (src/device/
 *   r36s_input.h): the A cap BTN_EAST and the B cap BTN_SOUTH (the Pixel 2's
 *   the other way round), FN BTN_MODE, L2 and R2 plain keys (it has no
 *   battery lights for them to ask for), the left stick the d-pad, the right
 *   one its own four, their clicks L3 and R3;
 * - no headphone jack read (RK_JACK 0): on board R36S-V12 the device tree's
 *   jack line read "plugged" with nothing in it and with headphones
 *   (Sylver, 2026-11-26), so the volume keeps the speaker's window and the
 *   status bar shows no headphones. Neither ROCKNIX's R36S nor ArkOS nor
 *   dArkOSRE reads the line either;
 * - its charging also from the battery's own "Charging" (RK_DC_CHARGING):
 *   its DC port is watched by a GPIO of its own in its stock tree, which
 *   mainline's charger does not read.
 *
 * Its panel scans 640x480 as it is seen, so pixel2.c's turn, which follows
 * the panel's mode, is none here. Nothing in this file was run on an R36S
 * yet: the key codes are the device tree's, not measured (evtest on a real
 * one says; docs/devices/r36s.md, "For a tester"). */
#define RK_ID            "r36s"
#define RK_JACK          0
#define RK_DC_CHARGING   1

#include "pixel2.c"

/* ---- the OTG port (src/usbport.h) ----------------------------------------
 *
 * A USB host by default, as ArkOS, dArkOSRE-R36 and ArkOS4Clone have it: a
 * Wi-Fi adapter (the R36S has no Wi-Fi of its own) works on a plain USB-C
 * to USB-A adapter with no question and no setting (USB pads and drives
 * would need USB HID and usb-storage, which its kernel, the Pixel 2's,
 * leaves out), and it charges from its DC port. Its board agrees: the OTG port's CC lines say
 * "source" (test.2 fed a Mac that took the sink side) and nothing reads an ID
 * pin. plastron's usbrole holds it a host (board/r36s's etc/default/usbrole,
 * ROLE=host) and makes it a computer's device only while File Transfer over
 * the cable or the Link Cable holds it.
 *
 * While it is held, a computer is what the computer did to the gadget, the
 * controller's state (src/udcpeer.h): its PHY's otg-port is off in every tree
 * it has and its RK817 reads no power there (test.3, 2026-11-28). Each change
 * of the state or of the answer is said in the log with why, with the
 * kernel's clock to read beside its lines (sd/r36s/device.sh).
 *
 * And File Transfer says which cable: a USB-A to USB-C one from the computer,
 * whose A end always gives power and never asks a C port's CC lines (a USB-C
 * to USB-C cable meets the R36S's "source" and the Mac waits as a sink). */
#include "udcpeer.h"
#include "usbport.h"

static usb_peer r36s_port_peer(void)
{
	static udc_peer p;
	char path[300], st[64];
	const char *why = NULL, *got = NULL;
	DIR *d = opendir("/sys/class/udc");
	struct dirent *e;
	usb_peer peer;
	int fd;

	while (d && !got && (e = readdir(d))) {
		ssize_t n;

		if (e->d_name[0] == '.') continue;
		snprintf(path, sizeof path, "/sys/class/udc/%s/state", e->d_name);
		if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) continue;
		n = read(fd, st, sizeof st - 1);
		close(fd);
		if (n > 0) { st[n] = '\0'; got = st; }
	}
	if (d) closedir(d);
	peer = udc_peer_step(&p, got, plat_now_ms(), &why);
	if (why) {
		struct timespec ts;

		clock_gettime(CLOCK_MONOTONIC, &ts);
		fprintf(stderr, "usb: [%5ld.%03ld] the gadget controller says \"%.*s\": %s\n",
		        (long)ts.tv_sec, ts.tv_nsec / 1000000L,
		        got ? (int)strcspn(got, "\n") : 10, got ? got : "unreadable", why);
	}
	return peer;
}

const usb_port *plat_usb_port(void)
{
	static const usb_port port = { true, r36s_port_peer, S_XFER_CABLE_A_TO_C };

	return &port;
}
