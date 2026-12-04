/* SPDX-License-Identifier: GPL-3.0-only */
/* src/linknet.c's linknet_cut on this computer's kernel: a stand-in for a
 * Gambatte core blocked in its read on a link whose other end is gone (the
 * cable out, 2026-12-03: each core held there until the patch's ten
 * seconds), and the launcher's cut letting it go at once, that link's
 * connection alone. On the loopback, 127.0.0.1 is the host and 127.0.0.2
 * the joiner; 127.0.0.3 to 127.0.0.5 are other machines.
 *
 *   1  nothing on the port but the listening socket: nothing cut; then
 *      one connection, cut, or it says it skipped (no option, no right)
 *   2  the host's core: blocked in recv() on the joiner's connection,
 *      nothing coming, no timeout on the socket (the core has none any
 *      more), and the last link's connection, closed, still in TIME_WAIT
 *      beside it (the Brick's 4.9 refuses that one's destroy).
 *      linknet_cut(port, server, the joiner) destroys the live connection
 *      alone, and the read returns at once with ECONNABORTED, within
 *      500 ms
 *   3  and it leaves the others with the port: a connection to the same
 *      listening socket from another address, an outgoing one whose own
 *      port is the game's (Linux's ephemeral range holds it), and one to
 *      the joiner on another port; the listening socket takes the next
 *      connection, as the server's core takes the other one's when it
 *      comes back
 *   4  the joiner's core, the same: linknet_cut(port, client, the host)
 *      lets its read go, and leaves a connection to another machine
 *      listening on the game's port
 *   5  no address, or one that is not IPv4, is EINVAL, and nothing is cut
 *
 * Linux alone, as root or in a user and network namespace of its own (the
 * kernel asks CAP_NET_ADMIN for SOCK_DESTROY); without either, or on a
 * kernel without CONFIG_INET_DIAG_DESTROY, it says it skipped and why.
 *
 *     cc -o linkcut-check tools/linkcut-check.c src/linknet.c -lpthread
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "../src/linknet.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#ifdef __linux__
/* The "core": blocked in its read until something lets it go */
static struct {
	int fd;
	volatile int done;
	ssize_t got;
	int err;
	long long at;
} g_core;

static void *core_read(void *arg)
{
	unsigned char b[2];

	(void)arg;
	g_core.got = recv(g_core.fd, b, sizeof b, 0);
	g_core.err = g_core.got < 0 ? errno : 0;
	g_core.at = now_ms();
	g_core.done = 1;
	return NULL;
}

static void addr_of(struct sockaddr_in *a, const char *ip, int port)
{
	memset(a, 0, sizeof *a);
	a->sin_family = AF_INET;
	a->sin_port = htons((unsigned short)port);
	inet_pton(AF_INET, ip, &a->sin_addr);
}

/* A listening socket on `ip`, on `*port` (0 for any, then the one it got) */
static int listen_at(const char *ip, int *port)
{
	struct sockaddr_in a;
	socklen_t al = sizeof a;
	int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;

	if (s < 0) return -1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	addr_of(&a, ip, *port);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 4) < 0 ||
	    getsockname(s, (struct sockaddr *)&a, &al) < 0) {
		close(s);
		return -1;
	}
	*port = ntohs(a.sin_port);
	return s;
}

/* A connection from `from` (its own port `from_port`, 0 for any) to
 * `to`:`port` */
static int connect_from(const char *from, int from_port, const char *to, int port)
{
	struct sockaddr_in a;
	int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;

	if (s < 0) return -1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	addr_of(&a, from, from_port);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0) {
		close(s);
		return -1;
	}
	addr_of(&a, to, port);
	if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) {
		close(s);
		return -1;
	}
	return s;
}

/* A pair still connected: a byte each way */
static bool alive(int x, int y)
{
	unsigned char b = 7, r = 0, c = 9, q = 0;

	return x >= 0 && y >= 0 && send(x, &b, 1, 0) == 1 && recv(y, &r, 1, 0) == 1 && r == 7 &&
	       send(y, &c, 1, 0) == 1 && recv(x, &q, 1, 0) == 1 && q == 9;
}

/* The core thread on `fd`, blocked in its read for 300 ms; then the cut,
 * and the read let go within 500 ms of it, with ECONNABORTED. The cut's
 * count into *n */
static void cut_lets_go(int fd, int port, bool server, const char *peer, const char *who, int *n)
{
	pthread_t th;
	long long t0;

	memset(&g_core, 0, sizeof g_core);
	g_core.fd = fd;
	pthread_create(&th, NULL, core_read, NULL);
	usleep(300 * 1000);
	CHECK(!g_core.done);
	t0 = now_ms();
	*n = linknet_cut(port, server, peer);
	if (*n < 0) printf("linknet_cut: %s\n", strerror(errno));
	while (!g_core.done && now_ms() - t0 < 3000) usleep(10 * 1000);
	CHECK(g_core.done);
	if (!g_core.done) {
		shutdown(fd, SHUT_RDWR);
		pthread_join(th, NULL);
		return;
	}
	pthread_join(th, NULL);
	CHECK(g_core.got < 0 && g_core.err == ECONNABORTED);
	CHECK(g_core.at - t0 <= 500);
	printf("linkcut: %s: the read let go after %lld ms (%s)\n", who, g_core.at - t0,
	       g_core.got < 0 ? strerror(g_core.err) : "data");
}

static int skipped(void)
{
	printf("linkcut: skipped, %s\n", errno == EOPNOTSUPP ?
	       "this computer's kernel has no CONFIG_INET_DIAG_DESTROY" :
	       "no CAP_NET_ADMIN here (root without it, as in a container)");
	return 0;
}

/* Not root: a user namespace and a network namespace of this process's
 * own, where it has CAP_NET_ADMIN, and its loopback up. False when the
 * kernel will not make them (Ubuntu's AppArmor can refuse them). */
static bool own_namespace(void)
{
	char map[64];
	int fd, s;
	struct ifreq ifr;
	uid_t uid = getuid();
	gid_t gid = getgid();

	if (unshare(CLONE_NEWUSER | CLONE_NEWNET) < 0) return false;
	fd = open("/proc/self/setgroups", O_WRONLY);
	if (fd >= 0) { if (write(fd, "deny", 4) < 0) { } close(fd); }
	snprintf(map, sizeof map, "0 %u 1", (unsigned)uid);
	fd = open("/proc/self/uid_map", O_WRONLY);
	if (fd < 0 || write(fd, map, strlen(map)) < 0) { if (fd >= 0) close(fd); return false; }
	close(fd);
	snprintf(map, sizeof map, "0 %u 1", (unsigned)gid);
	fd = open("/proc/self/gid_map", O_WRONLY);
	if (fd < 0 || write(fd, map, strlen(map)) < 0) { if (fd >= 0) close(fd); return false; }
	close(fd);
	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0) return false;
	memset(&ifr, 0, sizeof ifr);
	snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "lo");
	ifr.ifr_flags = IFF_UP | IFF_LOOPBACK | IFF_RUNNING;
	if (ioctl(s, SIOCSIFFLAGS, &ifr) < 0) { close(s); return false; }
	close(s);
	return true;
}

int main(void)
{
	int lis, port, other_lis, other_port = 0, far_lis, n;
	int joiner, host_end, stranger, stranger_end, out, out_end, side, side_end, far, far_end;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (geteuid() != 0 && !own_namespace()) {
		printf("linkcut: skipped, no CAP_NET_ADMIN here (not root, and no namespace of its own: %s)\n",
		       strerror(errno));
		return 0;
	}
	/* 1: nothing on the port but the listening socket, nothing cut */
	port = 0;
	lis = listen_at("127.0.0.1", &port);
	if (lis < 0) { printf("FAIL no listening socket: %s\n", strerror(errno)); return 1; }
	n = linknet_cut(port, true, "127.0.0.2");
	CHECK(n == 0);
	/* ...and one connection, cut: the first destroy says whether this
	 * kernel can at all */
	{
		int a = connect_from("127.0.0.5", 0, "127.0.0.1", port), b = a >= 0 ? accept(lis, NULL, NULL) : -1;

		CHECK(a >= 0 && b >= 0);
		n = linknet_cut(port, true, "127.0.0.5");
		if (n < 0 && (errno == EOPNOTSUPP || errno == EPERM)) return skipped();
		CHECK(n == 1);
		if (a >= 0) close(a);
		if (b >= 0) close(b);
	}

	/* The last link's connection, closed by the host first, so the host's
	 * end waits out its TIME_WAIT with the same two ends as the next one */
	{
		int a = connect_from("127.0.0.2", 0, "127.0.0.1", port), b = a >= 0 ? accept(lis, NULL, NULL) : -1;
		unsigned char r;

		CHECK(a >= 0 && b >= 0);
		if (b >= 0) close(b);
		CHECK(a >= 0 && recv(a, &r, 1, 0) == 0);
		if (a >= 0) close(a);
	}

	/* 2 and 3: the host's core on the joiner's connection, and the others
	 * with the port around it */
	other_lis = listen_at("127.0.0.1", &other_port);
	joiner = connect_from("127.0.0.2", 0, "127.0.0.1", port);
	host_end = accept(lis, NULL, NULL);
	stranger = connect_from("127.0.0.3", 0, "127.0.0.1", port);
	stranger_end = accept(lis, NULL, NULL);
	out = connect_from("127.0.0.4", port, "127.0.0.1", other_port);
	out_end = accept(other_lis, NULL, NULL);
	side = connect_from("127.0.0.2", 0, "127.0.0.1", other_port);
	side_end = accept(other_lis, NULL, NULL);
	CHECK(joiner >= 0 && host_end >= 0);
	CHECK(stranger >= 0 && stranger_end >= 0);
	CHECK(out >= 0 && out_end >= 0);
	CHECK(side >= 0 && side_end >= 0);
	cut_lets_go(host_end, port, true, "127.0.0.2", "the host's core", &n);
	CHECK(n == 1);
	CHECK(alive(stranger, stranger_end));
	CHECK(alive(out, out_end));
	CHECK(alive(side, side_end));
	close(joiner);
	close(host_end);
	joiner = connect_from("127.0.0.2", 0, "127.0.0.1", port);
	host_end = joiner >= 0 ? accept(lis, NULL, NULL) : -1;
	CHECK(joiner >= 0 && host_end >= 0);
	printf("linkcut: the other connections with the port and the listening socket stay\n");

	/* 4: the joiner's core on the same connection, and a connection to
	 * another machine listening on the game's port. The stranger's own end
	 * goes first: it stands for another machine's socket to the host's
	 * port, which is on this one only because all of them share the
	 * loopback here */
	close(stranger);
	close(stranger_end);
	far_lis = listen_at("127.0.0.3", &port);
	far = connect_from("127.0.0.2", 0, "127.0.0.3", port);
	far_end = far_lis >= 0 ? accept(far_lis, NULL, NULL) : -1;
	CHECK(far_lis >= 0 && far >= 0 && far_end >= 0);
	cut_lets_go(joiner, port, false, "127.0.0.1", "the joiner's core", &n);
	CHECK(n == 1);
	CHECK(alive(far, far_end));
	CHECK(alive(out, out_end));
	CHECK(alive(side, side_end));
	printf("linkcut: a connection to another machine on the game's port stays\n");

	/* 5: no address, or not IPv4: EINVAL, nothing cut */
	errno = 0;
	CHECK(linknet_cut(port, true, NULL) < 0 && errno == EINVAL);
	errno = 0;
	CHECK(linknet_cut(port, false, "::1") < 0 && errno == EINVAL);
	CHECK(alive(far, far_end));

	if (fails) { printf("linkcut: %d failed\n", fails); return 1; }
	printf("linkcut: ok\n");
	return 0;
}
#else
int main(void)
{
	(void)now_ms;
	(void)fails;
	printf("linkcut: skipped, SOCK_DESTROY is Linux's\n");
	return 0;
}
#endif
