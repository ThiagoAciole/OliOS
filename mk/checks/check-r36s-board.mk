CHECKS += check-r36s-board
#| the R36S's plastron board holds what its own firmware proves: the headphone jack's line in
#| ZyperOS's device tree is gpio2 PC6 active low on `/rk817-sound`, as the tree the stock card
#| boots has it (ROCKNIX's tree, beside it, has that node and says active high); the launcher
#| reads the jack (no `RK_JACK 0`) and logs each change of its switch, the headphones mark reading
#| the same switch, and the card's log follows the line's level, pull and interrupts, and Diatom's
#| R36S port too, so a game takes the jack's volume window with headphones in; jackswitch holds the
#| output at HP; its light is one LED, `red:status`, on gpio2 PB5 active high (red high, green low,
#| as the stock scripts write it), green from the probe, added to ROCKNIX's `gpio-leds` and the pin
#| used once; and the gauge is built for it, its board file naming that LED as `ONE_LIGHT`, the
#| R36S's own setting and the DC port's `dc-charger` online as its `CHARGER`, as the launcher and
#| lastoff read it (no `DC_CHARGING`)
