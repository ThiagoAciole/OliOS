/* SPDX-License-Identifier: GPL-3.0-only */
/* Two Gambatte cores linked over loopback, on a computer: the Link Cable's
 * core side (src/link.h, mk/patches/gambatte-link.patch) without two
 * handhelds.
 *
 *     cc -O2 -o gblink-loopback tools/gblink-loopback.c -Idiatom/src -ldl -lpthread
 *     ./gblink-loopback path/to/gambatte_libretro.{so,dylib}
 *
 * The core is the pinned gambatte-libretro with the patch, built for the
 * computer (`make platform=osx` or `platform=unix` in its tree). Two
 * processes each load it with a ROM made here, a few bytes of Game Boy code:
 * the server's game clocks a byte out every transfer (the master, internal
 * clock) and counts, the client's waits for one (the slave, external clock)
 * and counts, each keeping what it got at $C000 and its count at $C001. The
 * core options are the ones the launcher sends (link_opt_lines): the
 * server's "Network Server", the client's "Network Client", the digits of
 * 127.0.0.1, and gambatte_gb_link_pause enabled (both say "pause"). Each
 * side answers the core's hold (RETRO_ENVIRONMENT_PRIVATE | 0x5A4C) as
 * Diatom does: the game held until the link's socket has something.
 *
 *   A   both run: the client's count goes up (bytes cross the link) and the
 *       server's last byte is one the client sent
 *   H1  the client pauses (its menu: retro_zyperos_link_pause, no frames)
 *       in the middle of a transfer, the server's request waiting on its
 *       socket unanswered: its HOLD reaches the server waiting for that
 *       answer, which is held within half a second, and goes on within half
 *       a second of the client's GO; no new connection, and no byte of
 *       either game moved (HOLD and GO never read as a game's)
 *   H2  the server pauses: the client, whose game waits on the link, is
 *       held and goes on the same way
 *   H3  the server's gambatte_gb_link_pause off (an older ZyperOS on the
 *       other end): its pause sends nothing, and the client is never held
 *   B   the client is stopped (SIGSTOP), as a handheld gone out of range:
 *       the server's game waits for it in its read, past the ten seconds
 *       the patch used to give up after, until its socket is cut as its
 *       launcher cuts it (src/linknet.c's SOCK_DESTROY; here shutdown(),
 *       the same for the read), and runs on within half a second of the cut
 *   C   the client goes on (SIGCONT): the link comes back by itself
 *   D   the client unloads its game: the server reads 0xFF (a cable out) at
 *       once, with no frame longer than a second
 *
 * Exit 0 when every phase holds. make check-gblink runs it once
 * tools/gblink-core.sh has built the core for the computer (the release
 * does not), and skips without it. */
#include <arpa/inet.h>
#include <dlfcn.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "libretro.h"

static const char *g_role;          /* "server" or "client" */
static bool g_server;
static const char *g_opts[20][2];
static int g_nopts;
static bool g_update;               /* an option changed: said once */
static int g_port;                  /* the game's */
static long long g_t0;

/* The core's hold (mk/patches/gambatte-link.patch, Diatom's link_hold) */
#define ENV_LINK_HOLD (RETRO_ENVIRONMENT_PRIVATE | 0x5A4C)
struct link_hold {
	int fd;
	int result;
};

/* The timeline, in ms from the start */
#define T_H1_PAUSE   4500   /* the client pauses, mid-transfer */
#define T_H1_GO      6500
#define T_H2_PAUSE   9500   /* the server pauses */
#define T_H2_GO     11000
#define T_H3_OFF    13500   /* the server's gambatte_gb_link_pause off */
#define T_H3_PAUSE  15500
#define T_H3_GO     17000
#define T_B_STOP    20000   /* the client stopped */
#define T_B_CUT     31500   /* the server's socket cut, as its launcher cuts it */
#define T_B_CONT    32000
#define T_D_UNLOAD  39000   /* the client's game unloaded */
#define T_END_C     41000
#define T_END_S     43000

/* What each process saw, in memory both share; [0] the server's, [1] the
 * client's */
typedef struct {
	long long pause_at[2], go_at[2];   /* its own pause (H1 the client's, H2 the server's) */
	long long hold_in[2], hold_out[2]; /* its first hold */
	int holds[2];                      /* its holds, all */
	int holds_h3;                      /* the client's, while the server is paused in H3 */
	int waiting;                       /* bytes on the client's socket as it paused (H1) */
	int conns[2], conns_h2[2];         /* connections made, all and by H3's start */
	long long cut_at;                  /* the server's socket cut (B) */
} shared;
static shared *g_sh;

static int me(void) { return g_server ? 0 : 1; }

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* The core's lines about the link, and its connections counted. Gambatte
 * says each as "[Gambatte] %s", so they are read made. */
static void core_log(enum retro_log_level level, const char *fmt, ...)
{
	char line[600];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (strstr(line, "connected to")) g_sh->conns[me()]++;
	if (level < RETRO_LOG_INFO) return;
	if (!strstr(line, "GameLink") && !strstr(line, "socket") && !strstr(line, "server")) return;
	fprintf(stderr, "  [%s core %5lld] %s", g_role, now_ms() - g_t0, line);
}

static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;
		int i;

		for (i = 0; i < g_nopts; i++)
			if (!strcmp(v->key, g_opts[i][0])) { v->value = g_opts[i][1]; return true; }
		v->value = NULL;
		return false;
	}
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = core_log;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool *)data = true;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = g_update;
		g_update = false;
		return true;
	case ENV_LINK_HOLD: {
		/* As Diatom's: held until the link has something (GO, or its
		 * end), then on */
		struct link_hold *lh = data;
		struct pollfd p;
		long long in = now_ms() - g_t0, out;

		p.fd = lh->fd;
		p.events = POLLIN;
		p.revents = 0;
		g_sh->holds[me()]++;
		if (!g_server && in >= T_H3_PAUSE && in < T_H3_GO + 500) g_sh->holds_h3++;
		printf("%s %5lld held: the other game paused\n", g_role, in);
		poll(&p, 1, 20000);
		out = now_ms() - g_t0;
		if (!g_sh->hold_in[me()]) {
			g_sh->hold_in[me()] = in;
			g_sh->hold_out[me()] = out;
		}
		printf("%s %5lld goes on\n", g_role, out);
		lh->result = 1;
		return true;
	}
	default:
		return false;
	}
}

/* The core's link socket: the connected one on the game's port */
static int link_fd(void)
{
	int fd;

	for (fd = 3; fd < 256; fd++) {
		struct sockaddr_in a, b;
		socklen_t al = sizeof a, bl = sizeof b;

		if (getsockname(fd, (struct sockaddr *)&a, &al) < 0 || a.sin_family != AF_INET) continue;
		if (getpeername(fd, (struct sockaddr *)&b, &bl) < 0) continue;
		if (ntohs(a.sin_port) == g_port || ntohs(b.sin_port) == g_port) return fd;
	}
	return -1;
}

/* B: the server's launcher cuts its core's socket as the link is lost
 * (src/link.c's lost(), src/linknet.c): from a thread of its own, the game's
 * blocked in its read */
static void *cut_later(void *arg)
{
	long long t;
	int fd;

	(void)arg;
	while ((t = now_ms() - g_t0) < T_B_CUT) usleep(20000);
	fd = link_fd();
	if (fd >= 0 && shutdown(fd, SHUT_RDWR) == 0) g_sh->cut_at = now_ms() - g_t0;
	printf("------ %5lld the server's link cut (%s)\n", now_ms() - g_t0,
	       fd >= 0 ? "its socket" : "no socket found");
	return NULL;
}

static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)d; (void)w; (void)h; (void)p; }
static void sample(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t batch(const int16_t *d, size_t f) { (void)d; return f; }
static void poll_in(void) { }
static int16_t state(unsigned p, unsigned d, unsigned i, unsigned id) { (void)p; (void)d; (void)i; (void)id; return 0; }

/* The game: a byte out and one in on every transfer, its count at $C001 and
 * what came in at $C000. `master` clocks (SC 0x81) from 0; the other waits
 * (SC 0x80), counting from 0x80. */
static void make_rom(unsigned char *rom, size_t n, bool master)
{
	static const unsigned char code[] = {
		0xF3,                   /* 150 di */
		0x31, 0xFE, 0xFF,       /* 151 ld sp,$FFFE */
		0x06, 0x00,             /* 154 ld b,start */
		0x04,                   /* 156 loop: inc b */
		0x78,                   /* 157 ld a,b */
		0xE0, 0x01,             /* 158 ldh (SB),a */
		0x3E, 0x81,             /* 15A ld a,SC */
		0xE0, 0x02,             /* 15C ldh (SC),a */
		0xF0, 0x02,             /* 15E wait: ldh a,(SC) */
		0xCB, 0x7F,             /* 160 bit 7,a */
		0x20, 0xFA,             /* 162 jr nz,wait */
		0xF0, 0x01,             /* 164 ldh a,(SB) */
		0xEA, 0x00, 0xC0,       /* 166 ld ($C000),a */
		0x78,                   /* 169 ld a,b */
		0xEA, 0x01, 0xC0,       /* 16A ld ($C001),a */
		0x18, 0xE7,             /* 16D jr loop */
	};
	unsigned char x = 0;
	int i;

	memset(rom, 0, n);
	rom[0x100] = 0x00; rom[0x101] = 0xC3; rom[0x102] = 0x50; rom[0x103] = 0x01;
	memcpy(rom + 0x134, "LINKTEST", 8);
	memcpy(rom + 0x150, code, sizeof code);
	rom[0x150 + 5] = master ? 0x00 : 0x80;
	rom[0x150 + 11] = master ? 0x81 : 0x80;
	for (i = 0x134; i <= 0x14C; i++) x = (unsigned char)(x - rom[i] - 1);
	rom[0x14D] = x;
}

/* One side: load, then frames until `end_ms` after the start, a line a
 * second (time, frames, longest frame, count, last byte in), pausing and
 * going on as the timeline says, unloading the game at `unload_ms` if not 0
 * and running on after */
static int side(const char *core, bool server, long long t0, long long unload_ms, long long end_ms)
{
	static unsigned char rom[0x8000];
	void *h = dlopen(core, RTLD_NOW | RTLD_LOCAL);
	void (*set_env)(retro_environment_t), (*set_video)(retro_video_refresh_t);
	void (*set_sample)(retro_audio_sample_t), (*set_batch)(retro_audio_sample_batch_t);
	void (*set_poll)(retro_input_poll_t), (*set_state)(retro_input_state_t);
	void (*init)(void), (*run)(void), (*unload)(void), (*link_pause)(bool);
	bool (*load)(const struct retro_game_info *);
	void *(*mem)(unsigned);
	struct retro_game_info gi;
	long long next = t0 + 1000, longest = 0, worst_d = 0, b_long = 0, b_end = 0;
	unsigned long frames = 0, frames_after_b = 0;
	bool unloaded = false, paused = false, h1 = false, h2 = false, h3_off = false, h3 = false;
	pthread_t cutter;
	/* A stretch of the link holds when what came in, less this side's
	 * count, stays the same from one sample to the next: both games count
	 * one a transfer, so a byte lost, garbled or made up moves it */
	int same_a = 0, same_h1 = 0, same_h2 = 0, same_h3 = 0, same_c = 0, last_diff = -1;
	int d_a = -1, d_h1 = -1, d_h2 = -1, ff_after_d = 0, samples_d = 0;

	if (!h) { fprintf(stderr, "%s\n", dlerror()); return 2; }
	*(void **)&set_env = dlsym(h, "retro_set_environment");
	*(void **)&set_video = dlsym(h, "retro_set_video_refresh");
	*(void **)&set_sample = dlsym(h, "retro_set_audio_sample");
	*(void **)&set_batch = dlsym(h, "retro_set_audio_sample_batch");
	*(void **)&set_poll = dlsym(h, "retro_set_input_poll");
	*(void **)&set_state = dlsym(h, "retro_set_input_state");
	*(void **)&init = dlsym(h, "retro_init");
	*(void **)&run = dlsym(h, "retro_run");
	*(void **)&unload = dlsym(h, "retro_unload_game");
	*(void **)&load = dlsym(h, "retro_load_game");
	*(void **)&mem = dlsym(h, "retro_get_memory_data");
	*(void **)&link_pause = dlsym(h, "retro_zyperos_link_pause");
	if (!link_pause) {
		printf("%s: FAIL the core has no retro_zyperos_link_pause (a menu on one pauses nothing)\n", g_role);
		return 1;
	}
	set_env(env);
	init();
	set_video(video); set_sample(sample); set_batch(batch); set_poll(poll_in); set_state(state);
	make_rom(rom, sizeof rom, server);
	memset(&gi, 0, sizeof gi);
	gi.path = "linktest.gb";
	gi.data = rom;
	gi.size = sizeof rom;
	if (!load(&gi)) { fprintf(stderr, "%s: load failed\n", g_role); return 2; }
	if (server) pthread_create(&cutter, NULL, cut_later, NULL);
	for (;;) {
		long long a = now_ms(), took, t = a - t0;
		const unsigned char *wram;

		if (t >= end_ms) break;
		if (unload_ms && !unloaded && t >= unload_ms) {
			unload();
			unloaded = true;
			printf("%s %5lld unloaded\n", g_role, t);
			fflush(stdout);
		}
		/* H1: the client's menu, opened while the server's request waits
		 * on its socket unanswered (the server blocked for the answer) */
		if (!server && !h1 && t >= T_H1_PAUSE) {
			int fd = link_fd(), avail = 0;
			long long w0 = now_ms();

			while (fd >= 0 && now_ms() - w0 < 1000 &&
			       (ioctl(fd, FIONREAD, &avail) < 0 || avail < 2))
				usleep(200);
			g_sh->waiting = avail;
			link_pause(true);
			paused = h1 = true;
			g_sh->pause_at[1] = now_ms() - t0;
			printf("%s %5lld paused (its menu), %d bytes of a transfer waiting\n", g_role,
			       g_sh->pause_at[1], avail);
		}
		if (!server && paused && t >= T_H1_GO) {
			link_pause(false);
			paused = false;
			g_sh->go_at[1] = now_ms() - t0;
			printf("%s %5lld goes on\n", g_role, g_sh->go_at[1]);
		}
		/* H2 and H3: the server's menu; before H3, its option off */
		if (server && !h2 && t >= T_H2_PAUSE) {
			link_pause(true);
			paused = h2 = true;
			g_sh->pause_at[0] = now_ms() - t0;
			printf("%s %5lld paused (its menu)\n", g_role, g_sh->pause_at[0]);
		}
		if (server && !h3_off && t >= T_H3_OFF) {
			int i;

			for (i = 0; i < g_nopts; i++)
				if (!strcmp(g_opts[i][0], "gambatte_gb_link_pause")) g_opts[i][1] = "disabled";
			g_update = h3_off = true;
			printf("%s %5lld gambatte_gb_link_pause disabled (an older ZyperOS on the other end)\n",
			       g_role, t);
		}
		if (server && !h3 && t >= T_H3_PAUSE) {
			link_pause(true);
			paused = h3 = true;
			printf("%s %5lld paused (its menu), HOLD not said\n", g_role, t);
		}
		if (server && paused && ((h2 && !h3_off && t >= T_H2_GO) || (h3 && t >= T_H3_GO))) {
			link_pause(false);
			paused = false;
			if (!g_sh->go_at[0]) g_sh->go_at[0] = now_ms() - t0;
			printf("%s %5lld goes on\n", g_role, now_ms() - t0);
		}
		if (t >= T_H3_OFF && !g_sh->conns_h2[me()]) g_sh->conns_h2[me()] = g_sh->conns[me()];
		if (!unloaded && !paused) {
			run();
			frames++;
		}
		took = now_ms() - a;
		if (took > longest) longest = took;
		/* B: the server's frame that waited for the stopped client */
		if (server && took > 5000 && t >= T_B_STOP - 1000 && t < T_B_CONT) {
			b_long = took;
			b_end = now_ms() - t0;
		}
		usleep(4000);
		if (now_ms() >= next) {
			wram = unloaded ? NULL : mem(RETRO_MEMORY_SYSTEM_RAM);
			{
				long long st = now_ms() - t0;
				int diff = wram ? (wram[0] - wram[1]) & 0xFF : -1;

				printf("%s %5lld frames=%lu longest=%lld count=%u in=0x%02X\n", g_role, st,
				       frames, longest, wram ? wram[1] : 0, wram ? wram[0] : 0);
				if (wram && wram[0] != 0xFF && diff == last_diff) {
					if (st >= 1500 && st < T_H1_PAUSE) { same_a++; d_a = diff; }
					if (st >= T_H1_GO + 1000 && st < T_H2_PAUSE) { same_h1++; d_h1 = diff; }
					if (st >= T_H2_GO + 1000 && st < T_H3_OFF) { same_h2++; d_h2 = diff; }
					if (st >= T_H3_GO + 1000 && st < T_B_STOP) same_h3++;
					if (st >= T_B_CONT + 2000 && st < T_D_UNLOAD) same_c++;
				}
				last_diff = wram && wram[0] != 0xFF ? diff : -1;
				if (st >= T_B_CONT) frames_after_b = frames;
				if (server && st >= T_D_UNLOAD + 1000) {
					samples_d++;
					if (wram && wram[0] == 0xFF) ff_after_d++;
					if (longest > worst_d) worst_d = longest;
				}
			}
			fflush(stdout);
			next += 1000;
			longest = 0;
		}
	}
	if (server) pthread_join(cutter, NULL);
	{
		/* Each phase's steady stretch, and the same difference as A's
		 * after each hold: no byte of the game's moved by HOLD or GO */
		bool ok_a = same_a >= 1;
		bool ok_h = same_h1 >= 1 && same_h2 >= 1 && d_h1 == d_a && d_h2 == d_a && same_h3 >= 1;
		bool ok_b = !server || (b_long >= 10500 && g_sh->cut_at > 0 &&
		                        b_end >= g_sh->cut_at && b_end <= g_sh->cut_at + 500 &&
		                        frames_after_b > 0);
		bool ok_c = same_c >= 3;
		bool ok_d = !server || (samples_d >= 2 && ff_after_d == samples_d && worst_d <= 1000);

		char b[96];

		if (server)
			snprintf(b, sizeof b, "B %s (a frame of %lld ms ending %lld ms after the cut)",
			         ok_b ? "ok" : "FAIL", b_long, g_sh->cut_at ? b_end - g_sh->cut_at : -1);
		else
			snprintf(b, sizeof b, "B stopped");
		printf("%s: A %s (%d steady)  holds %s (steady %d/%d/%d, difference %d %d %d)  %s  C %s (%d steady)  D %s\n",
		       g_role, ok_a ? "ok" : "FAIL", same_a, ok_h ? "ok" : "FAIL", same_h1, same_h2, same_h3,
		       d_a, d_h1, d_h2, b, ok_c ? "ok" : "FAIL", same_c, server ? (ok_d ? "ok" : "FAIL") : "unloaded");
		return ok_a && ok_h && ok_b && ok_c && ok_d ? 0 : 1;
	}
}

/* The holds, from what both sides saw: each side held once, by the other's
 * pause, within half a second of its HOLD and of its GO; the H1 HOLD came
 * in the middle of a transfer; no new connection through H1 and H2; and no
 * hold with the server's option off */
static bool holds_ok(void)
{
	const shared *x = g_sh;
	bool mid = x->waiting >= 2;
	bool s_held = x->holds[0] == 1 && x->hold_in[0] >= x->pause_at[1] && x->hold_in[0] <= x->pause_at[1] + 500 &&
	              x->hold_out[0] >= x->go_at[1] && x->hold_out[0] <= x->go_at[1] + 500;
	bool c_held = x->holds[1] == 1 && x->hold_in[1] >= x->pause_at[0] && x->hold_in[1] <= x->pause_at[0] + 500 &&
	              x->hold_out[1] >= x->go_at[0] && x->hold_out[1] <= x->go_at[0] + 500;
	bool same_conn = x->conns_h2[0] == 1 && x->conns_h2[1] == 1;
	bool off = x->holds_h3 == 0;

	printf("H1 %s: the client paused at %lld with %d bytes of a transfer waiting; the server held %lld to %lld "
	       "(the client's GO at %lld)\n", mid && s_held ? "ok" : "FAIL", x->pause_at[1], x->waiting,
	       x->hold_in[0], x->hold_out[0], x->go_at[1]);
	printf("H2 %s: the server paused at %lld; the client held %lld to %lld (the server's GO at %lld)\n",
	       c_held ? "ok" : "FAIL", x->pause_at[0], x->hold_in[1], x->hold_out[1], x->go_at[0]);
	printf("connections %s: %d and %d by H3 (one each: no new one for a hold)\n",
	       same_conn ? "ok" : "FAIL", x->conns_h2[0], x->conns_h2[1]);
	printf("H3 %s: the client held %d times while the server, its option off, was paused (holds: server %d, client %d)\n",
	       off ? "ok" : "FAIL", x->holds_h3, x->holds[0], x->holds[1]);
	return mid && s_held && c_held && same_conn && off;
}

/* A game port free on 127.0.0.1 now, for this run's server: one of the 21
 * Gambatte offers (56400 to 56420, its option's values), tried from a
 * random one on. Gambatte's server listens on the port it is given and
 * says none back, so it is found first. Two runs at once (two worktrees'
 * gates) do not share one: with 56400 for both, one run's client met the
 * other's server. */
static const char *free_port(void)
{
	static char port[8] = "56400";
	int first = (int)(getpid() % 21), i;

	for (i = 0; i < 21; i++) {
		struct sockaddr_in a;
		int p = 56400 + (first + i) % 21, s = socket(AF_INET, SOCK_STREAM, 0), ok;

		if (s < 0) break;
		memset(&a, 0, sizeof a);
		a.sin_family = AF_INET;
		a.sin_port = htons((unsigned short)p);
		a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		ok = bind(s, (struct sockaddr *)&a, sizeof a) == 0;
		close(s);
		if (ok) {
			snprintf(port, sizeof port, "%d", p);
			break;
		}
	}
	return port;
}

int main(int argc, char **argv)
{
	static const char *digits[12] = { "1", "2", "7", "0", "0", "0", "0", "0", "0", "0", "0", "1" };
	static char keys[12][48];
	long long t0;
	pid_t client;
	int i, st;

	if (argc < 2) {
		fprintf(stderr, "usage: %s gambatte_libretro.so\n", argv[0]);
		return 2;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_sh = mmap(NULL, sizeof *g_sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
	if (g_sh == MAP_FAILED) { perror("mmap"); return 2; }
	memset(g_sh, 0, sizeof *g_sh);
	g_opts[g_nopts][0] = "gambatte_gb_link_network_port"; g_opts[g_nopts++][1] = free_port();
	g_port = atoi(g_opts[0][1]);
	for (i = 0; i < 12; i++) {
		snprintf(keys[i], sizeof keys[i], "gambatte_gb_link_network_server_ip_%d", i + 1);
		g_opts[g_nopts][0] = keys[i];
		g_opts[g_nopts++][1] = digits[i];
	}
	/* Both launchers said "pause" (src/link.c): HOLD and GO said */
	g_opts[g_nopts][0] = "gambatte_gb_link_pause"; g_opts[g_nopts++][1] = "enabled";
	g_opts[g_nopts][0] = "gambatte_gb_link_mode";
	t0 = g_t0 = now_ms();
	client = fork();
	if (client == 0) {
		g_role = "client";
		g_opts[g_nopts++][1] = "Network Client";
		usleep(300000);               /* the server listens first, as the host does */
		/* A to C, then D: the client's game unloads */
		_exit(side(argv[1], false, t0, T_D_UNLOAD, T_END_C));
	}
	g_role = "server";
	g_server = true;
	g_opts[g_nopts++][1] = "Network Server";
	if (fork() == 0) {
		/* B: the client stopped, then on again after the cut */
		usleep(T_B_STOP * 1000);
		kill(client, SIGSTOP);
		printf("------ %5lld client stopped\n", now_ms() - t0);
		usleep((T_B_CONT - T_B_STOP) * 1000);
		kill(client, SIGCONT);
		printf("------ %5lld client on again\n", now_ms() - t0);
		_exit(0);
	}
	st = side(argv[1], true, t0, 0, T_END_S);
	{
		int cst = 0;

		waitpid(client, &cst, 0);
		wait(NULL);
		if (!WIFEXITED(cst) || WEXITSTATUS(cst)) st = 1;
	}
	if (!holds_ok()) st = 1;
	printf("gblink-loopback: %s\n", st ? "FAILED" : "every phase holds");
	return st;
}
