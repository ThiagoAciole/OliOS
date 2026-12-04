/* SPDX-License-Identifier: GPL-3.0-only */
/* The TrimUI Smart Pro's sticks for the stick calibration (src/stickcal.h).
 * No driver reads them: sppad does (tools/sppad.c), the program its system
 * starts before the launcher, and every program reads the gamepad it makes.
 * It takes a gain for each direction as the R36S's joypad driver does,
 * percent of a reading's distance from the centre, on its socket (SP_SOCK,
 * root's alone; the commands in tools/sppad.h), and where it has none it
 * learns the direction's reach as it goes, as it did before the
 * calibration. sppad keeps nothing: the launcher gives the kept gains at
 * each start.
 *
 * A device with this file in its build (src/device/build.h, `sticks`) has
 * these sticks, while sppad's socket is there. */
#include "stickcal.h"
#include "../../tools/sppad.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define ASK_MS 300   /* the longest sppad's answer is waited for */

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL   /* an sppad gone is no SIGPIPE here */
#else
#define SEND_FLAGS 0              /* SO_NOSIGPIPE on the socket instead */
#endif

/* sppad's socket: its own, or $ZYPEROS_SPPAD_SOCKET's for a check on a
 * computer, which talks to a stand-in there (as ZYPEROS_MP4_SOCKET does
 * mp4d's) */
static const char *sock_path(void)
{
	const char *v = getenv("ZYPEROS_SPPAD_SOCKET");

	return v && *v ? v : SP_SOCK;
}

/* The milliseconds since `t0` */
static long since(const struct timespec *t0)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)(t.tv_sec - t0->tv_sec) * 1000 + (t.tv_nsec - t0->tv_nsec) / 1000000;
}

/* One command to sppad and the gains it answers with, into g; true when it
 * answered with all eight. `measuring` (NULL: not wanted) says whether it
 * measures. One connection a command, ASK_MS for all of it: a line out, a
 * line back (tools/sppad.h). */
static bool ask(const char *cmd, int g[STICKCAL_DIRS], bool *measuring)
{
	struct sockaddr_un it;
	struct timespec t0;
	char line[SP_LINE], reply[SP_REPLY + 1];
	size_t got = 0;
	const char *s;
	int fd, i, n;
	bool ok = false;

	for (i = 0; i < STICKCAL_DIRS; i++) g[i] = 0;
	if (measuring) *measuring = false;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	memset(&it, 0, sizeof it);
	it.sun_family = AF_UNIX;
	snprintf(it.sun_path, sizeof it.sun_path, "%s", sock_path());
	n = snprintf(line, sizeof line, "%s\n", cmd);
	if (n < 0 || n >= (int)sizeof line) return false;
	if ((fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) return false;
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	/* Not blocking: an sppad that takes no one (its queue full) is no
	 * wait past ASK_MS */
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
	{
		int one = 1;

		setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
	}
#endif
	if (connect(fd, (struct sockaddr *)&it, sizeof it) != 0) {
		int e = errno;

		if (e == EINPROGRESS) {
			struct pollfd p = { .fd = fd, .events = POLLOUT };
			socklen_t l = sizeof e;

			if (poll(&p, 1, ASK_MS) <= 0) e = ETIMEDOUT;
			else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l) != 0) e = errno;
		}
		if (e) {
			fprintf(stderr, "stickcal: sppad (%s), %s: %s\n", it.sun_path, cmd, strerror(e));
			goto out;
		}
	}
	if (send(fd, line, (size_t)n, SEND_FLAGS) != n) {
		fprintf(stderr, "stickcal: sppad (%s), %s: %s\n", it.sun_path, cmd, strerror(errno));
		goto out;
	}
	/* Its line back, then it closes */
	while (got < sizeof reply - 1) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		const long left = ASK_MS - since(&t0);
		ssize_t r;

		if (left <= 0 || poll(&p, 1, (int)left) <= 0) break;
		r = recv(fd, reply + got, sizeof reply - 1 - got, 0);
		if (r < 0 && (errno == EINTR || errno == EAGAIN)) continue;
		if (r <= 0) break;
		got += (size_t)r;
		if (memchr(reply + got - (size_t)r, '\n', (size_t)r)) break;
	}
	reply[got] = '\0';
	if (!memchr(reply, '\n', got)) {
		fprintf(stderr, "stickcal: sppad (%s) did not answer %s\n", it.sun_path, cmd);
		goto out;
	}
	reply[strcspn(reply, "\r\n")] = '\0';
	if (strncmp(reply, "gains ", 6)) {
		fprintf(stderr, "stickcal: sppad answered %s with \"%s\"\n", cmd, reply);
		goto out;
	}
	s = reply + 6;
	for (i = 0; i < STICKCAL_DIRS; i++) {
		char *end;

		g[i] = (int)strtol(s, &end, 10);
		if (end == s) break;
		s = end;
	}
	ok = i == STICKCAL_DIRS;
	if (measuring) *measuring = ok && !strcmp(s, " measure");
out:
	close(fd);
	return ok;
}

static bool here(void)
{
	return access(sock_path(), W_OK) == 0;
}

static int measure(void)
{
	int g[STICKCAL_DIRS];
	bool on;

	return ask("measure", g, &on) && on ? STICKCAL_DIRS : 0;
}

static bool read_gains(int g[STICKCAL_DIRS])
{
	int i;

	if (!ask("state", g, NULL)) return false;
	for (i = 0; i < STICKCAL_DIRS; i++)
		if (!g[i]) return false;
	return true;
}

/* g given; how many directions took theirs: a gain as given, a learned one
 * learning (below 0, or 0 before its stick has rested) */
static int write_gains(const int g[STICKCAL_DIRS])
{
	char cmd[128];
	int now[STICKCAL_DIRS], i, n = 0;
	size_t k;

	k = (size_t)snprintf(cmd, sizeof cmd, "gains");
	for (i = 0; i < STICKCAL_DIRS; i++) k += (size_t)snprintf(cmd + k, sizeof cmd - k, " %d", g[i]);
	if (!ask(cmd, now, NULL)) return 0;
	for (i = 0; i < STICKCAL_DIRS; i++)
		if ((g[i] >= 1 && g[i] <= STICKCAL_GAIN_MAX) ? now[i] == g[i] : g[i] < 0 && now[i] <= 0) n++;
	return n;
}

/* sppad's own: every direction learned as it goes, as before any
 * calibration */
static int own(void)
{
	static const int learn[STICKCAL_DIRS] = { -1, -1, -1, -1, -1, -1, -1, -1 };
	const int n = write_gains(learn);

	fprintf(stderr, "stickcal: reset, sppad learns each direction's reach as it goes (%d of %d)\n", n,
	        STICKCAL_DIRS);
	return n;
}

static const stickcal_gains reader = {
	.here = here, .measure = measure, .read = read_gains, .write = write_gains, .own = own,
};

const stickcal_gains *plat_stick_gains(void)
{
	return &reader;
}
