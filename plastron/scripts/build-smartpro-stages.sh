#!/bin/sh
# The Smart Pro stage card (board/smartpro/stages): a Smart Pro card whose
# boot partition says, after one power-on, how far the start got, for a
# handheld that shows a black screen and has no serial cable. A card image
# goes in and the same card comes out with two files changed on its boot
# partition, nothing else: boot.scr with U-Boot's marks (boot-marks.py) and
# a/initramfs.cpio.gz with stagemarks as /rdinit, which leaves Linux's marks
# and then runs the card's own rootswitch, moved to /rootswitch. The boot
# loader, the partitions and the other files stay byte for byte.
#
# Runs in plastron-builder with the volume (read-only is enough), after a
# build that has the aarch64 compiler, mkimage and mtools (make brick, or a
# Smart Pro release build):
#
#   docker run --rm -v plastron-work:/work:ro -v "$PWD/plastron:/src:ro" \
#     -v BASE_DIR:/in:ro -v OUT_DIR:/out plastron-builder \
#     sh /src/scripts/build-smartpro-stages.sh BASE.img NAME [--ramlog] [--kernel]
#
# BASE.img, in BASE_DIR, uncompressed: the Smart Pro card to mark, with the
# boot loader to test at 128 KiB. Out: NAME.img.xz and NAME.img.xz.sha256 in
# OUT_DIR. What each mark means: boot-marks.py and stagemarks.c.
#
# --ramlog: the RAM-log card, for a kernel that stops before rdinit. Its
# boot.scr also counts the starts, tests what RAM keeps across the watchdog's
# reset and U-Boot's, boots the kernel without the G2D's turn of the
# framebuffer, arms the watchdog before booti and writes the last start's
# kernel log from RAM back to the card (boot-marks.py). The log's place comes from the System.map of make
# smartpro-kernel's build, which has to be the card's kernel: its Image is
# checked against the card's a/Image byte for byte. zy-ramlog-map.txt on the
# card says where in each zy-ram-N.bin the log is: ramlog.py read decodes it.
#
# --ramlog --kernel: the same, for a kernel under test. Slot a gets make
# smartpro-kernel's Image, its Image.lz4 (as board/brick/post-image.sh packs
# it) and its smartpro.dtb in place of the card's, and boot.scr keeps the
# framebuffer's turn by the G2D (boot-marks.py --keep-turn). The card's own
# Image.lz4 is packed again from its Image first, to show the packing is the
# release's.
#
# --kernel alone: the plain stage card with that kernel. Slot a gets the
# Image, Image.lz4 and smartpro.dtb as with --ramlog --kernel, and boot.scr
# gets the marks and nothing else: no start count, no reset tests, no
# watchdog and no power-off after the 7th start. A card a tester keeps using
# (the pads cards) is this one: the RAM-log card's count turned their Smart
# Pro off at every start from the 8th on, until the card was written again.
set -eu
STAGES=/src/buildroot/board/smartpro/stages
HOST=/work/output-brick/host
[ -x "$HOST/bin/aarch64-linux-gcc" ] || HOST=/work/release-output-smartpro/host
IN=/in/$1
NAME=$2
RAMLOG=
NEWKERNEL=
for a in ${3:-} ${4:-}; do
	case $a in
	--ramlog) RAMLOG=$a ;;
	--kernel) NEWKERNEL=$a ;;
	*) echo "build-smartpro-stages: $a? (--ramlog, --kernel)" >&2; exit 2 ;;
	esac
done
KERNEL=/work/smartpro-kernel
# The kernel's place, U-Boot's kernel_addr_r, where booti leaves it
KERNEL_ADDR=0x40080000
export SOURCE_DATE_EPOCH=1791936000
export MTOOLS_SKIP_CHECK=1
for f in "$HOST/bin/aarch64-linux-gcc" "$HOST/bin/mkimage" "$HOST/bin/mcopy" "$IN"; do
	[ -e "$f" ] || { echo "missing $f" >&2; exit 1; }
done
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

"$HOST/bin/aarch64-linux-gcc" -static -O2 -Wall -Wextra -o "$T/stagemarks" "$STAGES/stagemarks.c"
"$HOST/bin/aarch64-linux-strip" "$T/stagemarks"

# The boot partition: the GPT's first entry, named boot
set -- $(python3 -I -c '
import struct, sys
f = open(sys.argv[1], "rb")
f.seek(512)
h = f.read(92)
assert h[:8] == b"EFI PART", "no GPT"
f.seek(struct.unpack("<Q", h[72:80])[0] * 512)
e = f.read(128)
first, last = struct.unpack("<QQ", e[32:48])
assert e[56:].decode("utf-16le").rstrip("\0") == "boot", "partition 1 is not boot"
print(first, last - first + 1)' "$IN")
START=$1
COUNT=$2
dd if="$IN" of="$T/boot.vfat" bs=512 skip="$START" count="$COUNT" status=none
M="$HOST/bin/mcopy -i $T/boot.vfat"

# boot.scr: the card's own script with the marks
$M ::boot.scr "$T/boot.scr.card"
dd if="$T/boot.scr.card" of="$T/boot.cmd.card" bs=72 skip=1 status=none
if [ -n "$RAMLOG$NEWKERNEL" ]; then
	. /src/scripts/lock.sh
	plastron_lock "$KERNEL" -s
	$M ::a/Image "$T/Image.card"
fi
if [ "$NEWKERNEL" = --kernel ]; then
	$M ::a/Image.lz4 "$T/Image.lz4.card"
	"$HOST/bin/lz4" -9 -f -q --no-frame-crc "$T/Image.card" "$T/Image.lz4.repack"
	cmp "$T/Image.lz4.card" "$T/Image.lz4.repack" ||
		{ echo "the card's Image.lz4 is not its Image packed as the release packs it" >&2; exit 1; }
	"$HOST/bin/lz4" -9 -f -q --no-frame-crc "$KERNEL/images/Image" "$T/Image.lz4"
	for f in Image smartpro.dtb; do cp "$KERNEL/images/$f" "$T/$f"; done
	touch -d "@$SOURCE_DATE_EPOCH" "$T/Image" "$T/Image.lz4" "$T/smartpro.dtb"
	for f in Image Image.lz4 smartpro.dtb; do $M -o "$T/$f" ::a/$f; done
	strings "$T/Image" | grep -m1 "^Linux version" | sed 's/^/slot a: /'
elif [ "$RAMLOG" = --ramlog ]; then
	cmp "$T/Image.card" "$KERNEL/images/Image" ||
		{ echo "the card's kernel is not $KERNEL's: its System.map would lie" >&2; exit 1; }
fi
if [ "$RAMLOG" = --ramlog ]; then
	python3 -I "$STAGES/ramlog.py" map "$KERNEL/out/System.map" "$KERNEL/out/.config" \
		$KERNEL_ADDR > "$T/zy-ramlog-map.txt"
	cat "$T/zy-ramlog-map.txt"
	python3 -I "$STAGES/boot-marks.py" "$T/boot.cmd.card" "$T/boot.cmd" --ramlog \
		"$(sed -n 's/^base=//p' "$T/zy-ramlog-map.txt")" "$(sed -n 's/^size=//p' "$T/zy-ramlog-map.txt")" \
		${NEWKERNEL:+--keep-turn}
	touch -d "@$SOURCE_DATE_EPOCH" "$T/zy-ramlog-map.txt"
	$M "$T/zy-ramlog-map.txt" ::zy-ramlog-map.txt
else
	python3 -I "$STAGES/boot-marks.py" "$T/boot.cmd.card" "$T/boot.cmd"
fi
"$HOST/bin/mkimage" -A arm64 -O linux -T script -C none -n "ZyperOS A/B" \
	-d "$T/boot.cmd" "$T/boot.scr" > /dev/null

# The initramfs: stagemarks first, then the card's rootswitch
mkdir "$T/initramfs"
$M ::a/initramfs.cpio.gz "$T/initramfs.card.gz"
(cd "$T/initramfs" && gzip -dc "$T/initramfs.card.gz" | cpio -idm --quiet)
[ -f "$T/initramfs/rdinit" ] && [ ! -e "$T/initramfs/rootswitch" ] ||
	{ echo "the card's initramfs is not rootswitch alone" >&2; exit 1; }
mv "$T/initramfs/rdinit" "$T/initramfs/rootswitch"
cp "$T/stagemarks" "$T/initramfs/rdinit"
find "$T/initramfs" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
(cd "$T/initramfs" && find . | LC_ALL=C sort | cpio -o -H newc --reproducible --quiet) |
	gzip -9 -n > "$T/initramfs.cpio.gz"

touch -d "@$SOURCE_DATE_EPOCH" "$T/boot.scr" "$T/initramfs.cpio.gz"
$M -o "$T/boot.scr" ::boot.scr
$M -o "$T/initramfs.cpio.gz" ::a/initramfs.cpio.gz

cp "$IN" "$T/card.img"
dd if="$T/boot.vfat" of="$T/card.img" bs=512 seek="$START" conv=notrunc status=none
xz -T0 -6 -c "$T/card.img" > "/out/$NAME.img.xz"
(cd /out && sha256sum "$NAME.img.xz" > "$NAME.img.xz.sha256")
grep -c "^[[:space:]]*fatwrite mmc 0:1 \${zy_mark}" "$T/boot.cmd" | sed 's/^/boot.scr marks: /'
gzip -dc "$T/initramfs.cpio.gz" | cpio -it --quiet | tr '\n' ' ' | sed 's/^/initramfs: /'
echo
cat "/out/$NAME.img.xz.sha256"
