#!/usr/bin/env python3
"""The stage card's boot.cmd: a Smart Pro card's own boot.cmd (the text of its
boot.scr) with U-Boot's stage marks, for scripts/build-smartpro-stages.sh.

    boot-marks.py IN OUT [--ramlog BASE SIZE [--keep-turn]]

Each mark is a few lines of text, written with env export (which also sets
filesize to their length) and fatwrite, to a file of its own on the card's
boot partition, mmc 0:1, the partition U-Boot read boot.scr from. Nothing
else changes: the same loads, in the same order, to the same addresses, and
the same kernel line. The marks' text goes 2 MB above scriptaddr, between
bootstate's (1 MB above) and the initramfs (3 MB above).

    zy-1-bootscr.txt   boot.scr runs (its first line)
    zy-2-plls.txt      the PLL writes done (the CPU PLL's value)
    zy-3-image.txt     /a/Image.lz4 loaded (its size, and the slot)
    zy-4-unlz4.txt     the kernel unpacked (unlz4's size)
    zy-5-initrd.txt    /a/initramfs.cpio.gz loaded (its size)
    zy-6-dtb.txt       /a/smartpro.dtb loaded (its size)
    zy-7-booti.txt     the device tree set up, booti next (the kernel line)
    zy-x-fallback.txt  boot.scr ended without booting: U-Boot's own boot
                       command, slot a's uncompressed Image, runs next

With --ramlog, the start's own kernel log comes back to the card from RAM
after a reset, for a kernel that stops before rdinit can write anything:
BASE and SIZE are the physical range that holds the kernel's log buffer and
its indexes (scripts/build-smartpro-stages.sh works them out from the
kernel's System.map). zy-0-boots.txt counts the starts, in hex. Every start
but the first writes the range as zy-ram-N.bin (N the start) before it loads
anything, so each one holds what RAM kept of the start before.

The first two starts test what RAM keeps across a reset. On a Smart Pro the
first RAM-log card got bytes 2 and 3 of every word back as 0xff after most
resets and whole words after two, so each of these fills the range with four
patterns, a quarter each (0x00000000, 0xffffffff, 0x5a17c0de, 0xa5e83f21;
ramlog.py lanes reads them), and resets the handheld its own way: the first
with the SoC's watchdog in 1 s (zy-0-wdtest.txt; zy-0-nowdt.txt when no reset
came in 5 s), the second with U-Boot's reset command, its sysreset (PSCI's
system reset through BL31, or the PMIC's) (zy-0-resettest.txt;
zy-0-noreset.txt when it returned). So zy-ram-2.bin is the watchdog's reset,
zy-ram-3.bin U-Boot's.

From the third start on the kernel boots. It gets panic=5 and initcall_debug
(each initcall's start and return in its log, so the last "calling" line
names the one that never returned), its own watchdog driver is taken out of
the device tree (it stops the watchdog at its probe), and so is the
framebuffer's turn by the G2D (disp_rotation_used 0): with it, fb_init asks
the G2D driver for a rotation before that driver's probe (the G2D comes
later in the link order), and on the first card every start's log ended
there, at "no boot_fb0". With --keep-turn the turn stays, for a kernel whose
G2D probes before the display driver (the kernel under test then). The
watchdog is armed at its longest, 16 s, right before booti: a kernel that
stops anywhere before rdinit (which stops the watchdog first) resets the
handheld. The eighth start powers it off (zy-0-off.txt); when U-Boot's
poweroff returns, as it did on the first card, it waits there for the power
button instead of booting again.
"""
import sys


def mark(indent, n, name, stage, size, more=""):
    # U-Boot's hush takes an apostrophe for a quote even between double
    # quotes: the script's lines up to the next one would be the text
    assert "'" not in stage, stage
    t = indent
    return (
        f'{t}setenv zy_stage "{n}: {stage}"\n'
        f"{t}setenv zy_size {size}\n"
        f"{t}env export -t ${{zy_mark}} zy_stage zy_size{more}\n"
        f"{t}fatwrite mmc 0:1 ${{zy_mark}} /zy-{n}-{name}.txt ${{filesize}}\n"
    )


HEAD = (
    "# The stage card's marks (board/smartpro/stages/boot-marks.py): a few\n"
    "# lines each, to a file of its own on this partition, so how far a start\n"
    "# got shows on the card afterwards\n"
    "setexpr zy_mark ${scriptaddr} + 0x200000\n"
    + mark("", 1, "bootscr", "boot.scr runs", "-")
    + "\n"
)

PLLS = "setexpr.l pllcpux *0x03001000\n"

LOADS = """if load ${devtype} ${devnum}:${distro_bootpart} ${kernel_comp_addr_r} /${slot}/Image.lz4 &&
   unlz4 ${kernel_comp_addr_r} ${kernel_addr_r} 0x2000000 &&
   load ${devtype} ${devnum}:${distro_bootpart} ${ramdisk_addr_r} /${slot}/initramfs.cpio.gz && setenv rdsize ${filesize} &&
   load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} /${slot}/smartpro.dtb; then
"""

MARKED_LOADS = (
    "setenv zy_ok 0\n"
    "if load ${devtype} ${devnum}:${distro_bootpart} ${kernel_comp_addr_r} /${slot}/Image.lz4; then\n"
    + mark("\t", 3, "image", "/${slot}/Image.lz4 loaded", "${filesize}", " slot trial try")
    + "\tif unlz4 ${kernel_comp_addr_r} ${kernel_addr_r} 0x2000000; then\n"
    + mark("\t\t", 4, "unlz4", "the kernel unpacked", "${filesize}")
    + "\t\tif load ${devtype} ${devnum}:${distro_bootpart} ${ramdisk_addr_r} /${slot}/initramfs.cpio.gz; then\n"
    "\t\t\tsetenv rdsize ${filesize}\n"
    + mark("\t\t\t", 5, "initrd", "/${slot}/initramfs.cpio.gz loaded", "${rdsize}")
    + "\t\t\tif load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} /${slot}/smartpro.dtb; then\n"
    + mark("\t\t\t\t", 6, "dtb", "/${slot}/smartpro.dtb loaded", "${filesize}")
    + "\t\t\t\tsetenv zy_ok 1\n"
    "\t\t\tfi\n"
    "\t\tfi\n"
    "\tfi\n"
    "fi\n"
    'if test "${zy_ok}" = "1"; then\n'
)

BOOTI = "\tbooti ${kernel_addr_r} ${ramdisk_addr_r}:${rdsize} ${fdt_addr_r}\nfi\n"

MARKED_BOOTI = (
    mark("\t", 7, "booti", "booti next", "${rdsize}", " bootargs")
    + BOOTI
    + mark("", "x", "fallback",
           "boot.scr ended without booting, the boot command of U-Boot (a/Image) runs next", "-")
)


WDT = "0x030090a0"  # the A133's watchdog (sun6i registers), smartpro.dtb's node
DISP = "/soc@03000000/disp@06000000"  # smartpro.dtb's display engine


def wdt_arm(indent, mode):
    t = indent
    return (f"{t}mw.l 0x030090b4 0x1\n"       # cfg: reset the whole system
            f"{t}mw.l 0x030090b8 {mode}\n"    # mode: interval << 4, enabled
            f"{t}mw.l 0x030090b0 0x14af\n")   # ctrl: key 0xa57, restart


PATTERNS = ("0x00000000", "0xffffffff", "0x5a17c0de", "0xa5e83f21")


def fill_patterns(indent, base, size):
    """The range in four quarters, one pattern each (ramlog.py lanes)"""
    quarter = int(size, 16) // len(PATTERNS)
    return "".join(f"{indent}mw.l {hex(int(base, 16) + i * quarter)} {p} {hex(quarter // 4)}\n"
                   for i, p in enumerate(PATTERNS))


def ramlog_head(base, size):
    return (
        "# The kernel log from RAM (boot-marks.py --ramlog): the starts counted,\n"
        "# the first two tests of what RAM keeps across a reset, each start but\n"
        "# the first writing what RAM holds where the last kernel kept its log,\n"
        "# before anything is loaded\n"
        "setenv zy_boot 0\n"
        "if load mmc 0:1 ${zy_mark} /zy-0-boots.txt; then\n"
        "\tenv import -t ${zy_mark} ${filesize} zy_boot\n"
        "fi\n"
        "setexpr zy_boot ${zy_boot} + 1\n"
        "env export -t ${zy_mark} zy_boot\n"
        "fatwrite mmc 0:1 ${zy_mark} /zy-0-boots.txt ${filesize}\n"
        'if test "${zy_boot}" != "1"; then\n'
        f"\tfatwrite mmc 0:1 {base} /zy-ram-${{zy_boot}}.bin {size}\n"
        "fi\n"
        'if test "${zy_boot}" = "1"; then\n'
        + fill_patterns("\t", base, size)
        + mark("\t", 0, "wdtest", "the watchdog resets the handheld in 1 s", "-")
        + wdt_arm("\t", "0x11")
        + "\tsleep 5\n"
        "\tmw.l 0x030090b8 0x0\n"
        + mark("\t", 0, "nowdt", "no reset from the watchdog in 5 s", "-")
        + "fi\n"
        'if test "${zy_boot}" = "2"; then\n'
        + fill_patterns("\t", base, size)
        + mark("\t", 0, "resettest", "the reset command of U-Boot resets the handheld", "-")
        + "\treset\n"
        + mark("\t", 0, "noreset", "the reset command of U-Boot returned", "-")
        + "fi\n"
        "if itest ${zy_boot} -ge 8; then\n"
        + mark("\t", 0, "off", "five kernel starts done, the card powers the handheld off", "-")
        + "\tpoweroff\n"
        "\t# poweroff returned: stay here, the watchdog off, until the power button\n"
        "\tmw.l 0x030090b8 0x0\n"
        "\twhile itest 1 == 1; do sleep 60; done\n"
        "fi\n\n"
    )


def once(text, old, new):
    if text.count(old) != 1:
        sys.exit(f"boot-marks.py: {old.splitlines()[0]!r} is in the boot script "
                 f"{text.count(old)} times, not once")
    return text.replace(old, new)


BOOTARGS = "\tsetenv bootargs "


def main():
    text = open(sys.argv[1]).read()
    if text.endswith("\0"):
        text = text.rstrip("\0")
    ramlog = sys.argv[3:5] if sys.argv[3:4] == ["--ramlog"] else None
    keep_turn = sys.argv[6:7] == ["--keep-turn"]
    head = HEAD
    if ramlog:
        base, size = sys.argv[4], sys.argv[5]
        head = HEAD + ramlog_head(base, size)
    text = head + text
    text = once(text, PLLS, PLLS + mark("", 2, "plls", "the PLLs are set", "${pllcpux}"))
    text = once(text, LOADS, MARKED_LOADS)
    booti = MARKED_BOOTI
    if ramlog:
        # After the kernel line: panic=5 and initcall_debug on it, the
        # kernel's own watchdog driver and the G2D's turn of the framebuffer
        # out of the device tree, and the watchdog armed (16 s) last
        line = text[text.index(BOOTARGS):]
        line = line[:line.index("\n") + 1]
        text = once(text, line, line
                    + '\tsetenv bootargs "${bootargs} panic=5 initcall_debug"\n'
                    + f"\tfdt set /soc@03000000/watchdog@{WDT[2:]} status disabled\n"
                    + ("" if keep_turn else f'\tfdt set {DISP} disp_rotation_used "<0>"\n'))
        booti = booti.replace(BOOTI, wdt_arm("\t", "0xb1") + BOOTI)
    text = once(text, BOOTI, booti)
    open(sys.argv[2], "w").write(text)


main()
