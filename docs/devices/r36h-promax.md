# OliOS for R36H Pro Max (`HL-R45H-V22`, 2026-03-09)

Hardware bring-up notes, kernel patches, overlay specification, button mapping,
dual-SD (`TF2`) mount behavior, native `1024×768` boot splash, and build recipes
for running **OliOS** (based on ZyperOS 1.1.1, originally by Tarik Caramanico;
repository: `https://github.com/ThiagoAciole/OliOS`) on the **Game Console
R36H Pro Max** (`HL-R45H-V22`, 2026-03-09).

## Hardware Summary

| Component | Details |
|---|---|
| Board | `HL-R45H-V22` (2026-03-09), Rockchip RK3326, 1 GB RAM |
| Display | 4:3 MIPI-DSI `1024×768`, 4 lanes, controller init `ee01 ea07 eb12` (`0b10` on page `ee04`, stock DTB `gameconsole_linux.dtb`) |
| Controls | Same GPIOs as R36S (`rocknix-singleadc-joypad`), **no physical `FN` key** (`BTN_MODE`) |
| Wi-Fi | Built-in USB `0bda:8179` (`rtl8188eu`) on internal USB 2.0 hub (`1a40:0101`), powered by RK817 `LDO_REG9` (`vcc_cam`, 3.3 V) |
| Charging | External charger IC on dedicated DC USB-C port (`gpio0 PB3`, `dc-charger/online`); VBUS does not reach RK817 |
| Storage | Dual microSD sharing `vccio_sd` (`LDO_REG5`): `mmc0` (`ff370000`, `TF1-OS`) and `mmc1` (`ff380000`, `TF2-GAME`) |

## Changes on Branch `r36h-promax-v22`

### 1. Kernel 7.1.2 Patches (`plastron/buildroot/board/px2/patches/linux/`)
- `99-r36h-01-dw-mipi-dsi-init-in-video-mode.patch`: opts in per panel via
  `archr,init-in-video-mode` so `dw-mipi-dsi` skips `dw_mipi_dsi_set_mode(dsi, 0)`
  and instead writes `DSI_MODE_CFG = ENABLE_CMD_MODE`, `DSI_LPCLK_CTRL = 0`, and
  `DSI_PWR_UP = POWERUP` before `panel->prepare()`. Without clearing
  `DSI_LPCLK_CTRL` (`PHY_TXREQUESTCLKHS` left set by
  `dw_mipi_dsi_bridge_post_atomic_disable()`), cold boot works once but every
  subsequent DRM disable/re-enable cycle (PortMaster and standalone SDL2 ports)
  leaves the screen black and fading white.
- `99-r36h-02-panel-generic-dsi-skip-dup-sleep-display-on.patch`: skips
  re-sending `0x29`/`0x11` when the init sequence already ends with bare
  `0x11` and `0x29`.
- `99-r36h-03-mmc-shared-vqmmc.patch`: serializes `mmc_rescan()` across hosts
  marked `archr,shared-vqmmc` and delays `TF2` detection via
  `archr,first-detect-delay-ms` so `mmc0` and `mmc1` do not collide during
  UHS-I 3.3 V → 1.8 V switching.
- `99-r36h-04-rk817-ext-dc-charging.patch`: reports `POWER_SUPPLY_STATUS_CHARGING`
  in `CHRG_OFF` when `!plugged_in && cur_avg_ua >= 10000` (external DC charger).

> **Note:** When applying `plastron/buildroot/board/px2/patches/linux/*.patch`,
> always sort with `LC_ALL=C sort` so `9-px2-rk817-wear.patch` precedes
> `wear2` and `wear3`. On the boot partition (`R36SBOOT`, `/dev/mmcblk0p1`),
> `boot.scr` loads the A/B slot kernel from **`/a/Image`** (not `/Image`).

> **PortMaster 32-bit (`armhf`) multilib support:** The Linux 7.1.2 kernel
> already enables `CONFIG_COMPAT=y` and `CONFIG_COMPAT_BINFMT_ELF=y`. OliOS
> adds a Debian 12 (`bookworm`, classic 32-bit `time_t` ABI — avoiding Debian
> 13 `t64` ABI breaks) `armhf` multilib layer (`/lib/ld-linux-armhf.so.3`,
> `/usr/lib/arm-linux-gnueabihf/`, `/usr/lib32` symlink, Mesa Panfrost 32-bit
> DRI + GLVND `50_mesa.json`, ALSA, OpenAL, and cross-compiled SDL 2.32.10
> `armhf` with ZyperOS's evdev/KMSDRM patches) via
> `plastron/scripts/armhf-multilib/`, and auto-enables `DEVICE_HAS_ARMHF="Y"`
> in `res/portmaster/control.txt` when `/lib/ld-linux-armhf.so.3` is present.
> Both 64-bit (`aarch64`) and 32-bit (`armhf`) PortMaster ports work natively.

### 2. Device Tree Overlay (`plastron/buildroot/board/r36s/overlays/panel-r45hv22.dts`)
Activated by `zy_panel=r45hv22` in `R36SBOOT/r36s-boot.txt`:
- `&internal_display`: `compatible = "rocknix,generic-dsi"`,
  `archr,init-in-video-mode;`, `flags=0xa03` (continuous clock, no `0x400`),
  `M clock=52272 horizontal=1024,24,8,33 vertical=768,16,8,8 default=1`, and
  the 169-command V22 init sequence (`0b10` on page `ee04`).
- `/i2c@ff180000/pmic@20/regulators/LDO_REG9`: `vcc_cam`, `3300000` uV,
  `regulator-always-on`, `regulator-boot-on` (enables internal Wi-Fi).
- `/mmc@ff370000` & `/mmc@ff380000`: `archr,shared-vqmmc;` (+
  `archr,first-detect-delay-ms = <500>;` on `mmc@ff380000`).

### 3. Launcher, Diatom, and Controls
- `src/device/pixel2.c`:
  - `screen_frame()` scales the landscape canvas to fill the entire `1024×768`
    panel in `show_screen()`, `show_under()`, `plat_save_screen()`, and
    `plat_save_screen_hidden()`.
  - `battery_charging()` and `plat_charge_read()` additionally check
    `/sys/class/power_supply/dc-charger/online == 1` and `current_avg >= 10000`
    when `RK_DC_CHARGING` is set.
- `src/device/r36s_input.h`: maps `EVC_BTN_THUMBL` (`L3`) to `IN_MENU` while
  keeping `EVC_BTN_START` as `IN_START` (used by `diatom` and `zyhome` so
  `START` works normally inside games and `L3` opens the in-game menu).
- `src/device/r36s_profile.c`: launcher-only key table (`r36s_launcher_keys`)
  mapping `START` → `IN_MENU` (**Settings**, brightness `START + VOL+/-`) and
  `L3` → `IN_START` (**View / Gallery** toggle), with matching button labels.

### 4. Second SD Card (`TF2-GAME`) & PortMaster (`sd/r36s/device.sh`, `sd/zyperos/launch.sh`)
- `device_card()` waits specifically for `/dev/mmcblk1p1`, mounts it onto
  writable `tmpfs` at `/tmp/zyperos-sd2` (`/mnt` is read-only `squashfs`), and
  bind-mounts game folders (both ZyperOS `Roms/<System>` and ArkOS/R36S
  lowercase names) into `/mnt/SDCARD/Roms/<System>` (or `<System>/TF2` when
  SD1 already contains games for that system).
- `tf2_bind_ports()` binds SD2 `Roms/Ports` directly at the top level of
  `/mnt/SDCARD/Roms/Ports` (since ZyperOS's `Ports` scanner skips subfolders)
  and overlays SD1's `PortMaster/` and `PortMaster.sh` back on top.
- `device_card_unmount()` unmounts all bind mounts in LIFO order before
  `sync` + `reboot`/`poweroff` so `datapart stop` cleanly unmounts exFAT.
- `sd/r36s/portmaster.txt` sets `DISPLAY_WIDTH=1024` and `DISPLAY_HEIGHT=768`.

### 5. OliOS Branding & Native `1024×768` Boot Splash
- All 8 UI languages (`res/strings/*.txt` → `src/i18n_tables.c` & `res/web/i18n/*.js`),
  Web File Transfer branding (`res/web/`), and update/network URLs (`src/about_screen.c`,
  `src/net.c`, `update/main.c`, `res/web/app.js`) are branded **OliOS** and point to
  `ThiagoAciole/OliOS`, while preserving upstream `LICENSE`, `NOTICE`, and credits
  (*"Based on ZyperOS, originally by Tarik Caramanico"*).
- Internal runtime paths (`ZyperOS/`, `zyperos.elf`, `/run/zyperos/ctl.sock`,
  PortMaster hooks) remain unchanged for full compatibility.
- `plastron/scripts/make-olios-splash.py` generates native `1024×768` `TSPY` boot
  splashes (`plastron/buildroot/package/splash/r36h-promax/frames.bin` and
  `frames-light.bin`) matching `splash.c`'s exact resolution check and dark/light
  theme background colors (`0xff111310` / `0xffe6e4da`).

## Rebuilding

### Userspace binaries (Debian 12 bookworm container, glibc ≤ 2.36)
```bash
docker run --rm -v /home/thiago/Projetos/ZyperOS-src:/work -w /work zyperos-cross-bookworm sh -c '
mkdir -p /tmp/sr/usr && ln -sfn /usr/include /tmp/sr/usr/include && ln -sfn /usr/lib/aarch64-linux-gnu /tmp/sr/usr/lib
make -f mk/cross.mk DEVICE=r36s VERSION=1.1.1 CC=aarch64-linux-gnu-gcc SYSROOT=/tmp/sr -j8 build/zyperos.elf build/zyhome
PKG_CONFIG_PATH=/usr/lib/aarch64-linux-gnu/pkgconfig make -C diatom PORT=r36s CC=aarch64-linux-gnu-gcc -j8
'
```

### Kernel 7.1.2 `Image` & Overlay
```bash
dtc -q -@ -I dts -O dtb \
  -o plastron/buildroot/board/r36s/overlays/panel-r45hv22.dtbo \
  plastron/buildroot/board/r36s/overlays/panel-r45hv22.dts
```
Build the kernel inside `zyperos-kbuild:bookworm` using `linux.config` +
`board/r36s/linux-r36s.fragment` and all patches in
`plastron/buildroot/board/px2/patches/linux/` sorted with `LC_ALL=C sort`.
