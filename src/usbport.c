/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB port's policy and its hold (usbport.h) */
#include "usbport.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "udcpeer.h"

/* The default: a device first, as every port was before host_default. Weak,
 * so a platform file that gives its own wins and the others need nothing. */
__attribute__((weak)) const usb_port *plat_usb_port(void)
{
	static const usb_port def = { false, NULL, 0 };

	return &def;
}

static const char *g_run = "/run/usbrole";
static const char *g_bus = "/sys/bus/usb/devices";
static const char *g_role = "/sys/class/usb_role";
static const char *g_udc = "/sys/class/udc";
static bool g_held;

void usbport_set_dirs(const char *run_dir, const char *bus_dir, const char *role_dir,
                      const char *udc_dir)
{
	if (run_dir) g_run = run_dir;
	if (bus_dir) g_bus = bus_dir;
	if (role_dir) g_role = role_dir;
	if (udc_dir) g_udc = udc_dir;
}

static unsigned mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000);
}

/* The first file `name` in a folder of `dir` (the first role switch's role,
 * the first gadget controller's state), its line end off: false unreadable */
static bool first_file(const char *dir, const char *name, char *out, size_t n)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	bool got = false;

	while (d && !got && (e = readdir(d))) {
		char path[400];
		ssize_t k;
		int fd;

		if (e->d_name[0] == '.') continue;
		snprintf(path, sizeof path, "%s/%s/%s", dir, e->d_name, name);
		if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) continue;
		k = read(fd, out, n - 1);
		close(fd);
		if (k > 0) {
			out[k] = '\0';
			out[strcspn(out, "\n")] = '\0';
			got = true;
		}
	}
	if (d) closedir(d);
	return got;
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

/* The role switch reads "device": usbrole took the hold, and the controller's
 * driver let its 5 V go before the device role. Waited on in small steps, a
 * few milliseconds as a rule (usbrole hears the request at once). */
static bool wait_device(unsigned ms, unsigned *took)
{
	unsigned t0 = mono_ms();
	char role[16];

	for (;;) {
		if (first_file(g_role, "role", role, sizeof role) && !strncmp(role, "device", 6)) {
			*took = mono_ms() - t0;
			return true;
		}
		if (mono_ms() - t0 >= ms) break;
		usleep(10000);
	}
	*took = mono_ms() - t0;
	return false;
}

void usbport_hold(bool on)
{
	char path[300];

	if (!plat_usb_port()->host_default || on == g_held) return;
	g_held = on;
	snprintf(path, sizeof path, "%s/device", g_run);
	if (on) {
		unsigned took = 0;

		if (!request_write()) {
			fprintf(stderr, "usb: the port held for a computer, and the request for usbrole could not be written\n");
			return;
		}
		if (wait_device(USBPORT_ROLE_WAIT_MS, &took))
			fprintf(stderr, "usb: the port held for a computer: a device in %u ms, its 5 V off first\n", took);
		else
			fprintf(stderr, "usb: the port held for a computer, but no device role in %u ms: "
			        "the link asked for anyway (its pull-up waits for the device role)\n", took);
	} else {
		unlink(path);
		fprintf(stderr, "usb: the port let go: a host again, its 5 V on, once no computer's session is on it\n");
	}
}

bool usbport_held(void)
{
	return g_held;
}

bool usbport_reset(void)
{
	char path[300], tmp[310];
	bool was;

	g_held = false;
	if (!plat_usb_port()->host_default) return false;
	snprintf(path, sizeof path, "%s/device", g_run);
	snprintf(tmp, sizeof tmp, "%s.new", path);
	unlink(tmp);
	was = unlink(path) == 0;
	if (was) fprintf(stderr, "usb: the last launcher's hold on the port dropped\n");
	return was;
}

usb_peer usbport_peer(void)
{
	const usb_port *p = plat_usb_port();

	if (p->host_default && !g_held) return USB_PEER_UNKNOWN;
	return p->peer ? p->peer() : USB_PEER_UNKNOWN;
}

usb_peer usbport_udc_peer(void)
{
	static udc_peer p;
	char st[64];
	const char *why = NULL, *got = first_file(g_udc, "state", st, sizeof st) ? st : NULL;
	usb_peer peer = udc_peer_step(&p, got, mono_ms(), &why);

	/* with the kernel's clock, to read beside its lines in the log */
	if (why) {
		struct timespec ts;

		clock_gettime(CLOCK_MONOTONIC, &ts);
		fprintf(stderr, "usb: [%5ld.%03ld] the gadget controller says \"%s\": %s\n",
		        (long)ts.tv_sec, ts.tv_nsec / 1000000L, got ? got : "unreadable", why);
	}
	return peer;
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
