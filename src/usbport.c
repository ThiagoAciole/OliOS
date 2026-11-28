/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB port's policy and its hold (usbport.h) */
#include "usbport.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The default: a device first, as every port was before host_default. Weak,
 * so a platform file that gives its own wins and the others need nothing. */
__attribute__((weak)) const usb_port *plat_usb_port(void)
{
	static const usb_port def = { false, NULL, 0 };

	return &def;
}

static const char *g_run = "/run/usbrole";
static const char *g_bus = "/sys/bus/usb/devices";
static bool g_held;

void usbport_set_dirs(const char *run_dir, const char *bus_dir)
{
	if (run_dir) g_run = run_dir;
	if (bus_dir) g_bus = bus_dir;
}

/* The request, whole: written beside and renamed, root's alone as usbrole
 * wants it (a regular file, a few bytes) */
static bool request_write(void)
{
	char path[300], tmp[310], text[24];
	int fd, n;
	bool ok;

	snprintf(path, sizeof path, "%s/device", g_run);
	snprintf(tmp, sizeof tmp, "%s.new", path);
	n = snprintf(text, sizeof text, "%ld\n", (long)getpid());
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0) return false;
	ok = write(fd, text, (size_t)n) == n;
	close(fd);
	if (ok) ok = rename(tmp, path) == 0;
	if (!ok) unlink(tmp);
	return ok;
}

void usbport_hold(bool on)
{
	char path[300];

	if (!plat_usb_port()->host_default || on == g_held) return;
	g_held = on;
	snprintf(path, sizeof path, "%s/device", g_run);
	if (on) {
		bool ok = request_write();

		fprintf(stderr, "usb: the port held for a computer%s\n",
		        ok ? ": usbrole turns its 5 V off and makes it a device"
		           : ", and the request for usbrole could not be written");
	} else {
		unlink(path);
		fprintf(stderr, "usb: the port let go: a host again once no computer is on it\n");
	}
}

bool usbport_held(void)
{
	return g_held;
}

usb_peer usbport_peer(void)
{
	const usb_port *p = plat_usb_port();

	if (p->host_default && !g_held) return USB_PEER_UNKNOWN;
	return p->peer ? p->peer() : USB_PEER_UNKNOWN;
}

bool usbport_free(void)
{
	DIR *d = opendir(g_bus);
	struct dirent *e;
	bool free = true;

	if (!d) return true;
	while (free && (e = readdir(d))) {
		/* "usb1" is a root hub, "1-0:1.0" an interface; "1-1" a device */
		if (e->d_name[0] == '.' || !strncmp(e->d_name, "usb", 3) || strchr(e->d_name, ':'))
			continue;
		free = false;
	}
	closedir(d);
	return free;
}
