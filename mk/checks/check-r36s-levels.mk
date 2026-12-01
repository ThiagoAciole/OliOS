CHECKS += check-r36s-levels
#| the R36S's volume steps (src/device/r36s_levels.h) and the boost past their top: the
#| speaker's step 20 is test.7's step 15 (the Pixel 2's window, read from
#| src/device/pixel2_levels.h), where Tarik heard distortion begin on his V21 (raw 231, -9.0 dB),
#| with the Pixel 2's speaker span under it, even steps of about 1.8 dB, step 1 raw 139; four
#| of every handheld's 3 dB boost cells, so the top and every cell are test.7's first cell past
#| its step 20 (+3.0 dB) to the register's step and a fifth would pass it; the limiter under full
#| scale, so a loud sound's peaks with every cell open stay under test.7's step 15; the jack's
#| top the stock kernel's ceiling (ArkOS's "Playback Volume" from register 0x12, raw 237) over
#| the Pixel 2's EarPods floor, step 1 raw 75; no step on either past that ceiling; the
#| brightness rungs the Pixel 2's, as test.7 had them; and the R36S's profile taking its cells
#| from the header, Diatom's R36S port (diatom/port/r36s.c) holding the same numbers,
#| src/device/r36s.c naming the header
