#!/bin/sh
# The R36S's plastron board holds the hardware facts its own firmware proves
# (docs/devices/r36s.md, "The hardware"), which nothing on this Mac can try
# on the unit. Each line below is read from the files as they are: ZyperOS's
# device tree (rk3326-gameconsole-r36s-zyperos.dts, ROCKNIX's beside it), its
# overlay and its launcher file.
set -u
cd "$(dirname "$0")/.."
B=plastron/buildroot/board/r36s
Z=$B/dts/rk3326-gameconsole-r36s-zyperos.dts
R=$B/dts/rk3326-gameconsole-r3xs.dtsi
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

# Lines that are not comments: no // lines, no /* */ blocks
code() { sed -e 's#//.*##' "$1" | awk '/\/\*/ { c = 1 } !c { print } /\*\// { c = 0 }'; }

# A node's body in ZyperOS's tree: the lines from "NAME {" to its "};"
node() { code "$Z" | awk -v n="$1" 'index($0, n " {") == 1 { on = 1; next } on && /^};/ { exit } on'; }

# 1. The headphone jack: gpio2 PC6, active low, as the stock tree the R36S's
# card boots (rk3326-rg351mp-linux.dtb) and every genuine board's tree in
# dArkOSen-R36S have it; ROCKNIX's active high read "plugged" with nothing in
# the jack on board R36S-V12
node '&{/rk817-sound}' | grep -q 'simple-audio-card,hp-det-gpios = <&gpio2 RK_PC6 GPIO_ACTIVE_LOW>;' &&
	ok "the jack line: gpio2 PC6, active low, as the stock tree" ||
	bad "ZyperOS's tree does not set the jack line to <&gpio2 RK_PC6 GPIO_ACTIVE_LOW> on /rk817-sound"
code "$R" | grep -q '^	rk817-sound {' &&
	ok "ROCKNIX's tree has the sound card at /rk817-sound, which ZyperOS's tree names" ||
	bad "ROCKNIX's tree has no /rk817-sound for ZyperOS's tree to change"
code "$Z" | grep 'RK_PC6' | grep -q 'GPIO_ACTIVE_HIGH' &&
	bad "ZyperOS's tree reads gpio2 PC6 active high"

# 2. The launcher reads it (src/device/pixel2.c's RK_JACK, 1 unless a device
# says 0) for the volume's window, the headphones and Audio Output
grep -q '^#define RK_JACK[[:space:]]*0' src/device/r36s.c &&
	bad "src/device/r36s.c still turns the jack off (RK_JACK 0)" ||
	ok "the launcher reads the R36S's jack (no RK_JACK 0)"

# 2b. And Diatom in a game, the same way (its port/pixel2.c's RK_JACK, 1
# unless a port says 0, on the codec's SW_HEADPHONE_INSERT): a game moves to
# the jack's volume window with headphones in, as the home does
grep -q '^#define RK_JACK[[:space:]]*0' diatom/port/r36s.c &&
	bad "diatom/port/r36s.c still turns the jack off (RK_JACK 0): a game keeps the speaker's window with headphones in" ||
	ok "Diatom's R36S port reads the jack (no RK_JACK 0)"
awk '/^#ifndef RK_JACK/ { getline; print; exit }' diatom/port/pixel2.c | grep -q '^#define RK_JACK[[:space:]]*1' &&
	grep -q 'RK_JACK && g_jack_fd < 0 && BIT_IS_SET(sw, SW_HEADPHONE_INSERT)' diatom/port/pixel2.c &&
	ok "Diatom's RK3326 port reads SW_HEADPHONE_INSERT unless a port says RK_JACK 0" ||
	bad "diatom/port/pixel2.c does not default RK_JACK to 1 or does not read SW_HEADPHONE_INSERT by it"

# 3. The output held at HP, where the speaker and the headphones both play,
# as the stock firmware holds SPK_HP: the jack does not move it
grep -qx 'OUTPUT=HP' $B/rootfs-overlay/etc/default/jackswitch &&
	ok "jackswitch holds the output at HP" ||
	bad "board/r36s's etc/default/jackswitch does not hold OUTPUT=HP"

if [ "$fails" -gt 0 ]; then
	echo "r36s-board-check: $fails failed"
	exit 1
fi
echo "r36s-board-check: all passed"
