CHECKS += check-usbmix
#| MP4 on the Pixel 2's USB DAC against the mix plastron's asound.conf gives it (`tools/usbmix-check.c`):
#| MP4 and the menu music get the buffer they ask for, a game and the menu's sounds no more than
#| before, MP4's writer 100 ms late loses no sound; underruns said in one line a burst
#| (`src/xrunburst.h`) with the count and the output

check-usbmix: build-native/usbmix-check
	@./build-native/usbmix-check plastron/buildroot/board/px2/rootfs-overlay/etc/asound.conf

build-native/usbmix-check: tools/usbmix-check.c src/xrunburst.h src/mp4d/pcm.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -o $@ tools/usbmix-check.c
