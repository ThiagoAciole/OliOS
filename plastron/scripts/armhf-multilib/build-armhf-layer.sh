#!/bin/bash
set -euo pipefail

OUT=/work/armhf-layer
rm -rf "$OUT"
mkdir -p \
  "$OUT/lib" \
  "$OUT/lib/arm-linux-gnueabihf" \
  "$OUT/usr/lib/arm-linux-gnueabihf/dri" \
  "$OUT/usr/share/glvnd/egl_vendor.d" \
  "$OUT/usr/share/drirc.d"

# 1. Dynamic loader + base symlinks
cp -a /lib/arm-linux-gnueabihf/ld-linux-armhf.so.3 "$OUT/lib/arm-linux-gnueabihf/"
if [ -L /lib/arm-linux-gnueabihf/ld-linux-armhf.so.3 ]; then
  target=$(readlink /lib/arm-linux-gnueabihf/ld-linux-gnueabihf.so.3 2>/dev/null || readlink /lib/arm-linux-gnueabihf/ld-linux-armhf.so.3)
  [ -n "$target" ] && cp -a "/lib/arm-linux-gnueabihf/$target" "$OUT/lib/arm-linux-gnueabihf/"
fi
ln -sfn arm-linux-gnueabihf/ld-linux-armhf.so.3 "$OUT/lib/ld-linux-armhf.so.3"
ln -sfn arm-linux-gnueabihf "$OUT/lib32"
ln -sfn arm-linux-gnueabihf "$OUT/usr/lib32"

# 2. GLVND + Mesa DRI config
cp -a /usr/share/glvnd/egl_vendor.d/50_mesa.json "$OUT/usr/share/glvnd/egl_vendor.d/"
cp -a /usr/share/drirc.d/* "$OUT/usr/share/drirc.d/" 2>/dev/null || true

# 3. Mesa Panfrost / Rockchip / swrast DRI drivers (hardlinks to single gallium_dri.so)
cp -a /usr/lib/arm-linux-gnueabihf/dri/panfrost_dri.so "$OUT/usr/lib/arm-linux-gnueabihf/dri/panfrost_dri.so"
for drv in rockchip_dri.so kms_swrast_dri.so swrast_dri.so; do
  ln "$OUT/usr/lib/arm-linux-gnueabihf/dri/panfrost_dri.so" "$OUT/usr/lib/arm-linux-gnueabihf/dri/$drv"
done

# 4. Our patched SDL 2.32.10 (KMSDRM + ALSA + evdev without udev)
cp -a /work/sdl2-inst/usr/lib/arm-linux-gnueabihf/libSDL2*.so* "$OUT/usr/lib/arm-linux-gnueabihf/"

# 5. Seed libraries (covers glibc, C++, Mesa EGL/GLES/GBM/DRM, ALSA, OpenAL, SDL2_image/mixer/ttf, common PortMaster deps)
SEED_LIBS=(
  libc.so.6 libm.so.6 libdl.so.2 libpthread.so.0 librt.so.1 libresolv.so.2 libutil.so.1 libnsl.so.1 libcrypt.so.1
  libnss_files.so.2 libnss_dns.so.2
  libstdc++.so.6 libgcc_s.so.1 libatomic.so.1
  libEGL.so.1 libEGL_mesa.so.0 libGLESv2.so.2 libGLESv1_CM.so.1 libGLdispatch.so.0 libglapi.so.0
  libgbm.so.1 libdrm.so.2 libdrm_nouveau.so.2 libdrm_radeon.so.1 libdrm_amdgpu.so.1
  libasound.so.2 libopenal.so.1
  libSDL2_image-2.0.so.0 libSDL2_mixer-2.0.so.0 libSDL2_ttf-2.0.so.0
  libz.so.1 libbz2.so.1.0 libzstd.so.1 liblzma.so.5
  libpng16.so.16 libjpeg.so.62 libfreetype.so.6 libexpat.so.1 libuuid.so.1
  libogg.so.0 libvorbis.so.0 libvorbisfile.so.3 libvorbisenc.so.2 libtheoradec.so.1 libmpg123.so.0
  libFLAC.so.12 libopus.so.0 libopusfile.so.0 libmodplug.so.1 libxmp.so.4
  libevdev.so.2 libudev.so.1
  libcurl.so.4 libssl.so.3 libcrypto.so.3
  libelf.so.1 libtinfo.so.6
)

copy_lib() {
  local name="$1"
  local src=""
  for dir in /usr/lib/arm-linux-gnueabihf /lib/arm-linux-gnueabihf; do
    if [ -e "$dir/$name" ]; then
      src="$dir/$name"
      break
    fi
  done
  [ -n "$src" ] || return 0
  # Never overwrite our custom patched libSDL2-2.0.so.0
  case "$name" in
    libSDL2-2.0.so*) return 0 ;;
  esac
  local real
  real=$(readlink -f "$src")
  local realbase
  realbase=$(basename "$real")
  local dstdir="$OUT/usr/lib/arm-linux-gnueabihf"
  if [ ! -e "$dstdir/$realbase" ]; then
    cp -a "$real" "$dstdir/$realbase"
  fi
  if [ "$name" != "$realbase" ] && [ ! -e "$dstdir/$name" ]; then
    ln -sfn "$realbase" "$dstdir/$name"
  fi
  # Also keep base glibc/ld libs accessible in /lib/arm-linux-gnueabihf
  if [ -e "/lib/arm-linux-gnueabihf/$name" ] && [ ! -e "$OUT/lib/arm-linux-gnueabihf/$name" ]; then
    ln -sfn "../../usr/lib/arm-linux-gnueabihf/$realbase" "$OUT/lib/arm-linux-gnueabihf/$name"
  fi
}

for lib in "${SEED_LIBS[@]}"; do
  copy_lib "$lib"
done

# 6. Resolve all transitive DT_NEEDED dependencies iteratively
for pass in 1 2 3 4 5 6; do
  added=0
  while IFS= read -r needed; do
    [ -n "$needed" ] || continue
    if [ ! -e "$OUT/usr/lib/arm-linux-gnueabihf/$needed" ] && [ ! -e "$OUT/lib/arm-linux-gnueabihf/$needed" ]; then
      copy_lib "$needed"
      if [ -e "$OUT/usr/lib/arm-linux-gnueabihf/$needed" ] || [ -e "$OUT/lib/arm-linux-gnueabihf/$needed" ]; then
        added=$((added + 1))
      fi
    fi
  done < <(
    find "$OUT" -type f -name '*.so*' -exec arm-linux-gnueabihf-readelf -d {} + 2>/dev/null \
      | awk '/\(NEEDED\)/ { gsub(/[\[\]]/, "", $5); print $5 }' \
      | sort -u
  )
  echo "Pass $pass: added $added transitive libs"
  [ "$added" -eq 0 ] && break
done

# Also add unversioned .so symlinks commonly dlopen'd by ports
for pair in \
  "libEGL.so:libEGL.so.1" \
  "libGLESv2.so:libGLESv2.so.2" \
  "libGLESv1_CM.so:libGLESv1_CM.so.1" \
  "libgbm.so:libgbm.so.1" \
  "libdrm.so:libdrm.so.2" \
  "libasound.so:libasound.so.2" \
  "libopenal.so:libopenal.so.1" \
  "libSDL2.so:libSDL2-2.0.so.0" \
  "libudev.so:libudev.so.1"; do
  lnk="${pair%%:*}"
  tgt="${pair#*:}"
  [ -e "$OUT/usr/lib/arm-linux-gnueabihf/$tgt" ] && ln -sfn "$tgt" "$OUT/usr/lib/arm-linux-gnueabihf/$lnk"
done

# 7. Verify ZERO unresolved DT_NEEDED dependencies
echo "=== Checking for missing DT_NEEDED ==="
missing=0
while IFS= read -r needed; do
  [ -n "$needed" ] || continue
  if [ ! -e "$OUT/usr/lib/arm-linux-gnueabihf/$needed" ] && [ ! -e "$OUT/lib/arm-linux-gnueabihf/$needed" ] && [ ! -e "$OUT/lib/$needed" ]; then
    echo "MISSING: $needed"
    missing=$((missing + 1))
  fi
done < <(
  find "$OUT" -type f -name '*.so*' -exec readelf -d {} + 2>/dev/null \
    | awk '/\(NEEDED\)/ { gsub(/[\[\]]/, "", $5); print $5 }' \
    | sort -u
)
echo "Total missing: $missing"
du -sh "$OUT" "$OUT/usr/lib/arm-linux-gnueabihf" "$OUT/usr/lib/arm-linux-gnueabihf/dri"
ls -lhS "$OUT/usr/lib/arm-linux-gnueabihf" | head -n 15
