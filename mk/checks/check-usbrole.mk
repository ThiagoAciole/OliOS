CHECKS += check-usbrole
#| when the Pixel 2's USB port may be a host (plastron's usbrole, src/rule.c): the nine plugs of a
#| Mac traced on 2026-11-10 never host unanswered; a DAC only on USB Accessory for its own plug;
#| the quick swap (a Mac's cable out, an adapter in a second later) and a plug made during a game
#| asked about and powered on the answer; Automatic after its 2 s settle, a computer on the bus
#| ending it, and the Mac whose port drops and comes back after each feed (2026-11-10, Automatic)
#| fed at most once, its next plugs asked about until the port rests empty 3 s; never with power
#| in, a charger detection or a failed reading; and a port that is a host for good
#| (ROLE=host, the R36S's): a host at boot, a device only while the launcher's hold lives
#| (/run/usbrole/device) or a computer's session is left after it, a host again when the launcher
#| that held it is gone (a crash or restart); the DWC2's registers and VUSB in words
