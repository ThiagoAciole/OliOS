/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB port's policy: what the port is when nothing holds it, how its far
 * end is told apart while something does, and a word about the cable. Each
 * device's platform file may give its own (plat_usb_port); the default, in
 * usbport.c, is a port that is a USB device first, whose PHY tells a computer
 * by itself, and that gets the computer question at a plug: usblink.h's.
 *
 * A port that is a host by default (host_default) powers what is plugged
 * into it from the start, a USB Wi-Fi adapter or a DAC, with no question and
 * no setting, and becomes a computer's USB device only while a screen holds
 * it for one (usbport_hold): File Transfer over the cable, and the Link
 * Cable's ends, through usblink_for_transfer and usblink_after_transfer.
 * plastron's usbrole switches the role: with ROLE=host in its defaults it
 * yields to the launcher's request in /run/usbrole/device while the
 * launcher that wrote it lives, and the controller's driver turns the port's
 * 5 V off before its device role (dwc2's conn_id_status_change: its
 * vbus-supply let go, then the device mode). The launcher asks for the link
 * once the role reads "device". At the close the link is let go first and
 * then the hold, and usbrole makes the port a host again, its 5 V on, once
 * the gadget controller says no computer's session is left (the link
 * unbound says "not attached"). A launcher that is gone (a crash) holds
 * nothing; the next one's start (usblink_port_start) drops what the last one
 * left, the hold and the link, so a restart comes back to host. Such a port
 * is never asked about at a plug: while nothing holds it, usbport_peer says
 * it cannot tell.
 *
 * To give a device such a port: ROLE=host in its board's
 * rootfs-overlay/etc/default/usbrole, and a plat_usb_port in its platform
 * file with host_default, a peer for the held port (usbport_udc_peer for one
 * whose PHY cannot tell a computer) and, if it wants one, a line about the
 * cable (see src/device/r36s.c). No shared file changes. */
#ifndef USBPORT_H
#define USBPORT_H

#include <stdbool.h>

#include "i18n_ids.h"
#include "usbpeer.h"

typedef struct {
	/* A USB host unless a screen holds it for a computer (above) */
	bool     host_default;
	/* The far end while it is held, in place of the platform's own reading
	 * (plat_usb_peer); NULL: the platform's own */
	usb_peer (*peer)(void);
	/* A line on File Transfer's way in over the cable about which cable to
	 * use, 0 for none */
	str_id   cable_hint;
} usb_port;

/* The device's port. The default (usbport.c) is the Pixel 2's: a device
 * first, no peer of its own, no cable line. */
const usb_port *plat_usb_port(void);

/* How long usbport_hold(true) waits for usbrole to make the port a device
 * before the link is asked for anyway (its pull-up waits for the device role
 * in the controller's driver, so nothing reaches the cable before it) */
#define USBPORT_ROLE_WAIT_MS 1500u

/* Hold the port for a computer (on) or let it go (off). Nothing on a port
 * that is not a host by default. On one that is, the request for usbrole
 * written whole (beside it, then renamed) with this process's id, and the
 * role switch waited on until it reads "device" (USBPORT_ROLE_WAIT_MS at
 * most); or the request removed. Said in the log at each change. */
void usbport_hold(bool on);
/* Whether the port is held now */
bool usbport_held(void);
/* At the launcher's start: a hold a launcher before this one left (a crash)
 * removed. Whether there was one. */
bool usbport_reset(void);
/* What is on the port, for plat_usb_peer: on a host-by-default port that
 * nothing holds, USB_PEER_UNKNOWN (no question at a plug, and Developer
 * Mode's link left alone); else the port's peer, or USB_PEER_UNKNOWN with
 * none */
usb_peer usbport_peer(void);
/* A held port's far end from the gadget controller's state alone
 * (udcpeer.h), for a port whose PHY reads no ID pin and no B session: a
 * usb_port's peer. Each change of the state or of the answer said in the
 * log with why, with the kernel's clock to read beside its lines. */
usb_peer usbport_udc_peer(void);
/* Whether the port is free for a computer's cable: no USB device on its bus
 * but the controller's own root hub (a Wi-Fi adapter or a DAC on it means
 * the cable cannot be a computer's now) */
bool usbport_free(void);
/* The folders, for a check (NULL keeps one): usbrole's run folder
 * (/run/usbrole), the USB bus's devices (/sys/bus/usb/devices), the role
 * switches (/sys/class/usb_role) and the gadget controllers
 * (/sys/class/udc) */
void usbport_set_dirs(const char *run_dir, const char *bus_dir, const char *role_dir,
                      const char *udc_dir);

#endif
