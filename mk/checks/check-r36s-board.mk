CHECKS += check-r36s-board
#| the R36S's plastron board holds what its own firmware proves: the headphone jack's line in
#| ZyperOS's device tree is gpio2 PC6 active low on `/rk817-sound`, as the tree the stock card
#| boots has it (ROCKNIX's tree, beside it, has that node and says active high); the launcher
#| reads the jack (no `RK_JACK 0`), and Diatom's R36S port too, so a game takes the jack's volume
#| window with headphones in; and jackswitch holds the output at HP
