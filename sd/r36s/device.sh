#!/bin/sh
# The R36S's part of ZyperOS's card script: sourced by launch.sh
# (sd/zyperos/launch.sh) before anything else, never run. mk/payload.sh puts
# it beside launch.sh as ZyperOS/device.sh.
#
# The GKD Pixel 2's (sd/pixel2/device.sh), whose system it runs, with what
# tells the R36S apart (docs/devices/r36s.md). It has no radio of its own
# either; a USB Wi-Fi adapter on its OTG port is followed as on the Pixel 2.

export USERDATA_PATH=$SDCARD/.userdata/r36s

# What it has of launch.sh's features (launch.sh lists them all):
HAS_PORTS=1        # bash and the rest in its image (plastron's board/zyperos/ports.config)
HAS_PORTMASTER=1   # its files in this payload (ZyperOS/portmaster, src/device/r36s_build.c)
HAS_PORTKEYS=1     # portkeys in this payload: its FN from its profile, its hardware tools/pkdev_r36s.c
HAS_PORT_STILL=1   # the loading screen held by plastron's splash, at the panel's own 640x480
HAS_PORT_TURN=0    # its panel is not turned
HAS_ZYHOME=1       # MENU+START held: zyhome reads its FN from src/device/r36s_input.h
# Flash Drive: the image's usbdrive with the R36S's facts (plastron's
# board/r36s/usbdrive.h). Its OTG port is a host from the boot on, so nothing
# asks Computer Connected at a plug (src/device/r36s.c): File Transfer's way
# in over the cable has Y for it, hands the port's hold on to this script,
# which becomes usbdrive, and usbdrive reads the cable's end from the bus
HAS_USBDRIVE=1
HAS_OFF_PENDING=1  # its power-off has the Pixel 2's last step (plastron's lastoff)
# Your PICO-8 (ZyperOS/pico8/PICO-8.sh): the joypad as SDL knows it, for the
# mapping line that puts O and X where fake08 has them (src/p8pad.h): its
# GUID with its name, the name's CRC-16, the d-pad's four from SDL's button
# 13 (after MODE, FN, and the sticks' clicks), and its A cap SDL's b1 (it
# sends BTN_EAST, the B cap BTN_SOUTH: the Pixel 2's other way round), as
# src/device/r36s_input.h's R36S_SDL_PAD
export ZYPEROS_SDL_PAD="19003982010000008811000088010000,r36s_Gamepad," ZYPEROS_SDL_PAD_CRC=8239 \
	ZYPEROS_SDL_PAD_DPAD=13 ZYPEROS_SDL_PAD_A=1
# The equalizer over a port's sound, as on the Pixel 2 (the same RK817 dmix)
EQ_SLAVE=mixed
EQ_SLAVE_USB=usb

# The boot partition, read-only: the card's first partition, mmcblk0p1, the
# R36S's boot card being mmcblk0 (plastron's board/r36s/dts says why)
device_boot_mount() {
	mkdir -p /tmp/zyperos-boot &&
		mount -t vfat -o ro,noatime,nosuid,nodev /dev/mmcblk0p1 /tmp/zyperos-boot 2> /dev/null &&
		BOOT_DIR=/tmp/zyperos-boot
}
device_boot_unmount() { umount /tmp/zyperos-boot 2> /dev/null; }

WIFI_DOWN="no adapter, or it did not come up"

# Second SD card (TF2-GAME, /dev/mmcblk1): mount at /tmp/zyperos-sd2 (writable
# tmpfs) and bind-mount game folders into /mnt/SDCARD/Roms/<System>. Ports are
# mounted at top-level Roms/Ports with SD1 PortMaster overlaid on top.
TF2_MOUNT=/tmp/zyperos-sd2
TF2_LIST=/tmp/zyperos-tf2-mounts
TF2_LOG=/tmp/zyperos-tf2.log

tf2_has_files() {
	for _f in "$1"/*; do
		[ -e "$_f" ] || continue
		case "$(basename "$_f")" in
		TF2|TF2-*|"System Volume Information") continue ;;
		esac
		return 0
	done
	return 1
}

tf2_bind_ports() {
	_src=$1
	[ -d "$_src" ] || return 0
	tf2_has_files "$_src" || return 0
	_dst="$SDCARD/Roms/Ports"
	grep -Fxq "$_dst" "$TF2_LIST" 2> /dev/null && return 0
	mkdir -p "$_dst" /tmp/zyperos-sd1-ports 2> /dev/null || return 0
	if mount --bind "$_dst" /tmp/zyperos-sd1-ports 2> /dev/null; then
		echo "/tmp/zyperos-sd1-ports" >> "$TF2_LIST"
	else
		return 0
	fi
	if mount --bind "$_src" "$_dst" 2> /dev/null; then
		echo "$_dst" >> "$TF2_LIST"
		TF2_COUNT=$((TF2_COUNT + 1))
	else
		return 0
	fi
	if [ -d /tmp/zyperos-sd1-ports/PortMaster ]; then
		mkdir -p "$_dst/PortMaster" 2> /dev/null
		if mount --bind /tmp/zyperos-sd1-ports/PortMaster "$_dst/PortMaster" 2> /dev/null; then
			echo "$_dst/PortMaster" >> "$TF2_LIST"
		fi
	fi
	if [ -f /tmp/zyperos-sd1-ports/PortMaster.sh ]; then
		[ -f "$_dst/PortMaster.sh" ] || : > "$_dst/PortMaster.sh"
		if mount --bind /tmp/zyperos-sd1-ports/PortMaster.sh "$_dst/PortMaster.sh" 2> /dev/null; then
			echo "$_dst/PortMaster.sh" >> "$TF2_LIST"
		fi
	fi
}

tf2_bind() {
	_src=$1
	_sys=$2
	_sub=$3
	[ -d "$_src" ] || return 0
	tf2_has_files "$_src" || return 0
	_dst="$SDCARD/Roms/$_sys"
	mkdir -p "$_dst" 2> /dev/null || return 0
	if ! tf2_has_files "$_dst" && ! grep -Fxq "$_dst" "$TF2_LIST" 2> /dev/null; then
		_target="$_dst"
	else
		_target="$_dst/$_sub"
		mkdir -p "$_target" 2> /dev/null || return 0
		grep -Fxq "$_target" "$TF2_LIST" 2> /dev/null && return 0
	fi
	if mount --bind "$_src" "$_target" 2> /dev/null; then
		echo "$_target" >> "$TF2_LIST"
		TF2_COUNT=$((TF2_COUNT + 1))
	fi
}

device_card() {
	rm -f "$TF2_LIST" "$TF2_LOG"
	_i=0
	_dev=
	while [ $_i -lt 40 ]; do
		if [ -b /dev/mmcblk1p1 ]; then
			_dev=/dev/mmcblk1p1
			break
		fi
		if [ $_i -ge 15 ] && [ ! -b /dev/mmcblk1 ]; then
			break
		fi
		sleep 0.1
		_i=$((_i + 1))
	done
	[ -z "$_dev" ] && [ -b /dev/mmcblk1 ] && _dev=/dev/mmcblk1
	[ -n "$_dev" ] || { echo "tf2: no card detected" > "$TF2_LOG"; return 0; }

	mkdir -p "$TF2_MOUNT" 2> /dev/null || { echo "tf2: mkdir $TF2_MOUNT failed" > "$TF2_LOG"; return 0; }
	_mounted=0
	_merr=
	for _fs in exfat vfat ext4 auto; do
		if [ "$_fs" = auto ]; then
			_merr=$(mount -o noatime "$_dev" "$TF2_MOUNT" 2>&1) && { _mounted=1; break; }
		else
			_merr=$(mount -t "$_fs" -o noatime "$_dev" "$TF2_MOUNT" 2>&1) && { _mounted=1; break; }
		fi
	done
	if [ $_mounted -eq 0 ]; then
		echo "tf2: failed to mount $_dev at $TF2_MOUNT: $_merr" > "$TF2_LOG"
		return 0
	fi

	TF2_COUNT=0
	if [ -d "$TF2_MOUNT/Roms" ]; then
		for _d in "$TF2_MOUNT/Roms"/*; do
			[ -d "$_d" ] || continue
			_name=$(basename "$_d")
			if [ "$_name" = "Ports" ]; then
				tf2_bind_ports "$_d"
			else
				tf2_bind "$_d" "$_name" "TF2"
			fi
		done
	fi

	for _pair in \
		"gba|Game Boy Advance" "gb|Game Boy" "gbc|Game Boy Color" \
		"snes|SNES" "sfc|SNES" "nes|NES" "fc|NES" "famicom|NES" \
		"psx|PlayStation" "ps1|PlayStation" "ps|PlayStation" \
		"n64|Nintendo 64" "nds|Nintendo DS" "psp|PSP" "pspminis|PSP" \
		"megadrive|Genesis" "md|Genesis" "genesis|Genesis" \
		"mastersystem|Master System" "sms|Master System" \
		"gamegear|Game Gear" "gg|Game Gear" \
		"sega32x|32X" "32x|32X" "segacd|Sega CD" "megacd|Sega CD" \
		"saturn|Saturn" "dreamcast|Dreamcast" "dc|Dreamcast" \
		"arcade|Arcade" "fbneo|Arcade" "fba|Arcade" "cps1|Arcade" "cps2|Arcade" "cps3|Arcade" \
		"mame|MAME" "mame2003|MAME" "mame2003plus|MAME" \
		"neogeo|Neo Geo" "neocd|Neo Geo CD" "neogeocd|Neo Geo CD" \
		"ngp|Neo Geo Pocket" "ngpc|Neo Geo Pocket Color" \
		"pcengine|TurboGrafx-16" "pce|TurboGrafx-16" "tg16|TurboGrafx-16" "pcenginecd|TurboGrafx-16" \
		"atari2600|Atari 2600" "atari5200|Atari 5200" "atari7800|Atari 7800" \
		"atarilynx|Atari Lynx" "lynx|Atari Lynx" \
		"wonderswan|WonderSwan" "wswan|WonderSwan" \
		"wonderswancolor|WonderSwan Color" "wswanc|WonderSwan Color" \
		"pokemini|Pokemon Mini" "virtualboy|Virtual Boy" "vb|Virtual Boy" \
		"msx|MSX2" "msx2|MSX2" "coleco|ColecoVision" "colecovision|ColecoVision" \
		"sg1000|SG-1000" "vectrex|Vectrex" "gameandwatch|Game & Watch" "gw|Game & Watch" \
		"3do|3DO" "naomi|NAOMI" "atomiswave|Atomiswave" \
		"doom|Doom" "prboom|Doom" "pico-8|PICO-8" "pico8|PICO-8" \
		"tic80|TIC-80" "tic-80|TIC-80" "scummvm|ScummVM" "openbor|OpenBOR" "ports|Ports"
	do
		_k=${_pair%%|*}
		_v=${_pair#*|}
		if [ "$_v" = "Ports" ]; then
			[ -d "$TF2_MOUNT/$_k" ] && tf2_bind_ports "$TF2_MOUNT/$_k"
		else
			[ -d "$TF2_MOUNT/$_k" ] && tf2_bind "$TF2_MOUNT/$_k" "$_v" "TF2-$_k"
		fi
	done

	for _b in "$TF2_MOUNT/Bios" "$TF2_MOUNT/bios"; do
		if [ -d "$_b" ] && tf2_has_files "$_b"; then
			mkdir -p "$SDCARD/Bios" 2> /dev/null
			if ! tf2_has_files "$SDCARD/Bios"; then
				if mount --bind "$_b" "$SDCARD/Bios" 2> /dev/null; then
					echo "$SDCARD/Bios" >> "$TF2_LIST"
				fi
			fi
			break
		fi
	done

	echo "tf2: mounted $_dev at $TF2_MOUNT, bound $TF2_COUNT folder(s)" > "$TF2_LOG"
}

device_card_unmount() {
	if [ -f "$TF2_LIST" ]; then
		awk '{a[NR]=$0} END{for(i=NR;i>=1;i--) print a[i]}' "$TF2_LIST" 2> /dev/null | while IFS= read -r _m; do
			[ -n "$_m" ] || continue
			umount "$_m" 2> /dev/null || umount -l "$_m" 2> /dev/null
			case "$_m" in
			*/TF2|*/TF2-*) rmdir "$_m" 2> /dev/null ;;
			esac
		done
		rm -f "$TF2_LIST"
	fi
	if grep -q " $TF2_MOUNT " /proc/mounts 2> /dev/null; then
		umount "$TF2_MOUNT" 2> /dev/null || umount -l "$TF2_MOUNT" 2> /dev/null
	fi
}


# Wi-Fi follows a USB adapter as it comes and goes, as on the Pixel 2
wifi_follow() {
	i=0
	while [ $i -lt 200 ] && pidof splash > /dev/null; do
		sleep 0.1
		i=$((i + 1))
	done
	had=
	while : ; do
		if [ -d /sys/class/net/wlan0 ]; then
			if [ -z "$had" ]; then
				had=1
				boot_env
				[ "$WIFI" = 1 ] && wifi_on &
			fi
		elif [ -n "$had" ]; then
			had=
			/etc/init.d/wpa_supplicant stop > /dev/null 2>&1
		fi
		sleep 2
	done
}
device_radios() { wifi_follow; }

# What a test card's log needs to say about the R36S it runs on: which tree
# booted, the kernel's lines about the panel, the cards and the battery (and
# fbdev's fb0, whose first mode-set powers the panel from the DRM bind on),
# the input devices with their names, and U-Boot's times (device_bootstage).
# In the background: nothing waits on it.
device_log() {
	{
		echo "r36s: model $(tr -d '\0' < /proc/device-tree/model 2> /dev/null)"
		echo "r36s: cmdline $(cat /proc/cmdline 2> /dev/null)"
		ls /dev/mmcblk* 2> /dev/null | sed 's/^/r36s: card /'
		[ -f "$TF2_LOG" ] && cat "$TF2_LOG"
		dmesg 2> /dev/null | grep -iE 'panel|dsi|st7703|generic-dsi|mmc[0-9]|battery at start|joypad|rk817|frame buffer device' |
			sed 's/^/kernel: /'
		grep -E '^(N|H):' /proc/bus/input/devices 2> /dev/null | sed 's/^/r36s: input /'
		# The charger and the battery, the USB port's role and its PHY's
		# cables: what a report on charging or the OTG port needs
		for f in /sys/class/power_supply/*/uevent; do
			sed "s|^|r36s: $(basename "$(dirname "$f")") |" "$f"
		done 2> /dev/null
		for f in /sys/class/usb_role/*/role /sys/class/extcon/*/state; do
			[ -e "$f" ] && echo "r36s: $f $(tr '\n' ' ' < "$f")"
		done 2> /dev/null
		cat /run/usbrole/state 2> /dev/null | sed 's/^/r36s: usbrole /'
		dmesg 2> /dev/null | grep -iE 'jackswitch' | sed 's/^/kernel: /'
		device_bootstage
	} >> "$LOG" 2>&1 &
	device_usb_follow >> "$LOG" 2>&1 &
	device_jack_follow >> "$LOG" 2>&1 &
}

# The time before the kernel: U-Boot's record of its own stages, which it
# leaves in the device tree it hands Linux (plastron's board/px2/u-boot:
# px2.config's CONFIG_BOOTSTAGE_FDT, the room patches/0003 keeps for it),
# each mark in microseconds on the chip's timer, which already counts when
# U-Boot starts (its board_init_f came at 672 ms on a Pixel 2, 2026-10-01:
# the boot ROM's and Rockchip's loaders' time), start_kernel the last. With
# the kernel's own times (from 0 at start_kernel) and the start's lines
# device_usb_follow keeps, the log has a start from the chip's reset to the
# home. The R36S has no serial console to say it.
device_bootstage() {
	for kind in mark accum; do
		for d in /proc/device-tree/bootstage/*; do
			[ -f "$d/$kind" ] || continue
			set -- $(od -An -tu1 "$d/$kind" 2> /dev/null)
			[ $# -eq 4 ] || continue
			echo "$((($1 << 24) | ($2 << 16) | ($3 << 8) | $4)) $(tr -d '\0' < "$d/name" 2> /dev/null)"
		done | sort -n | while read -r us name; do
			printf 'r36s: u-boot %s %d.%06d s %s\n' "$kind" $((us / 1000000)) $((us % 1000000)) "$name"
		done
	done
}

# The headphone jack's line as the kernel has it, for the first ten minutes:
# its GPIO (gpio2 PC6, named by simple-card's label) with its level and flags
# from debugfs, its pin's pull from pinctrl (pin 86, gpio2-22), and simple-card's interrupt count
# ("Headphone detection" in /proc/interrupts), each time one changes. test.8
# never saw the switch say "in", even booted with headphones in, and its log
# could not say whether the line moved, which way it reads, or whether its
# interrupt ever came. A plug in and out in those minutes answers all three.
device_jack_follow() {
	grep -q ' /sys/kernel/debug ' /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug 2> /dev/null
	pin=$(grep -h '(gpio2-22)' /sys/kernel/debug/pinctrl/*/pinconf-pins 2> /dev/null | head -n 1)
	[ -n "$pin" ] || pin="none in the pinctrl debugfs"
	echo "r36s: jack pin: $pin"
	last=
	n=0
	while [ $n -lt 600 ]; do
		line=$(grep -h -i -E 'headphone|hp-det' /sys/kernel/debug/gpio 2> /dev/null | tr -s ' ')
		irq=$(grep 'Headphone detection' /proc/interrupts 2> /dev/null | tr -s ' ')
		now="gpio [${line:-none}] irq [${irq:-none}]"
		if [ "$now" != "$last" ]; then
			echo "r36s: jack at $(cut -d' ' -f1 /proc/uptime) s: $now"
			last=$now
		fi
		n=$((n + 1))
		sleep 1
	done
}

# The kernel's lines about the USB port, from the start and as they come, for
# the whole session: usbrole's facts at each change (the role, every power
# supply, the extcon, the gadget controller's state, the DWC2's registers,
# the line probe), the gadget's binding and the controller's own lines, each
# with the kernel's time in seconds. device_log's one look at the kernel's
# log came a second into the start, before S40usbgadget and usbrole had
# said anything, so test.3's log of the session the cable went in had none
# of it. /dev/kmsg gives one record a read, so cat, never the shell's read;
# the shutdown's kill ends it before the card is unmounted.
# And the start's own times, which come after that look too: the root's
# mount, the splash's start and its "panel lit" (the first picture, and how
# long its mode-set took), the launcher's first frame (the home), and the
# start's steps (zyboot:), every start, not only a first one's setup log.
device_usb_follow() {
	cat /dev/kmsg 2> /dev/null | while IFS= read -r rec; do
		case "$rec" in
		" "*) continue ;;                  # a record's key=value lines
		esac
		msg=${rec#*;}
		case "$msg" in
		*"Mode Mismatch"*) continue ;;      # a register read in the other mode
		*usbrole*|*dwc2*|*"usb "[0-9]*|*usb[0-9]*|*gadget*|*udc*|*UDC*|*ncm*|*extcon*|*mmc1*|*mmcblk1*|*wlan*|*8188*|*rtl*) ;;
		"VFS: Mounted root"*|"splash: "*|"zyperos: first frame at "*|"zyboot: "*) ;;
		*) continue ;;
		esac
		us=$(echo "${rec%%;*}" | cut -d, -f3)
		case "$us" in
		''|*[!0-9]*) echo "kernel: $msg" ;;
		*) printf 'kernel: [%5d.%06d] %s\n' $((us / 1000000)) $((us % 1000000)) "$msg" ;;
		esac
	done
}
