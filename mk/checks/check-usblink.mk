CHECKS += check-usblink
#| USB charges only until asked: a computer is asked about once per plug and a charger never, every
#| choice ends with its screen or its cable, and Developer Mode keeps the link; a port that is a host by default
#| (src/usbport.h) is never asked about and its Developer Mode binds nothing while nothing holds it,
#| File Transfer holds it (the request for usbrole written with the launcher's id) before it binds,
#| and its close lets the link go first and the hold after, Developer Mode or not; the next launcher's start drops
#| what a crash left (the hold, the link); the bus free with a root hub alone
