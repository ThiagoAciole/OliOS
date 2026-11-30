/* SPDX-License-Identifier: GPL-3.0-only */
/* WiFi over the stock wpa_supplicant. See wifi.h for the position: none of
 * this is ZyperOS's own networking, it is a client of firmware that already
 * works.
 *
 * Everything runs through fork/execv rather than popen, and that is not
 * fastidiousness. An SSID is 32 arbitrary octets chosen by whoever owns the
 * access point, it arrives here from the air, and this process is root. A
 * network named `"; rm -rf / #` handed to a shell is a remote command
 * execution from anyone standing near the device. execv passes arguments as
 * a vector and never parses them, which removes the whole class rather than
 * escaping around it -- and it fixes the ordinary bugs too, since SSIDs with
 * spaces and quotes in them are common and legal.
 *
 * The passphrase still reaches wpa_cli as an argument, so it is briefly
 * visible in /proc/<pid>/cmdline. Closing that means speaking the control
 * protocol over its unix socket directly instead of shelling out at all.
 * Worth doing if this device ever runs anything untrusted; today the only
 * processes on it are the launcher, the emulator and plastron's own services,
 * and anything that could read that cmdline is already root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "spawn.h"
#include "wifi.h"

#ifdef __linux__

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define WPA_CLI  "/usr/sbin/wpa_cli"
#define WPA_SOCK "/var/run/wpa_supplicant"   /* wpa_supplicant's own default */
#define WLAN     "wlan0"

/* wpa_cli with the socket and interface always supplied, because forgetting
 * either makes it talk to a default path that does not exist here and fail in
 * a way that looks like "no wifi" rather than "wrong arguments". */
static int wpa(char *out, size_t cap, const char *a, const char *b,
               const char *c, const char *d)
{
	char *argv[10];
	int n = 0;

	argv[n++] = (char *)WPA_CLI;
	argv[n++] = (char *)"-p";
	argv[n++] = (char *)WPA_SOCK;
	argv[n++] = (char *)"-i";
	argv[n++] = (char *)WLAN;
	if (a) argv[n++] = (char *)a;
	if (b) argv[n++] = (char *)b;
	if (c) argv[n++] = (char *)c;
	if (d) argv[n++] = (char *)d;
	argv[n] = NULL;
	return spawn_capture(argv, out, cap, 0);
}

static bool wpa_ok(const char *a, const char *b, const char *c, const char *d)
{
	char out[128];
	return wpa(out, sizeof out, a, b, c, d) == 0 && strncmp(out, "OK", 2) == 0;
}

/* One value out of `key=value` output. */
static bool kv(const char *text, const char *key, char *out, int cap)
{
	size_t klen = strlen(key);
	const char *p = text;

	while (p && *p) {
		if (!strncmp(p, key, klen) && p[klen] == '=') {
			const char *v = p + klen + 1;
			const char *e = strchr(v, '\n');
			int n = e ? (int)(e - v) : (int)strlen(v);
			if (n >= cap) n = cap - 1;
			memcpy(out, v, (size_t)n);
			out[n] = '\0';
			return true;
		}
		p = strchr(p, '\n');
		if (p) p++;
	}
	return false;
}

bool wifi_up(void)
{
	char out[128];
	int i;

	if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
	    strstr(out, "PONG")) return true;

	{
		char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
		                 (char *)"start", NULL };
		spawn_capture(argv, NULL, 0, 0);
	}
	/* The stock start_service retries `ifconfig wlan0 up` five times with
	 * usleep 500000 between, so the socket is not there the instant this
	 * returns. Wait for the socket rather than for a guessed duration. */
	for (i = 0; i < 20; i++) {
		sleep(1);
		if (wpa(out, sizeof out, "ping", NULL, NULL, NULL) == 0 &&
		    strstr(out, "PONG")) return true;
	}
	return false;
}

void wifi_down(void)
{
	char *argv[] = { (char *)"/etc/init.d/wpa_supplicant",
	                 (char *)"stop", NULL };
	spawn_capture(argv, NULL, 0, 0);
}

/* Saved networks, so the list can say which ones are already known. */
static int known_ssids(char list[][WIFI_SSID_MAX], int max)
{
	char out[4096];
	char *line, *save;
	int n = 0;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return 0;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end;
		if (!tab) continue;                       /* the header has no tabs */
		if (!strncmp(line, "network id", 10)) continue;
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (n < max) snprintf(list[n++], WIFI_SSID_MAX, "%s", tab);
	}
	return n;
}

/* Parse a scan_results block. Split out so the blocking and non-blocking
 * entry points share one parser rather than drifting apart. Destroys `buf`. */
static int parse_results(char *buf, wifi_net *out, int max)
{
	char known[WIFI_MAX_NETS][WIFI_SSID_MAX];
	char *line, *save;
	int n = 0, nknown, i;

	nknown = known_ssids(known, WIFI_MAX_NETS);

	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *f[5], *p = line;
		int col = 0, sig;
		wifi_net e;

		if (!strncmp(line, "bssid", 5)) continue; /* header */
		/* bssid \t freq \t signal \t flags \t ssid, and the ssid is last
		 * because it may itself contain anything except a tab. */
		while (col < 5) {
			f[col++] = p;
			p = strchr(p, '\t');
			if (!p) break;
			*p++ = '\0';
		}
		if (col < 5) continue;                    /* hidden: no ssid column */
		if (!f[4][0]) continue;

		memset(&e, 0, sizeof e);
		snprintf(e.ssid, sizeof e.ssid, "%s", f[4]);
		sig = atoi(f[2]);
		e.signal = sig;
		e.secured = strstr(f[3], "WPA") || strstr(f[3], "WEP");
		for (i = 0; i < nknown; i++)
			if (!strcmp(known[i], e.ssid)) { e.known = true; break; }

		/* One row per SSID. An access point with two radios answers twice and
		 * a mesh answers once per node; showing the same name three times
		 * would be a list of hardware, not a list of networks. Strongest
		 * wins, because that is the one it will actually associate with. */
		for (i = 0; i < n; i++)
			if (!strcmp(out[i].ssid, e.ssid)) break;
		if (i < n) {
			if (e.signal > out[i].signal) out[i].signal = e.signal;
			continue;
		}
		if (n < max) out[n++] = e;
	}

	/* Strongest first. n is at most WIFI_MAX_NETS, so an insertion sort is
	 * the right amount of machinery. */
	for (i = 1; i < n; i++) {
		wifi_net t = out[i];
		int j = i - 1;
		while (j >= 0 && out[j].signal < t.signal) { out[j + 1] = out[j]; j--; }
		out[j + 1] = t;
	}
	return n;
}

/* The networks the supplicant already holds, with no scan and no radio time.
 * Instant, so a screen has something to show while a scan runs. Signal is 0 and
 * meaningless until the scan lands - a saved network is not necessarily in
 * range, and this deliberately does not pretend to know. */
int wifi_known(wifi_net *out, int max)
{
	char list[WIFI_MAX_NETS][WIFI_SSID_MAX];
	int n, i, k = 0;

	n = known_ssids(list, WIFI_MAX_NETS);
	for (i = 0; i < n && k < max; i++) {
		memset(&out[k], 0, sizeof out[k]);
		/* Bounded read, not just a bounded write. known_ssids terminates
		 * every row, but the compiler cannot see that and assumes the copy
		 * could run the whole 24 x 33 array. */
		snprintf(out[k].ssid, sizeof out[k].ssid, "%.*s",
		         (int)(WIFI_SSID_MAX - 1), list[i]);
		out[k].known = true;
		out[k].secured = true;    /* a saved network needed a key, or did not */
		k++;
	}
	return k;
}

/* A scan that does not block the caller.
 *
 * The settling rule is the same one wifi_scan has always used and it is not
 * negotiable: results fill in over several seconds and the WEAK entries arrive
 * last. Measured 2026-08-29, a flat 3-second wait returned one network where
 * the radio could see two, and the one it dropped was the weaker of the pair -
 * exactly the network somebody is squinting at the list for. Two identical
 * counts in a row means it has finished; a cap stops a radio that never settles
 * from scanning forever.
 *
 * What changed is only WHO waits. This holds the same state across calls and
 * does at most one scan_results per second, so a screen can poll it from the
 * frame it is already drawing instead of standing still for nine. */
static char g_scan[8192];
static int  g_scan_last, g_scan_stable, g_scan_ticks;
static bool g_scanning;
static time_t g_scan_next;

bool wifi_scan_start(void)
{
	char buf[512];

	if (wpa(buf, sizeof buf, "ping", NULL, NULL, NULL) != 0 ||
	    !strstr(buf, "PONG")) return false;
	wpa(buf, sizeof buf, "scan", NULL, NULL, NULL);
	g_scan[0] = '\0';
	g_scan_last = -1;
	g_scan_stable = 0;
	g_scan_ticks = 0;
	g_scan_next = time(NULL) + 1;
	g_scanning = true;
	return true;
}

/* 0 while running, 1 when results are ready to take, -1 if no scan is running.
 * Safe to call every frame: it does nothing until its next second is due. */
int wifi_scan_poll(void)
{
	const char *q;
	int c = 0;

	if (!g_scanning) return -1;
	if (time(NULL) < g_scan_next) return 0;
	g_scan_next = time(NULL) + 1;

	if (++g_scan_ticks >= 9) { g_scanning = false; return 1; }  /* cap */
	if (wpa(g_scan, sizeof g_scan, "scan_results", NULL, NULL, NULL) != 0)
		return 0;

	for (q = g_scan; *q; q++) if (*q == '\n') c++;
	if (c > 0 && c == g_scan_last) {
		if (++g_scan_stable >= 2) { g_scanning = false; return 1; }
	} else {
		g_scan_stable = 0;
		g_scan_last = c;
	}
	return 0;
}

int wifi_scan_take(wifi_net *out, int max)
{
	if (g_scan_last <= 0) return 0;           /* radio up, nothing heard */
	return parse_results(g_scan, out, max);
}

/* The blocking form, kept for the --wifi diagnostic where standing still is
 * exactly what is wanted. Built on the same three calls so there is one scan
 * implementation rather than two that can disagree. */
int wifi_scan(wifi_net *out, int max)
{
	if (!wifi_scan_start()) return -1;
	while (wifi_scan_poll() == 0) sleep(1);
	return wifi_scan_take(out, max);
}

/* Ask for a lease. The vendor's own invocation, from /etc/wifi/udhcpc_wlan0.
 *
 * Lifted out of wifi_connect because associating is not the only way to end up
 * associated: wpa_supplicant rejoins a saved network by itself the moment it
 * starts, and nothing was fetching an address for that.
 *
 * Fire and forget, NOT spawn_capture(), which waits, and this can take
 * `-t 5 -T 7` - thirty-five seconds - before -b gives up and backgrounds
 * itself. wifi_status is polled from the menu, so waiting there would stall
 * the shelf for half a minute on a network that is simply slow to answer.
 * Double-forked so the child is reparented to init and there is no zombie to
 * reap, because nothing here is going to come back and wait for it. */
static bool g_dhcp_asked;   /* a lease has been requested for this join */
/* When this association was first seen with no address (CLOCK_MONOTONIC ms),
 * 0 for not yet */
static long long g_bare_since;
/* How long an association may stay with no address before the launcher asks
 * for a lease itself. At a start, launch.sh's wifi_on (each device.sh) starts
 * a client within a second of the same COMPLETED: asking at once, both saw no
 * PID file and both started one (a Smart Pro's log, 2026-11-30, two leases
 * on wlan0 at 8.613 s). Its client's PID file is up long before this. */
#define DHCP_GRACE_MS 3000

static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#define DHCP_PID "/var/run/udhcpc.wlan0.pid"

/* The client already running for wlan0, from its PID file, or 0. */
static pid_t dhcp_running(void)
{
	char buf[16] = "";
	int fd = open(DHCP_PID, O_RDONLY);
	pid_t pid;

	if (fd < 0) return 0;
	if (read(fd, buf, sizeof buf - 1) < 0) buf[0] = '\0';
	close(fd);
	pid = (pid_t)atoi(buf);
	return pid > 0 && kill(pid, 0) == 0 ? pid : 0;
}

static void dhcp_start(void)
{
	pid_t pid;

	/* No -q: the client stays, and renews the lease before it runs out. With
	 * -q it took one address and left, so a session longer than the router's
	 * lease kept an address the router could hand to someone else. Staying
	 * means a second call finds it running: a new join gets a new lease by
	 * asking that one to renew now (SIGUSR1) rather than starting another.
	 * /etc/init.d/wpa_supplicant stops it with the radio. */
	pid = dhcp_running();
	if (pid) { kill(pid, SIGUSR1); return; }

	pid = fork();
	if (pid < 0) return;
	if (pid == 0) {
		if (fork() == 0) {
			char *argv[] = { (char *)"/sbin/udhcpc", (char *)"-i", (char *)WLAN,
			                 (char *)"-S", (char *)"-t", (char *)"5",
			                 (char *)"-T", (char *)"7", (char *)"-b",
			                 (char *)"-p", (char *)DHCP_PID, NULL };
			int null = open("/dev/null", O_RDWR);

			if (null >= 0) { dup2(null, 1); dup2(null, 2); }
			execv(argv[0], argv);
			_exit(127);
		}
		_exit(0);
	}
	waitpid(pid, NULL, 0);          /* the middle one, which exits at once */
}

/* The supplicant's control socket for wlan0. It is there while wpa_supplicant
 * runs and goes with it: wifi_down stops the service, and the socket is
 * removed. Asking for it is one stat, where asking wpa_cli is a fork out of
 * a 119 MB process that then fails - which, with the radio off on the Brick
 * (plat_has_wifi is always true there), the shelf's status corner did every
 * two seconds. */
static bool wpa_running(void)
{
	return access(WPA_SOCK "/" WLAN, F_OK) == 0;
}

wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	char out[2048], state[64];

	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';

	if (!wpa_running()) return WIFI_OFF;
	if (wpa(out, sizeof out, "status", NULL, NULL, NULL) != 0) return WIFI_OFF;
	if (!kv(out, "wpa_state", state, sizeof state)) return WIFI_OFF;

	if (ssid && ssid_cap) kv(out, "ssid", ssid, ssid_cap);
	if (ip && ip_cap) kv(out, "ip_address", ip, ip_cap);

	/* COMPLETED is associated, which is not the same as usable.
	 *
	 * wpa_supplicant rejoins a saved network on its own at startup, so the
	 * state reaches COMPLETED with no lease, no route and no udhcpc ever
	 * having run - and reporting that as CONNECTED put the SSID in the menu
	 * and lit up every row that needs the network. Over The Hare then opened
	 * and said "Wi-Fi went away", which is the one thing that had not
	 * happened. An association with no address is still connecting.
	 *
	 * And it will stay that way unless something asks: the only udhcpc call
	 * used to be inside wifi_connect, the path taken by choosing an SSID by
	 * hand. Asking here is what makes an auto-rejoin finish by itself. */
	if (!strcmp(state, "COMPLETED")) {
		char addr[64];

		if (kv(out, "ip_address", addr, sizeof addr) && addr[0]) {
			g_dhcp_asked = false;  /* armed again for the next association */
			g_bare_since = 0;
			return WIFI_CONNECTED;
		}
		/* Once per association, not once per poll: this is called from
		 * menu_build, and a udhcpc per frame would be a fork bomb wearing a
		 * status query's clothes. And not before DHCP_GRACE_MS, so a client
		 * someone else just started has written its PID file and
		 * dhcp_start finds it. */
		if (!g_bare_since) g_bare_since = mono_ms();
		if (!g_dhcp_asked && mono_ms() - g_bare_since >= DHCP_GRACE_MS) {
			g_dhcp_asked = true;
			dhcp_start();
		}
		return WIFI_CONNECTING;
	}
	g_dhcp_asked = false;              /* not associated: arm for the next one */
	g_bare_since = 0;
	if (!strcmp(state, "SCANNING") || !strcmp(state, "DISCONNECTED") ||
	    !strcmp(state, "INACTIVE"))   return WIFI_IDLE;
	return WIFI_CONNECTING;
}

bool wifi_signal_poll(char *out, int cap)
{
	if (!out || cap <= 0) return false;
	out[0] = '\0';
	return wpa_running() &&
	       wpa(out, (size_t)cap, "signal_poll", NULL, NULL, NULL) == 0;
}

/* The id wpa_supplicant already has for this SSID, or -1. */
static int saved_id(const char *ssid, char *out_id, size_t cap)
{
	char out[4096];
	char *line, *save;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return -1;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t'), *end;
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		snprintf(out_id, cap, "%.15s", line);
		return 0;
	}
	return -1;
}

bool wifi_connect(const char *ssid, const char *psk)
{
	char out[256], id[16], quoted[WIFI_SSID_MAX + 4], qpsk[80];
	bool reused = false;
	int i;

	if (!ssid || !*ssid) return false;
	if (!wifi_up()) return false;

	/* An already-saved network is joined by its id. Creating a second entry
	 * for it and handing that entry no passphrase produced a key_mgmt=NONE
	 * config - an OPEN network - pointed at a WPA2 access point, which cannot
	 * associate. That is what "connect to a saved network" did until
	 * 2026-08-29, and it failed every time. */
	if (psk && *psk) {
		/* A new passphrase for a known SSID replaces the old entry rather
		 * than sitting beside it, or the stale one competes to associate. */
		if (saved_id(ssid, id, sizeof id) == 0)
			wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	} else if (saved_id(ssid, id, sizeof id) == 0) {
		reused = true;
	}

	if (!reused && wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0)
		return false;
	if (!reused)
	{	/* the id is the last line, and there may be a status line above it */
		char *nl = strrchr(out, '\n');
		char *v = out;
		while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
		if (nl) v = nl + 1;
		snprintf(id, sizeof id, "%.15s", v);
	}
	if (!id[0] || id[0] < '0' || id[0] > '9') return false;

	/* wpa_supplicant wants the value quoted INSIDE the argument: the quotes
	 * are part of the config syntax, not shell quoting, and execv would never
	 * have stripped them anyway. */
	if (!reused) {
		snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
		if (!wpa_ok("set_network", id, "ssid", quoted)) goto fail;

		if (psk && *psk) {
			snprintf(qpsk, sizeof qpsk, "\"%s\"", psk);
			if (!wpa_ok("set_network", id, "psk", qpsk)) goto fail;
		} else {
			/* Genuinely open, and only because the scan said so. */
			if (!wpa_ok("set_network", id, "key_mgmt", "NONE")) goto fail;
		}
	}

	if (!wpa_ok("enable_network", id, NULL, NULL)) goto fail;
	if (!wpa_ok("select_network", id, NULL, NULL)) goto fail;

	/* Association is not instant and a wrong passphrase looks exactly like a
	 * slow one until the supplicant gives up, so this waits rather than
	 * reporting a success the moment the command was accepted. */
	for (i = 0; i < 20; i++) {
		sleep(1);
		if (wifi_status(NULL, 0, NULL, 0) == WIFI_CONNECTED) break;
	}
	if (wifi_status(NULL, 0, NULL, 0) != WIFI_CONNECTED) goto fail;

	/* Only now is the credential worth keeping. Saving before association
	 * would fill the config with passwords that never worked. */
	wpa(out, sizeof out, "save_config", NULL, NULL, NULL);

	dhcp_start();
	return true;

fail:
	/* select_network disables every OTHER network, so a failed attempt used
	 * to leave the whole saved list switched off - one bad try and the device
	 * never rejoined anything again, silently, with wpa_state sitting at
	 * INACTIVE and the saved entry marked [DISABLED]. Put them back. */
	if (!reused) wpa(out, sizeof out, "remove_network", id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	return false;
}

bool wifi_forget(const char *ssid)
{
	char out[4096];
	char *line, *save;
	bool hit = false;

	if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) != 0) return false;
	for (line = strtok_r(out, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *tab = strchr(line, '\t');
		char *end, id[16];
		if (!tab || !strncmp(line, "network id", 10)) continue;
		*tab = '\0';
		snprintf(id, sizeof id, "%.15s", line);
		end = strchr(++tab, '\t');
		if (end) *end = '\0';
		if (strcmp(tab, ssid)) continue;
		if (wpa_ok("remove_network", id, NULL, NULL)) hit = true;
	}
	if (hit) {
		char tmp[128];
		wpa(tmp, sizeof tmp, "save_config", NULL, NULL, NULL);
	}
	return hit;
}

/* ---- a network for a while (the Link Cable) -------------------------------- */

static char g_temp_id[16];
static bool g_temp_was_off, g_temp_leased;

/* A new lease now, for the network the radio is on: the one udhcpc holds
 * is the last network's, and a renew would ask that network's server. Its
 * release and then its renew start it over (busybox udhcpc: SIGUSR2,
 * SIGUSR1); with none running, one. */
static void dhcp_again(void)
{
	pid_t pid = dhcp_running();

	if (!pid) { dhcp_start(); return; }
	kill(pid, SIGUSR2);
	kill(pid, SIGUSR1);
}

bool wifi_join_temp(const char *ssid, const char *psk)
{
	char out[256], quoted[WIFI_SSID_MAX + 4], qpsk[80];
	char *nl, *v;

	if (!ssid || !*ssid || g_temp_id[0]) return false;
	g_temp_was_off = !wpa_running();
	if (!wifi_up()) return false;
	if (wpa(out, sizeof out, "add_network", NULL, NULL, NULL) != 0) return false;
	/* the id is the last line, and there may be a status line above it */
	nl = strrchr(out, '\n');
	while (nl && (nl == out || nl[1] == '\0')) { *nl = '\0'; nl = strrchr(out, '\n'); }
	v = nl ? nl + 1 : out;
	if (*v < '0' || *v > '9') return false;
	snprintf(g_temp_id, sizeof g_temp_id, "%.15s", v);
	snprintf(quoted, sizeof quoted, "\"%s\"", ssid);
	if (!wpa_ok("set_network", g_temp_id, "ssid", quoted)) goto fail;
	if (psk && *psk) {
		snprintf(qpsk, sizeof qpsk, "\"%s\"", psk);
		if (!wpa_ok("set_network", g_temp_id, "psk", qpsk)) goto fail;
	} else if (!wpa_ok("set_network", g_temp_id, "key_mgmt", "NONE")) {
		goto fail;
	}
	/* select_network disables every other network in the running
	 * supplicant (not in its file, which is never saved here):
	 * wifi_join_temp_end enables them again */
	if (!wpa_ok("select_network", g_temp_id, NULL, NULL)) goto fail;
	g_temp_leased = false;
	return true;

fail:
	wpa(out, sizeof out, "remove_network", g_temp_id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	g_temp_id[0] = '\0';
	return false;
}

int wifi_join_temp_poll(char *ip, int n)
{
	char addr[32] = "";

	if (!g_temp_id[0]) return -1;
	if (wifi_status(NULL, 0, addr, sizeof addr) != WIFI_CONNECTED) return 0;
	/* Joined: a lease from its server, asked for once; the address the
	 * last network gave is not one on this network */
	if (!g_temp_leased) {
		g_temp_leased = true;
		dhcp_again();
		return 0;
	}
	if (!addr[0] || !strncmp(addr, "169.254.", 8)) return 0;
	if (ip && n > 0) snprintf(ip, (size_t)n, "%s", addr);
	return 1;
}

void wifi_join_temp_end(void)
{
	char out[256];

	if (!g_temp_id[0]) return;
	wpa(out, sizeof out, "remove_network", g_temp_id, NULL, NULL);
	wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
	g_temp_id[0] = '\0';
	if (g_temp_was_off) {
		wifi_down();
		return;
	}
	/* Back to a saved network, as the supplicant picks one, and a lease
	 * from it once it is on */
	wpa(out, sizeof out, "reassociate", NULL, NULL, NULL);
	dhcp_again();
}

#else  /* host build: no radio, and the shelf still has to run */

bool wifi_up(void) { return false; }
void wifi_down(void) { }
int wifi_scan(wifi_net *out, int max) { (void)out; (void)max; return -1; }
int wifi_known(wifi_net *out, int max) { (void)out; (void)max; return 0; }
bool wifi_scan_start(void) { return false; }
int wifi_scan_poll(void) { return -1; }
int wifi_scan_take(wifi_net *out, int max) { (void)out; (void)max; return 0; }
bool wifi_connect(const char *ssid, const char *psk)
{
	(void)ssid; (void)psk; return false;
}
wifi_state wifi_status(char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	if (ssid && ssid_cap) ssid[0] = '\0';
	if (ip && ip_cap) ip[0] = '\0';
	return WIFI_OFF;
}
bool wifi_forget(const char *ssid) { (void)ssid; return false; }
bool wifi_join_temp(const char *ssid, const char *psk) { (void)ssid; (void)psk; return false; }
int  wifi_join_temp_poll(char *ip, int n) { (void)ip; (void)n; return -1; }
void wifi_join_temp_end(void) { }
bool wifi_signal_poll(char *out, int cap)
{
	if (out && cap > 0) out[0] = '\0';
	return false;
}

#endif
