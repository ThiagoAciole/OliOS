#!/bin/sh
# The Smart Pro memory test card (memtest.init beside this), after
# board/brick/post-build.sh: the step's script into /etc/init.d, and its line
# into the Brick's inittab, right after /etc/init.d/brick (the boot partition
# mounted, the watchdog fed) and before /etc/init.d/datapart and the first
# start's copy. The Brick's own files stay as they are.
set -eu
TARGET_DIR=$1
HERE=$(dirname "$0")
INITTAB=$TARGET_DIR/etc/inittab
install -m 755 "$HERE/memtest.init" "$TARGET_DIR/etc/init.d/memtest"
if ! grep -qx '::sysinit:/etc/init.d/memtest start' "$INITTAB"; then
	grep -qx '::sysinit:/etc/init.d/brick start' "$INITTAB" || {
		echo "memtest: no /etc/init.d/brick line in $INITTAB to follow" >&2
		exit 1
	}
	sed -i 's|^::sysinit:/etc/init.d/brick start$|&\n::sysinit:/etc/init.d/memtest start|' "$INITTAB"
fi
grep -A1 -x '::sysinit:/etc/init.d/brick start' "$INITTAB"
[ -x "$TARGET_DIR/usr/bin/memtester" ] || {
	echo "memtest: no memtester in $TARGET_DIR/usr/bin (BR2_PACKAGE_MEMTESTER)" >&2
	exit 1
}
