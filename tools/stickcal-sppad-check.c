/* SPDX-License-Identifier: GPL-3.0-only */
/* The Smart Pro's sticks as the stick calibration drives them
 * (src/device/sppad_sticks.c), against sppad's own side (tools/sppad_frame.c,
 * sp_command and sp_axis_value) served by sppad's own socket code
 * (tools/sppad_ctl.c, sp_listen and sp_serve) in a folder of the check's
 * own, as tools/sppad.c serves it:
 *
 *   - the socket root's alone on a handheld, as the launcher's own is: its
 *     folder made 0700 and the check's user's, the socket 0600; a link, a
 *     file or a folder of another kind where its folder goes refused, a
 *     folder open to others closed; a peer of another user closed
 *     unanswered, its command not done; the asker leaves no file of its
 *     own; a command whose asker has gone is not done late;
 *   - the sticks said calibrated here only while sppad's socket is there;
 *   - before any calibration, each direction learned as it goes, read as
 *     minus the gain its first reach comes to, the measure's scale its size;
 *   - the measure: sppad's readings as they are, each direction's furthest
 *     kept under its own key, given back at the start as each direction's
 *     gain on the way it names, so a push to 99% of each way measured is the
 *     end that way, and 90% is short of it (a way given another's gain, or
 *     a stick's two sides crossed, fails here);
 *   - a cancel puts back exactly what was there (learning again, the
 *     measure ended), Try It's Y goes between that and the calibration;
 *   - Reset: the kept reaches gone, every direction learned as it goes;
 *   - a launcher stopped in the middle of a measure: the next start ends
 *     it, nothing kept or not;
 *   - sppad gone (its socket there, nothing reading it): nothing given,
 *     nothing read, and no wait past sppad_sticks.c's own; what was asked
 *     then not done when sppad reads again;
 *   - sppad's scale and the calibration's are one (SP_AXIS_MAX,
 *     STICKCAL_FULL; the eight ways; the 1000 a gain goes to).
 *
 *   make check-stickcal-sppad
 */
#include "../src/stickcal.h"
#include "sppad.h"

#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

_Static_assert(SP_AXIS_MAX == STICKCAL_FULL, "sppad's full scale is the calibration's");
_Static_assert(SP_WAYS == STICKCAL_DIRS, "sppad's ways are the calibration's directions");
_Static_assert(SP_GAIN_MAX == STICKCAL_GAIN_MAX, "sppad takes the gains the calibration gives");

static int fails;

#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

/* sppad's four axes (x, y, rx, ry), one lock for them and the server */
static sp_axis ax[SP_AXES];
static sp_axis *const axes[SP_AXES] = { &ax[0], &ax[1], &ax[2], &ax[3] };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char sock[160];
static volatile int serving = 1, answering = 1;
static volatile unsigned allowed;   /* the user whose commands are taken */

/* The user whose commands are taken from now: changed under `lock`, which
 * the stand-in holds for a whole sp_serve call. That call takes `allowed`
 * once and goes on accepting while peers come, so a change made outside it
 * reached a peer that came in the same call too late, and that peer was
 * closed as another user's */
static void allow(unsigned uid)
{
	pthread_mutex_lock(&lock);
	allowed = uid;
	pthread_mutex_unlock(&lock);
}

/* The stand-in sppad: tools/sppad.c's loop, sppad's own sp_serve on the
 * check's socket; while not answering, nobody is taken */
static void *serve(void *fdp)
{
	const int fd = *(int *)fdp;

	while (serving) {
		struct pollfd p = { .fd = fd, .events = POLLIN };

		if (!answering) {
			usleep(20 * 1000);
			continue;
		}
		/* Asked again after the wait: a peer that came as it stopped
		 * answering stays waiting */
		if (poll(&p, 1, 20) <= 0 || !answering) continue;
		pthread_mutex_lock(&lock);
		sp_serve(fd, axes, allowed);
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

/* The files in folder `dir`, . and .. not counted */
static int files_in(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;

	if (!d) return -1;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
	closedir(d);
	return n;
}

/* `path`'s permission bits, -1 when it is not there (a link not followed) */
static int mode_of(const char *path)
{
	struct stat st;

	return lstat(path, &st) == 0 ? (int)(st.st_mode & 07777) : -1;
}

/* A stick's axis at rest at `centre` */
static void rest(sp_axis *a, int centre)
{
	int i;

	sp_axis_init(a);
	for (i = 0; i < SP_CENTRE_READS; i++) sp_axis_value(a, centre);
}

/* sppad's value for axis k at raw reading `raw` */
static int value(int k, int raw)
{
	int v;

	pthread_mutex_lock(&lock);
	v = sp_axis_value(&ax[k], raw);
	pthread_mutex_unlock(&lock);
	return v;
}

/* Each axis's two ends, raw, and its centre: a unit with every side
 * different, the long and short ones on both sticks and both axes */
static const int CENTRE[SP_AXES] = { 1946, 2040, 2036, 1934 };
static const int LOW[SP_AXES]    = { 1200, 1500, 1100, 1300 };   /* raw under the centre: reported + */
static const int HIGH[SP_AXES]   = { 2500, 2900, 2700, 2600 };   /* raw over it: reported - */

static unsigned long ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned long)t.tv_sec * 1000 + (unsigned long)t.tv_nsec / 1000000;
}

int main(void)
{
	pthread_t server;
	char dir[64], folder[96], dbpath[96], other[128], path[192];
	int fd, i, k, g[STICKCAL_DIRS], before[STICKCAL_DIRS], reach[2][4];
	db *d;

	/* Every file of the check in a folder of its own, closed to others */
	snprintf(dir, sizeof dir, "/tmp/stickcal-sppad-XXXXXX");
	if (!mkdtemp(dir)) { fprintf(stderr, "FAIL no folder for the check\n"); return 1; }
	snprintf(folder, sizeof folder, "%s/sppad", dir);
	snprintf(sock, sizeof sock, "%s/sppad.sock", folder);
	snprintf(dbpath, sizeof dbpath, "%s/stickcal.db", dir);
	setenv("ZYPEROS_SPPAD_SOCKET", sock, 1);
	allowed = (unsigned)geteuid();
	if (!(d = db_open(dbpath, DB_DEVICE))) { fprintf(stderr, "FAIL no database\n"); return 1; }

	/* No sppad: not here, nothing given */
	CHECK(!stickcal_here() && stickcal_apply(d) == 0 && stickcal_measure() == 0, "no sppad, and the sticks taken");

	/* Where the socket's folder goes: a link to a folder of the check's
	 * own, a file, refused, and nothing made in what the link names; a
	 * folder of this user's open to others, closed */
	snprintf(other, sizeof other, "%s/real", dir);
	snprintf(path, sizeof path, "%s/link", dir);
	CHECK(mkdir(other, 0700) == 0 && symlink(other, path) == 0, "no link for the check");
	snprintf(path, sizeof path, "%s/link/sppad.sock", dir);
	fd = sp_listen(path);
	CHECK(fd < 0 && files_in(other) == 0, "a socket made through a link where its folder goes");
	if (fd >= 0) close(fd);
	snprintf(path, sizeof path, "%s/file", dir);
	{
		FILE *f = fopen(path, "w");

		CHECK(f != NULL, "no file for the check");
		if (f) fclose(f);
	}
	snprintf(path, sizeof path, "%s/file/sppad.sock", dir);
	fd = sp_listen(path);
	CHECK(fd < 0, "a socket made where a file is its folder");
	if (fd >= 0) close(fd);
	snprintf(path, sizeof path, "%s/open", dir);
	CHECK(mkdir(path, 0700) == 0 && chmod(path, 0777) == 0, "no open folder for the check");
	snprintf(path, sizeof path, "%s/open/sppad.sock", dir);
	fd = sp_listen(path);
	snprintf(path, sizeof path, "%s/open", dir);
	CHECK(fd >= 0 && mode_of(path) == 0700, "a folder of this user's open to others left %o", mode_of(path));
	if (fd >= 0) close(fd);

	/* sppad up, its sticks at rest: its folder 0700 and the check's user's,
	 * the socket 0600 */
	for (k = 0; k < SP_AXES; k++) rest(&ax[k], CENTRE[k]);
	if ((fd = sp_listen(sock)) < 0) {
		fprintf(stderr, "FAIL no socket %s\n", sock);
		return 1;
	}
	{
		struct stat st;

		CHECK(lstat(folder, &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 07777) == 0700 &&
		      st.st_uid == geteuid(), "the socket's folder not 0700 and sppad's user's: %o", mode_of(folder));
		CHECK(lstat(sock, &st) == 0 && S_ISSOCK(st.st_mode) && (st.st_mode & 07777) == 0600,
		      "the socket not 0600: %o", mode_of(sock));
	}
	pthread_create(&server, NULL, serve, &fd);
	CHECK(stickcal_here(), "sppad there, and the sticks not said calibrated here");

	/* A peer of another user: closed unanswered, its command not done */
	allow((unsigned)geteuid() + 1);
	CHECK(stickcal_measure() == 0 && !stickcal_read(g), "another user's peer answered");
	CHECK(!ax[0].measure && !ax[3].measure, "another user's command done");
	allow((unsigned)geteuid());

	/* Before any calibration: learning, each way read as minus the gain its
	 * first reach comes to */
	CHECK(stickcal_read(before), "the gains of before not read");
	for (i = 0; i < STICKCAL_DIRS; i++) {
		const int first = SP_FIRST_REACH(CENTRE[i / 2]);

		CHECK(before[i] == -(SP_AXIS_MAX * 100 + first / 2) / first, "learning, %s read as %d",
		      stickcal_name(i), before[i]);
	}

	/* The measure: readings as they are; each axis to both ends, the
	 * furthest each way kept as the screen keeps them (stickcal_reaches:
	 * x neg, x pos, y neg, y pos) */
	CHECK(stickcal_measure() == STICKCAL_DIRS, "the measure not on");
	CHECK(ax[0].measure && ax[3].measure, "sppad not measuring");
	for (k = 0; k < SP_AXES; k++) {
		const int lo = value(k, HIGH[k]), hi = value(k, LOW[k]);

		CHECK(lo == CENTRE[k] - HIGH[k] && hi == CENTRE[k] - LOW[k],
		      "axis %d measured %d..%d, not the readings' distances %d..%d", k, lo, hi, CENTRE[k] - HIGH[k],
		      CENTRE[k] - LOW[k]);
		reach[k / 2][(k % 2) * 2] = -lo;
		reach[k / 2][(k % 2) * 2 + 1] = hi;
	}
	stickcal_keep(d, 0, reach[0]);
	stickcal_keep(d, 1, reach[1]);
	CHECK(stickcal_apply(d) == STICKCAL_DIRS, "the calibration not taken whole");
	CHECK(!ax[0].measure && !ax[3].measure, "the measure still on after the calibration");
	/* Each way to its own end: 99% of each way measured is the end that
	 * way, with that way's sign; 90% is short of it */
	for (k = 0; k < SP_AXES; k++) {
		const int up = CENTRE[k] + (HIGH[k] - CENTRE[k]) * 99 / 100, dn = CENTRE[k] - (CENTRE[k] - LOW[k]) * 99 / 100;
		const int up9 = CENTRE[k] + (HIGH[k] - CENTRE[k]) * 9 / 10, dn9 = CENTRE[k] - (CENTRE[k] - LOW[k]) * 9 / 10;
		int v;

		CHECK(value(k, up) == -STICKCAL_FULL, "%s at 99%%: %d, not the end", stickcal_name(k * 2), value(k, up));
		CHECK(value(k, dn) == STICKCAL_FULL, "%s at 99%%: %d, not the end", stickcal_name(k * 2 + 1), value(k, dn));
		v = value(k, up9);
		CHECK(v > -STICKCAL_FULL && v < -STICKCAL_FULL * 85 / 100, "%s at 90%%: %d", stickcal_name(k * 2), v);
		v = value(k, dn9);
		CHECK(v < STICKCAL_FULL && v > STICKCAL_FULL * 85 / 100, "%s at 90%%: %d", stickcal_name(k * 2 + 1), v);
	}
	CHECK(stickcal_read(g), "the calibration not read back");
	for (i = 0; i < STICKCAL_DIRS; i++)
		CHECK(g[i] == stickcal_gain(db_get_int(d, stickcal_key(i), 0)), "%s read back %d, not its kept reach's %d",
		      stickcal_name(i), g[i], stickcal_gain(db_get_int(d, stickcal_key(i), 0)));

	/* Try It's Y: the gains of before (learning again), and back */
	CHECK(stickcal_write(before) == STICKCAL_DIRS, "the gains of before not taken");
	for (k = 0; k < SP_AXES; k++)
		CHECK(!ax[k].gain[0] && !ax[k].gain[1], "axis %d not learning again after the gains of before", k);
	CHECK(stickcal_apply(d) == STICKCAL_DIRS, "the calibration not taken again");

	/* A cancel: read, measure, put back what was read; exactly that */
	CHECK(stickcal_read(g), "not read before a second measure");
	CHECK(stickcal_measure() == STICKCAL_DIRS, "the second measure not on");
	CHECK(stickcal_write(g) == STICKCAL_DIRS && !ax[0].measure, "a cancel not put back");
	{
		int now[STICKCAL_DIRS];

		CHECK(stickcal_read(now) && !memcmp(now, g, sizeof now), "a cancel put back other gains");
	}

	/* Reset: what is kept goes, every way learning */
	CHECK(stickcal_reset(d) == STICKCAL_DIRS && !stickcal_kept(d), "Reset not whole");
	for (k = 0; k < SP_AXES; k++) CHECK(!ax[k].gain[0] && !ax[k].gain[1], "axis %d not learning after Reset", k);
	CHECK(stickcal_apply(d) == 0, "nothing kept, and something given");

	/* A launcher that stopped in the middle of a measure, nothing kept: the
	 * next start's apply ends the measure, every way still learning */
	CHECK(stickcal_measure() == STICKCAL_DIRS && ax[0].measure, "the measure not on");
	CHECK(stickcal_apply(d) == 0, "nothing kept, and something given");
	for (k = 0; k < SP_AXES; k++)
		CHECK(!ax[k].measure && !ax[k].gain[0] && !ax[k].gain[1], "axis %d left measuring or not learning", k);

	/* sppad gone: its socket there, no answer; nothing taken, and the wait
	 * no longer than sppad_sticks.c's own (300 ms each) */
	answering = 0;
	{
		const unsigned long t0 = ms();

		CHECK(stickcal_here(), "the socket there, and not here");
		/* The measure last: done late, it would still be on below */
		CHECK(!stickcal_read(g) && stickcal_write(before) == 0 && stickcal_measure() == 0,
		      "sppad not answering, and something taken");
		CHECK(ms() - t0 < 1500, "three questions with no answer took %lu ms", ms() - t0);
	}

	/* sppad reading again: the three asked while it did not, their askers
	 * gone, not done; a new one answered */
	answering = 1;
	CHECK(stickcal_read(g), "sppad answering again, and not read");
	for (k = 0; k < SP_AXES; k++) CHECK(!ax[k].measure, "axis %d measuring for an asker gone", k);
	/* The askers left nothing of their own beside sppad's socket */
	CHECK(files_in(folder) == 1, "%d files beside sppad's socket", files_in(folder) - 1);

	serving = 0;
	pthread_join(server, NULL);
	close(fd);
	unlink(sock);   /* as sppad does as it ends, in its own folder */
	rmdir(folder);
	db_close(d);
	unlink(dbpath);
	snprintf(path, sizeof path, "%s-wal", dbpath);
	unlink(path);
	snprintf(path, sizeof path, "%s-shm", dbpath);
	unlink(path);
	snprintf(path, sizeof path, "%s/open/sppad.sock", dir);
	unlink(path);
	snprintf(path, sizeof path, "%s/open", dir);
	rmdir(path);
	snprintf(path, sizeof path, "%s/file", dir);
	unlink(path);
	snprintf(path, sizeof path, "%s/link", dir);
	unlink(path);
	rmdir(other);
	CHECK(rmdir(dir) == 0, "the check's folder not empty at the end");
	if (fails) {
		fprintf(stderr, "check-stickcal-sppad: %d failed\n", fails);
		return 1;
	}
	printf("check-stickcal-sppad: each direction kept, given and read back on its own way through sppad's "
	       "socket; the measure, a cancel, Try It, Reset, and sppad gone; the socket its user's alone (0700"
	       " folder, 0600 socket, another user's peer closed, a late command dropped)\n");
	return 0;
}
