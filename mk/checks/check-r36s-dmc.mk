CHECKS += check-r36s-dmc
#| the R36S's DDR rate: the tree the card boots turns the DMC on, on vdd_logic, with the stock tree's
#| one step (rk3326-rg351mp-linux.dtb: 528 MHz at 0.975 V, 666 and 786 disabled), not the 333 MHz the
#| DDR init blob leaves it at; FSP_INIT does nothing on a plain RK3326; datapart's performance moves it
#| once; vdd_logic's range has the voltage; the driver and the DFI built in, the DFI taking DDR3 (2-rk3326-039). Host Python, no device

# The R36S's DDR rate (plastron/scripts/r36s-dmc-check.py): its device tree's
# DMC against the stock card's, and the boot path that sets it. Host Python only.
check-r36s-dmc:
	@python3 -I plastron/scripts/r36s-dmc-check.py
