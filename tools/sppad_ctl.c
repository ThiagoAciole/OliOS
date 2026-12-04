/* SPDX-License-Identifier: GPL-3.0-only */
/* sppad's command socket (tools/sppad.h, SP_SOCK), made and read as the
 * launcher's own command socket is (src/ctl.c): a folder of sppad's own user
 * closed to others, a socket closed to others, one connection a command, and
 * only a peer of the user it is told. No device in it, so
 * tools/stickcal-sppad-check.c serves the calibration with it on a computer. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* struct ucred */
#endif
#include "sppad.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL   /* an asker gone is no SIGPIPE for sppad */
#else
#define SEND_FLAGS 0              /* SO_NOSIGPIPE on the socket instead */
#endif

#define REFUSED_LOGGED 8   /* refused peers said in the log, then no more */

int sp_listen(const char *path)
{
	struct sockaddr_un sa;
	struct stat st;
	char dir[sizeof sa.sun_path];
	char *slash;
	int fd;

	memset(&sa, 0, sizeof sa);
	sa.sun_family = AF_UNIX;
	if ((size_t)snprintf(sa.sun_path, sizeof sa.sun_path, "%s", path) >= sizeof sa.sun_path) {
		fprintf(stderr, "sppad: %s is too long for a socket\n", path);
		return -1;
	}
	snprintf(dir, sizeof dir, "%s", path);
	if (!(slash = strrchr(dir, '/')) || slash == dir) {
		fprintf(stderr, "sppad: %s is in no folder of its own\n", path);
		return -1;
	}
	*slash = '\0';
	if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
		fprintf(stderr, "sppad: cannot make %s: %s\n", dir, strerror(errno));
		return -1;
	}
	/* This user's folder alone, and a folder: never one another user made
	 * first, or a link to somewhere else */
	if (lstat(dir, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid()) {
		fprintf(stderr, "sppad: %s is not a folder of this user's\n", dir);
		return -1;
	}
	if ((st.st_mode & 077) && chmod(dir, 0700) != 0) {
		fprintf(stderr, "sppad: cannot close %s to others\n", dir);
		return -1;
	}
	/* One left by an sppad before this one, in the folder closed above */
	unlink(sa.sun_path);
	if ((fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) {
		fprintf(stderr, "sppad: no socket: %s\n", strerror(errno));
		return -1;
	}
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 || chmod(sa.sun_path, 0600) != 0 ||
	    listen(fd, 4) != 0) {
		fprintf(stderr, "sppad: cannot listen on %s: %s\n", sa.sun_path, strerror(errno));
		close(fd);
		unlink(sa.sun_path);
		return -1;
	}
	return fd;
}

/* The peer's user, from the kernel: false when it does not say */
static bool peer_uid(int cfd, unsigned *uid)
{
#ifdef SO_PEERCRED
	struct ucred uc;
	socklen_t l = sizeof uc;

	if (getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &uc, &l) != 0) return false;
	*uid = (unsigned)uc.uid;
#else
	uid_t u;
	gid_t g;

	if (getpeereid(cfd, &u, &g) != 0) return false;
	*uid = (unsigned)u;
#endif
	return true;
}

/* The peer's line into `line`, its newline taken off; false for none in
 * SP_PEER_MS, or one too long */
static bool take_line(int cfd, char *line, size_t n)
{
	size_t got = 0;

	while (got + 1 < n) {
		ssize_t r = recv(cfd, line + got, n - 1 - got, 0);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		got += (size_t)r;
		if (memchr(line + got - (size_t)r, '\n', (size_t)r)) break;
	}
	line[got] = '\0';
	if (!got || !strchr(line, '\n')) return false;
	line[strcspn(line, "\r\n")] = '\0';
	return true;
}

void sp_serve(int lfd, sp_axis *const axes[SP_AXES], unsigned allowed)
{
	static unsigned refused;
	int cfd;

	while ((cfd = accept(lfd, NULL, NULL)) >= 0) {
		struct timeval tv = { 0, SP_PEER_MS * 1000 };
		char cmd[SP_LINE], reply[SP_REPLY + 1], c;
		unsigned uid = 0;
		bool known, said;
		size_t k;

		fcntl(cfd, F_SETFD, FD_CLOEXEC);
		/* Blocking from here, each way SP_PEER_MS at most (accept's
		 * descriptor takes the listening one's flags on some systems, not
		 * on Linux) */
		fcntl(cfd, F_SETFL, fcntl(cfd, F_GETFL) & ~O_NONBLOCK);
		if (!(said = peer_uid(cfd, &uid)) || uid != allowed) {
			if (refused < REFUSED_LOGGED) {
				char who[32];

				if (said) snprintf(who, sizeof who, "of user %u", uid);
				else snprintf(who, sizeof who, "whose user is not known");
				fprintf(stderr, "sppad: a peer %s closed unanswered: only user %u's commands are taken%s\n",
				        who, allowed, ++refused == REFUSED_LOGGED ? " (no more said)" : "");
			}
			close(cfd);
			continue;
		}
		setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
		{
			int one = 1;

			setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
		}
#endif
		if (!take_line(cfd, cmd, sizeof cmd)) {
			fprintf(stderr, "sppad: a peer sent no command line in %d ms\n", SP_PEER_MS);
			close(cfd);
			continue;
		}
		/* An asker that gave up waiting has closed its end: its command is
		 * not done late, when nobody is there to hear what came of it */
		if (recv(cfd, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0) {
			fprintf(stderr, "sppad: \"%s\" dropped, its asker gone\n", cmd);
			close(cfd);
			continue;
		}
		known = sp_command(axes, cmd, reply, sizeof reply - 1);
		if (!known || strcmp(cmd, "state"))
			fprintf(stderr, "sppad: the calibration says %s%s; now %s\n", known ? "" : "what is not known: ",
			        cmd, reply);
		k = strlen(reply);
		reply[k++] = '\n';
		if (send(cfd, reply, k, SEND_FLAGS) != (ssize_t)k)
			fprintf(stderr, "sppad: no answer sent to \"%s\": %s\n", cmd, strerror(errno));
		close(cfd);
	}
}
