# The TrimUI Smart Pro: its memory

The Smart Pro runs the Brick's system with a few lines of its own
(`plastron/buildroot/board/smartpro`, checked by `make check-smartpro-board`).
This page is about the one part where the two differ most: the boot loader's
setup of the memory, LPDDR4 at 792 MHz on the Allwinner A133P.

## The DX delays

Each byte lane of the memory bus has two delays in the DRAM PHY: TPR11 (the
write side, mainline's `DX_BIT_DELAY1`) and TPR12 (the read side,
`DX_BIT_DELAY0`), one 6-bit value per lane. The right values differ from unit
to unit: they depend on the board's traces and on the chips. TrimUI's boot0
does not trust fixed ones. At every start it scans them and writes them again
(its log line: `after escan,dram_tpr11 = %x,dram_tpr12 = %x`).

Mainline U-Boot's A133 driver only writes the values it is given. Until 0002,
our SPL wrote the values boot0 left on one running unit (`0x211b151e`,
`0x14141312`, PR #498). That unit boots; another unit's window can sit a few
steps away, and there the same values are on the edge.

## What SPL does now

`board/smartpro/u-boot/patches/0002-a133-dram-dx-scan.patch`
(`DRAM_SUNXI_A133_DX_SCAN`, the Smart Pro's defconfig only):

1. It finds the ranks and the bus width as before, with the configured values.
2. It sweeps TPR12 from 0 to 63 in all four lanes at once, TPR11 held. Each
   step is the driver's own full setup (`mctl_core_init()`, the sequence size
   detection already runs several times) and a 2 KiB test through the CPU:
   every DQ toggling, neighbours opposite, a walking one and a walking zero in
   each lane, each word's address, and a pseudo-random run. SPL runs with the
   data cache off, so every access reaches the memory. A wrong byte marks its
   lane as failed at that step.
3. Each lane gets the middle of its longest run of passing steps. A lane with
   fewer than 4 passing steps keeps its configured value.
4. The same for TPR11 with the TPR12 just found, then TPR12 again with the new
   TPR11.
5. Size detection and the full setup with those values, then a 64 KiB test at
   each end of the memory. If it fails, the same with the configured values.
   If those fail too, SPL sets up the configured values as before the scan
   and says so on the serial log. The clock always stays 792 MHz: boot0
   lowers its clock when its test fails, but which clock it takes is not
   known, and a clock lowered by guess is a workaround. A stock boot0 serial
   log with its `[AUTO DEBUG]` lines can show it later.

The PHY's own read and write training (TPR10 bits 22 and 23 in the H616
driver) is not used: no open source shows its registers on the A133, and no
Allwinner LPDDR4 parameter set in mainline (H616, A133, A523) turns it on.

## Where the values show

The serial log (the UART pads, 1500000 baud):

```
DRAM:
DX scan read (dram_tpr12): lane0 0b-1f lane1 ...
DX scan write (dram_tpr11): lane0 ...
DX scan read (dram_tpr12): lane0 ...
DRAM: 792 MHz, dram_tpr11 = 0x........, dram_tpr12 = 0x........, scanned (... ms)
DRAM: 1024 MiB
```

The `xx-yy` pairs are each lane's passing window. `partly scanned` means a lane
kept its configured value; `configured` means the scanned values failed the
check and the configured ones passed; `no values passed the check` means
neither did and the configured values are used anyway.

U-Boot proper reads the values back from the PHY and puts them in the kernel's
device tree, `/dram`, with boot0's names: `dram_clk`, `dram_tpr11`,
`dram_tpr12`. It reads all nine registers of each lane in both ranks; if they
do not agree, it sets nothing and says so on the serial log. The start script
(`/etc/init.d/brick`) writes them to `/tmp/boot-times`, which the log pack
carries:

```
dram: 792 MHz, dram_tpr11 0x211b151e, dram_tpr12 0x14141312
```

## Not known yet

Nothing here has run on a Smart Pro. What is proven from the sources: the
registers SPL changes are the ones mainline already writes with these fields,
in the same order, and the build. What only a unit can show: that the delays
read back in U-Boot, how wide the windows are, how long the scan takes, and
whether a lane's window is where boot0 puts it. A boot0 serial log with its
`[AUTO DEBUG]` lines from the same unit answers the last one.

## Testing a build

On each unit, from a cold start (battery out or fully off, not a restart):

1. The serial log, if you can: the `DX scan` lines and the `DRAM:` line.
2. The log pack: the `dram:` line.
3. Five cold starts. The values should stay within a step or two.
4. A memory test at the end (the memtest card), long enough to warm the unit.

Several units, not one: the point of the scan is that units differ.
