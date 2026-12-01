#!/bin/sh
# The R36S's charger: its DC port's line in ZyperOS's device tree, as its
# stock tree has it (the BSP charger's dc_det_gpio, gpio0 PB3, active high),
# the kernel driver for it, and the readers that take that supply's online
# for the cable: the launcher (src/device/r36s.c over pixel2.c) and the last
# step of a power-off (plastron's lastoff). Nothing on this Mac can plug a
# charger into an R36S, so each line is read from the files as they are
# (docs/devices/r36s.md, "Charging").
set -u
cd "$(dirname "$0")/.."
B=plastron/buildroot/board/r36s
Z=$B/dts/rk3326-gameconsole-r36s-zyperos.dts
R=$B/dts/rk3326-gameconsole-r3xs.dtsi
ONLINE=/sys/class/power_supply/dc-charger/online
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

# Lines that are not comments: no // lines, no /* */ blocks
code() { sed -e 's#//.*##' "$1" | awk '/\/\*/ { c = 1 } !c { print } /\*\// { c = 0 }'; }

# The dc-charger node's body in ZyperOS's tree, from its line to its "};"
node() { code "$Z" | awk '/dc-charger \{/ { on = 1; next } on && /^\t};/ { exit } on'; }
N=$(node)

# 1. The node: a gpio-charger, a Mains supply, on gpio0 PB3 active high (the
# stock tree's dc_det_gpio = <&gpio0 11 0>: the BSP driver counts a charger in
# at level 1 for a flag that is not ACTIVE_LOW), its pin a plain GPIO with no
# pull (ROCKNIX's dc_det, the stock tree's pmic_int pins)
[ -n "$N" ] && ok "ZyperOS's tree has a dc-charger node" || bad "ZyperOS's tree has no dc-charger node"
echo "$N" | grep -q 'compatible = "gpio-charger";' &&
	ok "dc-charger is a gpio-charger" || bad "dc-charger is not compatible = \"gpio-charger\""
echo "$N" | grep -q 'charger-type = "mains";' &&
	ok "dc-charger is a Mains supply, as the BSP's \"ac\"" || bad "dc-charger has no charger-type = \"mains\""
echo "$N" | grep -q 'gpios = <&gpio0 RK_PB3 GPIO_ACTIVE_HIGH>;' &&
	ok "dc-charger reads gpio0 PB3, active high" ||
	bad "dc-charger does not read <&gpio0 RK_PB3 GPIO_ACTIVE_HIGH>"
echo "$N" | grep -q 'pinctrl-0 = <&dc_det>;' &&
	ok "dc-charger's pin is ROCKNIX's dc_det" || bad "dc-charger does not set its pin with <&dc_det>"
code "$R" | grep -q 'dc_det: dc-det {' &&
	code "$R" | grep -q '<0 RK_PB3 RK_FUNC_GPIO &pcfg_pull_none>' &&
	ok "ROCKNIX's dc_det is gpio0 PB3 as a GPIO with no pull" ||
	bad "ROCKNIX's tree has no dc_det on gpio0 PB3 with no pull"
# Nothing else in ZyperOS's tree on the line
[ "$(code "$Z" | grep -c '&gpio0 RK_PB3')" = 1 ] &&
	ok "nothing else in ZyperOS's tree uses gpio0 PB3" ||
	bad "gpio0 PB3 is used more than once in ZyperOS's tree"

# 2. Its driver in the R36S's kernel (the Pixel 2's config leaves it out)
grep -qx 'CONFIG_CHARGER_GPIO=y' $B/linux-r36s.fragment &&
	ok "the R36S's kernel has gpio-charger (CONFIG_CHARGER_GPIO=y)" ||
	bad "board/r36s/linux-r36s.fragment has no CONFIG_CHARGER_GPIO=y"

# 3. The launcher reads that supply's online for the cable: the status bar's
# charging, the charging screen and a power-off onto it (pixel2.c's
# charger_online, RK_DC_ONLINE, the R36S's in r36s.c)
grep -q "^#define RK_DC_ONLINE[[:space:]]*\"$ONLINE\"" src/device/r36s.c &&
	ok "the R36S's launcher reads $ONLINE (RK_DC_ONLINE)" ||
	bad "src/device/r36s.c does not set RK_DC_ONLINE to \"$ONLINE\""
P=src/device/pixel2.c
fn() { awk -v f="$1" 'index($0, f) == 1 { on = 1 } on { print } on && /^}/ { exit }' "$P"; }
fn 'static int charger_online(void)' | grep -q 'read_int(dc)' &&
	ok "pixel2.c's charger_online reads RK_DC_ONLINE" ||
	bad "pixel2.c's charger_online does not read RK_DC_ONLINE"
fn 'bool plat_charge_read(' | grep -q 'r->online = charger_online() == 1;' &&
	ok "plat_charge_read's cable is charger_online" ||
	bad "plat_charge_read does not take the cable from charger_online"
fn 'bool plat_battery(' | grep -q 'v = charger_online();' &&
	ok "plat_battery's charging is charger_online" ||
	bad "plat_battery does not take the cable from charger_online"
grep -q 'RK_DC_CHARGING' src/device/pixel2.c src/device/r36s.c &&
	bad "RK_DC_CHARGING is still there: the battery's \"Charging\" never says so with the RK817's input out"

# 4. The last step of a power-off reads it too: a charger in by the end
# restarts the R36S onto the charging screen
grep -qx "ONLINE=$ONLINE" $B/rootfs-overlay/etc/default/lastoff &&
	ok "lastoff reads the DC port ($B/rootfs-overlay/etc/default/lastoff)" ||
	bad "board/r36s's etc/default/lastoff does not say ONLINE=$ONLINE"

# 5. No Charge Limit: the DC port feeds a charger of its own, which nothing
# can stop (test.8: the RK817's charger CHRG_OFF and its input at 0 V while
# the battery's current stopped being negative), so the profile hides the row
# and the launcher sets no limit. Every other handheld keeps the default.
grep -q '^	\.no_charge_limit = true,' src/device/r36s_profile.c &&
	ok "the R36S's profile offers no Charge Limit (no_charge_limit)" ||
	bad "src/device/r36s_profile.c does not set .no_charge_limit = true"
for f in src/device/*_profile.c; do
	[ "$f" = src/device/r36s_profile.c ] && continue
	grep -q 'no_charge_limit' "$f" && bad "$f sets no_charge_limit: only the R36S's DC charger has no limit"
done
M=src/main.c
mfn() { awk -v f="$1" 'index($0, f) == 1 { on = 1 } on { print } on && /^}/ { exit }' "$M"; }
mfn 'bool charge_limit_offered(void)' | grep -q 'return !plat_profile()->no_charge_limit && plat_charge_limit_supported();' &&
	ok "charge_limit_offered takes the profile's fact and the driver's file" ||
	bad "main.c's charge_limit_offered does not read no_charge_limit and plat_charge_limit_supported"
mfn 'static int charge_limit_load(void)' | grep -q 'if (!charge_limit_offered()) return 0;' &&
	ok "a limit saved where none is offered loads as Off" ||
	bad "charge_limit_load does not return 0 where no limit is offered"
mfn 'void charge_limit_apply(void)' | grep -q 'if (charge_limit_offered()) plat_charge_limit_set' &&
	ok "charge_limit_apply sets the driver's limit only where it is offered" ||
	bad "charge_limit_apply does not go through charge_limit_offered"
[ "$(grep -c 'no_charge_limit = !charge_limit_offered()' src/sysmenu_screen.c)" = 3 ] &&
	! grep -q 'plat_charge_limit_supported' src/sysmenu_screen.c &&
	ok "MENU's Charge Limit row follows charge_limit_offered, all three places" ||
	bad "src/sysmenu_screen.c does not hide the row by charge_limit_offered in its three places"

if [ "$fails" -gt 0 ]; then
	echo "dc-charger-check: $fails failed"
	exit 1
fi
echo "dc-charger-check: all passed"
