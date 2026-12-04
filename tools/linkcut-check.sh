#!/bin/sh
# The Link Cable's cut (src/linknet.h's linknet_cut, SOCK_DESTROY): every
# handheld with the Link Cable has the kernel options it needs, and on a
# Linux computer the cut lets a read go at once (tools/linkcut-check.c).
#
# 1. The kernels, from the configs the builds use: the Pixel 2's
#    linux.config, which the R36S's takes with its fragment, and
#    brick_defconfig and smartpro_defconfig as their patch series leave them
#    (scripts/build-brick-kernel.sh applies them in this order): INET_DIAG,
#    INET_TCP_DIAG and INET_DIAG_DESTROY. Without the last the kernel answers
#    the cut with EOPNOTSUPP, and a core waiting on a lost link waits on.
# 2. On Linux, the stand-in: as root through sudo -n when it may, else in a
#    namespace of its own, else it says it skipped.
set -u
cd "$(dirname "$0")/.."
B=plastron/buildroot
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

# Each of the three set, and nothing in the file that takes one out
has() {
	for o in INET_DIAG INET_TCP_DIAG INET_DIAG_DESTROY; do
		grep -qx "CONFIG_$o=y" "$1" || return 1
		grep -q -e "^# CONFIG_$o is not set" -e "^CONFIG_$o=n" "$1" && return 1
	done
	return 0
}
takes_out() { grep -q -e '^# CONFIG_INET_DIAG' -e '^CONFIG_INET_DIAG[A-Z_]*=n' -e '^# CONFIG_INET_TCP_DIAG' "$1"; }

grep -q '^BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE=.*/board/px2/linux.config"$' $B/configs/px2_defconfig &&
	has $B/board/px2/linux.config && ok "the Pixel 2's kernel (board/px2/linux.config) can cut a socket" ||
	bad "the Pixel 2's kernel has no INET_DIAG_DESTROY (or INET_DIAG, INET_TCP_DIAG)"
grep -q 'CONFIG_INET_DIAG_DESTROY=y' $B/board/px2/linux-px2.config &&
	ok "the Pixel 2's fragment of changes says it (board/px2/linux-px2.config)" ||
	bad "board/px2/linux-px2.config does not say CONFIG_INET_DIAG_DESTROY=y: scripts/kernel-config.sh would drop it"
grep -q '^BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE=.*/board/px2/linux.config"$' $B/configs/r36s_defconfig &&
	has $B/board/px2/linux.config && ! takes_out $B/board/r36s/linux-r36s.fragment &&
	ok "the R36S's kernel (the Pixel 2's config, its fragment) can cut a socket" ||
	bad "the R36S's kernel cannot cut a socket"

patched() { # the folder, then the boards whose patches it takes, in order
	o=$T/$1
	shift
	mkdir -p "$o"
	for d in "$@"; do
		for p in "$PWD/$B/board/$d/linux/patches/"*.patch; do
			(cd "$o" && git apply --include='arch/arm64/configs/*' "$p") || return 1
		done
	done
}
for b in brick smartpro; do
	case $b in brick) n=Brick ;; *) n="Smart Pro" ;; esac
	if [ $b = brick ]; then patched brick brick; else patched smartpro brick smartpro; fi ||
		{ bad "the $n's kernel patches do not apply"; continue; }
	f=$T/$b/arch/arm64/configs/${b}_defconfig
	[ -f "$f" ] && has "$f" && ok "the $n's kernel (${b}_defconfig after its patches) can cut a socket" ||
		bad "the $n's kernel (${b}_defconfig after its patches) has no INET_DIAG_DESTROY"
done

# Every handheld whose profile has the Link Cable (link_wifi or link_cable,
# the Smart Pro's over Wi-Fi since #619) has its kernel row above: a new one
# fails here until its kernel is checked too
for p in src/device/*_profile.c; do
	d=$(basename "$p" _profile.c)
	grep -Eq '^[[:space:]]*\.link_(wifi|cable)[[:space:]]*=[[:space:]]*true' "$p" || continue
	case $d in
	pixel2|r36s|brick|smartpro) ok "the $d's Link Cable (its profile) has its kernel checked above" ;;
	*) bad "$p has the Link Cable, and this check reads no kernel for $d" ;;
	esac
done

# The launcher cuts through it, on the core's port
grep -q 'linknet_cut' src/link_screen.c && grep -q 'SOCK_DESTROY' src/linknet.c &&
	ok "the launcher cuts the game's link with SOCK_DESTROY (src/link_screen.c, src/linknet.c)" ||
	bad "src/link_screen.c or src/linknet.c no longer cut with SOCK_DESTROY: this check holds the wrong thing"

# 2. The stand-in, where there is a kernel to ask
mkdir -p build-native
${CC:-cc} -std=gnu11 -Wall -Wextra -O1 -o build-native/linkcut-check tools/linkcut-check.c src/linknet.c -lpthread ||
	{ bad "tools/linkcut-check.c does not build"; echo "linkcut: $fails failed"; exit 1; }
if [ "$(uname -s)" = Linux ] && [ "$(id -u)" != 0 ] && sudo -n true 2>/dev/null; then
	sudo -n ./build-native/linkcut-check || fails=$((fails + 1))
else
	./build-native/linkcut-check || fails=$((fails + 1))
fi

echo "linkcut: $fails failed"
[ "$fails" = 0 ]
