/* SPDX-License-Identifier: GPL-3.0-only */
/* USB charges only until asked (src/usblink.h).
 *
 *     make check-usblink
 *
 * The port and the link are stubs here; the rule is the real one, with a
 * real device database in /tmp. What must hold: a computer is asked about
 * once per plug and a charger never; unplugging ends every choice; File
 * Transfer's link goes when its screen closes and Developer (SSH)'s when the
 * cable does; Developer Mode keeps the link on with no question, is on by
 * default on a development image and absent on a release one (which writes
 * neither it nor its file), and its file on the card says what a development
 * image's S40usbgadget will do at the next boot.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/usblink.h"
#include "../src/usbpeer.h"
#include "../src/usbport.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

/* ---- the hardware, as stubs ------------------------------------------- */

static usb_peer g_port = USB_PEER_NONE;
static bool     g_bound;
static int      g_binds;

/* The port's policy (src/usbport.h): the default's, or one that is a host
 * by default, whose peer while held is g_port. plat_usb_peer goes through
 * usbport_peer for a policy with a peer, as the device files do. */
static usb_peer held_peer(void) { return g_port; }
static const usb_port k_default = { false, NULL, 0 };
static const usb_port k_host = { true, held_peer, 0 };
static const usb_port *g_policy = &k_default;
const usb_port *plat_usb_port(void) { return g_policy; }

usb_peer plat_usb_peer(void) { return g_policy->peer ? usbport_peer() : g_port; }

/* At each bind: whether the port was held, and its request for usbrole
 * written, before the link was asked for */
static char g_request[300];
static bool g_held_at_bind, g_request_at_bind;
/* At each unbind: whether the hold's request was still there (the link off
 * first, then the hold let go) */
static bool g_request_at_unbind;

/* The controller's say on the link: -1 cannot tell (the Brick), 0, 1 */
static int g_configured = -1;
int plat_usb_configured(void) { return g_configured; }

bool plat_usb_link(int op)
{
	if (op == 2) g_bound = false;            /* a fresh link: off, then on */
	if ((op == 1 || op == 2) && !g_bound) {
		g_bound = true;
		g_binds++;
		g_held_at_bind = usbport_held();
		g_request_at_bind = access(g_request, F_OK) == 0;
	}
	if (op == 0) {
		if (g_bound) g_request_at_unbind = access(g_request, F_OK) == 0;
		g_bound = false;
	}
	return g_bound;
}

static unsigned t;
static bool step(void) { t += 600; return usblink_follow(db_dev(), t); }
/* The menus' look: the question waiting, not taken */
static bool wants(void) { t += 600; return usblink_wants_ask(db_dev(), t); }

static char flag_path[256];
static int flag(void)
{
	FILE *f = fopen(flag_path, "r");
	int c;

	if (!f) return -1;
	c = fgetc(f);
	fclose(f);
	return c == '1' ? 1 : c == '0' ? 0 : -2;
}

int main(void)
{
	char dir[] = "/tmp/usblink-checkXXXXXX", dev[300], lib[300], script[300];
	FILE *f;

	if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
	snprintf(dev, sizeof dev, "%s/zyperos.db", dir);
	snprintf(lib, sizeof lib, "%s/library.db", dir);
	snprintf(flag_path, sizeof flag_path, "%s/developer", dir);
	/* The development image's marker, where the build pointed DEV_SCRIPT */
	snprintf(script, sizeof script, "%s", USBLINK_CHECK_SCRIPT);
	unlink(script);
	if (!db_init(dev, lib, NULL)) { printf("no database\n"); return 1; }

	printf("  a release image (no dropbear at boot):\n");
	CHECK(!usblink_dev_image(), "read as a development image");
	CHECK(!usblink_developer(db_dev()), "Developer Mode on a release image");
	usblink_sync(db_dev(), dir);
	CHECK(flag() == -1, "a release image wrote the card's file (%d)", flag());
	usblink_set_developer(db_dev(), dir, true);
	CHECK(!usblink_developer(db_dev()) && flag() == -1, "Developer Mode turned on in a release image");

	printf("  a charger is never asked about, and binds nothing:\n");
	g_port = USB_PEER_CHARGER;
	CHECK(!step() && !step(), "a charger was asked about");
	CHECK(!g_bound, "a charger bound the link");

	printf("  a computer is asked about once per plug:\n");
	g_port = USB_PEER_COMPUTER;
	CHECK(step(), "a computer was not asked about");
	CHECK(!g_bound, "the question bound the link before an answer");
	CHECK(!step() && !step(), "asked twice in one plug");
	g_port = USB_PEER_NONE;
	step();
	g_port = USB_PEER_COMPUTER;
	CHECK(step(), "a second plug was not asked about");

	printf("  a menu sees the question waiting and leaves it to the shelf (usblink_wants_ask):\n");
	g_port = USB_PEER_NONE;
	step();
	g_port = USB_PEER_COMPUTER;
	CHECK(wants() && wants(), "a menu did not see a computer waiting, or took its question");
	CHECK(usblink_wants_ask(db_dev(), t + 50), "between two looks, the last look did not stand");
	CHECK(step(), "the shelf did not ask after the menu saw it");
	CHECK(!wants() && !step(), "asked, but still waiting");
	/* Unplugged and plugged again while the menu is open (only the menu's
	 * looks see it): a new plug, asked about */
	g_port = USB_PEER_NONE;
	CHECK(!wants(), "the cable out, still waiting");
	g_port = USB_PEER_COMPUTER;
	CHECK(wants(), "a computer plugged in again under a menu was not seen");
	CHECK(step(), "and was not asked about");
	/* A charger is never waiting */
	g_port = USB_PEER_NONE;
	step();
	g_port = USB_PEER_CHARGER;
	CHECK(!wants() && !step(), "a charger waits for a question");
	g_port = USB_PEER_COMPUTER;
	CHECK(step(), "a computer after the charger was not asked about");

	printf("  Charge Only keeps the link off:\n");
	usblink_hold(false);
	CHECK(!g_bound && !step(), "Charge Only bound, or asked again");

	printf("  File Transfer: on with its screen, off as it closes:\n");
	usblink_for_transfer();
	CHECK(g_bound, "the screen opened with the link off");
	usblink_after_transfer(db_dev());
	CHECK(!g_bound, "the link outlived the screen");

	printf("  Developer (SSH): on until the cable comes out:\n");
	usblink_hold(true);
	CHECK(g_bound, "Developer (SSH) left the link off");
	usblink_for_transfer();
	usblink_after_transfer(db_dev());
	CHECK(g_bound, "closing USB File Transfer took Developer (SSH)'s link");
	step();
	CHECK(g_bound, "the link went with the cable still in");
	g_port = USB_PEER_NONE;
	step();
	CHECK(!g_bound, "the link stayed with the cable out");

	printf("  Developer Mode on a release image (src/devmode.h): the link, no question, no file:\n");
	usblink_release_dev(true);
	CHECK(usblink_developer(db_dev()), "the launcher's Developer Mode is not Developer Mode");
	g_port = USB_PEER_COMPUTER;
	CHECK(!wants(), "a menu would close for a computer in Developer Mode");
	CHECK(!step(), "asked about a computer in Developer Mode");
	CHECK(g_bound, "Developer Mode left the link off");
	usblink_for_transfer();
	usblink_after_transfer(db_dev());
	CHECK(g_bound, "closing USB File Transfer took Developer Mode's link");
	g_port = USB_PEER_CHARGER;
	step();
	CHECK(g_bound, "Developer Mode let the link go for a charger");
	g_port = USB_PEER_COMPUTER;
	step();
	CHECK(flag() == -1, "Developer Mode wrote the card's file on a release image (%d)", flag());
	usblink_release_dev(false);
	CHECK(!usblink_developer(db_dev()) && !g_bound, "turned off, Developer Mode kept the link");
	g_port = USB_PEER_NONE;
	step();
	g_port = USB_PEER_COMPUTER;
	CHECK(step(), "a computer was not asked about once Developer Mode was off");
	g_port = USB_PEER_NONE;
	step();

	printf("  a development image (dropbear at boot) is in Developer Mode:\n");
	f = fopen(script, "w");
	if (f) fclose(f);
	CHECK(usblink_dev_image(), "not read as a development image");
	CHECK(usblink_developer(db_dev()), "Developer Mode is not the default there");
	usblink_sync(db_dev(), dir);
	CHECK(flag() == 1, "the card's file says %d, not 1", flag());
	g_port = USB_PEER_COMPUTER;
	CHECK(!wants(), "a menu would close for a computer in Developer Mode");
	CHECK(!step(), "asked about a computer in Developer Mode");
	CHECK(g_bound, "Developer Mode left the link off");
	usblink_after_transfer(db_dev());
	CHECK(g_bound, "closing USB File Transfer took Developer Mode's link");
	g_port = USB_PEER_NONE;
	step();
	CHECK(g_bound, "Developer Mode let the link go with the cable out");
	{
		int was = g_binds;

		g_port = USB_PEER_COMPUTER;
		CHECK(!step(), "asked about a computer in Developer Mode, plugged in again");
		CHECK(g_bound && g_binds == was + 1,
		      "a computer plugged in again in Developer Mode got no fresh link (%d binds)",
		      g_binds - was);
		CHECK(!step() && g_binds == was + 1, "the link was made fresh again with no new plug");
		g_port = USB_PEER_NONE;
		step();
	}
	/* Where the controller tells (the Pixel 2): a link the computer took is
	 * left alone, one it did not take in 3 s is made fresh (2026-11-24: a
	 * rebind at every plug, the computer meeting the handheld three times) */
	{
		int was = g_binds, k;

		g_configured = 1;
		g_port = USB_PEER_COMPUTER;
		for (k = 0; k < 8; k++) step();              /* 4.8 s */
		CHECK(g_bound && g_binds == was, "a link the computer took was bound again (%d binds)",
		      g_binds - was);
		g_port = USB_PEER_NONE;
		step();
		g_configured = 0;
		g_port = USB_PEER_COMPUTER;
		step();
		CHECK(g_binds == was, "a fresh link before the computer had its 3 s");
		for (k = 0; k < 6; k++) step();              /* 3.6 s more */
		CHECK(g_binds == was + 1, "a link the computer did not take in 3 s got no fresh one (%d binds)",
		      g_binds - was);
		for (k = 0; k < 6; k++) step();
		CHECK(g_binds == was + 1, "the fresh link came again on the same plug");
		g_port = USB_PEER_NONE;
		step();
		g_configured = -1;
	}

	printf("  Developer Mode off: the link goes, the next computer is asked:\n");
	usblink_set_developer(db_dev(), dir, false);
	CHECK(!usblink_developer(db_dev()) && flag() == 0, "it did not turn off, or its file says %d", flag());
	CHECK(!g_bound, "the link stayed on");
	g_port = USB_PEER_COMPUTER;
	CHECK(step(), "the next computer was not asked about");
	usblink_set_developer(db_dev(), dir, true);
	CHECK(g_bound && flag() == 1 && !step(), "on again did not bind, or asked");

	printf("  a port that is a host by default (usbport.h):\n");
	{
		char bus[320], line[32], roles[340], sw[350], role[360];
		FILE *rf;

		snprintf(bus, sizeof bus, "%s/bus", dir);
		mkdir(bus, 0700);
		snprintf(g_request, sizeof g_request, "%s/device", dir);
		/* the role switch, as usbrole leaves it once it takes the hold
		 * (check-usbhold walks the wait for it) */
		snprintf(roles, sizeof roles, "%s/usb_role", dir);
		snprintf(sw, sizeof sw, "%s/sw", roles);
		snprintf(role, sizeof role, "%s/role", sw);
		mkdir(roles, 0700);
		mkdir(sw, 0700);
		rf = fopen(role, "w");
		if (rf) { fputs("device\n", rf); fclose(rf); }
		usbport_set_dirs(dir, bus, roles, NULL);
		g_policy = &k_host;
		g_bound = false;
		/* Developer Mode on, a computer's cable in: nothing holds the port,
		 * so no question at the plug and no link bound */
		g_port = USB_PEER_COMPUTER;
		CHECK(usblink_developer(db_dev()), "Developer Mode was meant to be on here");
		plat_usb_link(0);
		g_bound = false;
		CHECK(!step() && !step() && !wants(), "a host port's plug was asked about");
		CHECK(!g_bound, "a host port's Developer Mode bound the link with nothing holding it");
		CHECK(access(g_request, F_OK) != 0, "a request for usbrole with nothing holding the port");
		/* File Transfer opens: held first, the request written with this
		 * process's id, then the link bound */
		usblink_for_transfer();
		CHECK(usbport_held(), "File Transfer did not hold the port");
		CHECK(g_bound && g_held_at_bind && g_request_at_bind,
		      "the link bound before the port was held (bound %d, held %d, request %d)",
		      g_bound, g_held_at_bind, g_request_at_bind);
		rf = fopen(g_request, "r");
		CHECK(rf && fgets(line, sizeof line, rf) && atol(line) == (long)getpid(),
		      "the request does not name this launcher");
		if (rf) fclose(rf);
		/* while held, the computer is the port's own peer: no question */
		CHECK(plat_usb_peer() == USB_PEER_COMPUTER, "a held port did not read its computer");
		CHECK(!step(), "a held port's computer was asked about");
		/* File Transfer closes: the link off first, then the hold let go,
		 * Developer Mode on or not (its link lives only while held) */
		usblink_after_transfer(db_dev());
		CHECK(!usbport_held() && access(g_request, F_OK) != 0, "File Transfer's close did not let go");
		CHECK(!g_bound, "the link stayed bound after File Transfer closed");
		CHECK(g_request_at_unbind, "the hold went before the link did");
		CHECK(plat_usb_peer() == USB_PEER_UNKNOWN, "a let-go host port still read a peer");
		CHECK(!step() && !g_bound, "Developer Mode bound the link again after File Transfer closed");
		/* the next launcher's start: a hold and a link a crash left, dropped */
		rf = fopen(g_request, "w");
		if (rf) { fputs("1\n", rf); fclose(rf); }
		g_bound = true;
		usblink_port_start();
		CHECK(access(g_request, F_OK) != 0 && !g_bound && !usbport_held(),
		      "the launcher's start left the last one's hold or link");
		/* the bus's devices: free with only a root hub, not with a device */
		snprintf(line, sizeof line, "usb1");
		{
			char p[400];

			snprintf(p, sizeof p, "%s/usb1", bus); mkdir(p, 0700);
			snprintf(p, sizeof p, "%s/1-0:1.0", bus); mkdir(p, 0700);
			CHECK(usbport_free(), "a root hub alone read as a device on the port");
			snprintf(p, sizeof p, "%s/1-1", bus); mkdir(p, 0700);
			CHECK(!usbport_free(), "a Wi-Fi adapter on the port read as free");
			rmdir(p);
			snprintf(p, sizeof p, "%s/usb1", bus); rmdir(p);
			snprintf(p, sizeof p, "%s/1-0:1.0", bus); rmdir(p);
		}
		rmdir(bus);
		unlink(role); rmdir(sw); rmdir(roles);
		/* the default port: holding does nothing, as before, and its start
		 * touches nothing */
		g_policy = &k_default;
		usbport_hold(true);
		CHECK(!usbport_held() && access(g_request, F_OK) != 0, "the default port was held");
		g_bound = true;
		usblink_port_start();
		CHECK(g_bound, "the default port's start let its link go");
		g_bound = false;
	}

	db_shutdown();
	unlink(dev); unlink(lib); unlink(flag_path); unlink(script);
	{
		char wal[320];

		snprintf(wal, sizeof wal, "%s-wal", dev); unlink(wal);
		snprintf(wal, sizeof wal, "%s-shm", dev); unlink(wal);
		snprintf(wal, sizeof wal, "%s-wal", lib); unlink(wal);
		snprintf(wal, sizeof wal, "%s-shm", lib); unlink(wal);
	}
	rmdir(dir);
	if (failures) {
		printf("usblink: %d FAILED\n", failures);
		return 1;
	}
	printf("usblink: a computer is asked about once per plug and a charger never; every choice ends "
	       "with its screen or its cable; Developer Mode keeps the link, by default only on a "
	       "development image, and its file says so for the next boot; a port that is a host by "
	       "default is never asked about, held before File Transfer binds, its link off and then let go at its close, and dropped at the next launcher's start\n");
	return 0;
}
