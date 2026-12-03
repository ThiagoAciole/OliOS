CHECKS += check-smartpro-board
#| the TrimUI Smart Pro's plastron board is the Brick's but for its own lines:
#| `smartpro_defconfig` is `brick_defconfig` with its device, name, post-script argument and boot
#| pictures; its
#| `genimage.cfg` the Brick's with `SMARTBOOT` and `smartpro.dtb`; its slot boot the Brick's with
#| `smartpro.dtb` and the Brick's prelude; its boot loader's defconfig has the memory values
#| TrimUI's boot0 leaves on a running Smart Pro (LPDDR4 at 792 MHz, DCDC3 at 1.1 V, the trained
#| DX delays in TPR11 and TPR12, never the header's untrained ones); and the start script runs
#| sppad, never brick-pad, on a Smart Pro, after it drives PD11 (GPIO 107), the pads' 5 V, high,
#| a pin its device tree, as TrimUI's, gives to no node: no `led_power_gpio`, which the Brick's
#| hands to the LED driver; its boot loader's patch 0002 scans the DX delays (TPR11, TPR12) on
#| each unit, the committed boot loader is built with it, and the start script logs the values
#| U-Boot puts in `/dram`; and its device tree has uart3 and uart4 on, aliased `serial3` and
#| `serial4`, the halves' ports sppad reads (`/dev/ttyS3`, `/dev/ttyS4`), and TrimUI's G2D node
#| on, which its turn of fb0 needs, with a kernel patch that probes the G2D before the display
#| driver (`g2d_module_init` a subsys_initcall on the A133): without either its kernel stops in
#| fb_init, before userspace
