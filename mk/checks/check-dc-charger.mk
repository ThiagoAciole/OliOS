CHECKS += check-dc-charger
#| the R36S's DC port is read as its stock tree has it: ZyperOS's device tree has `dc-charger`, a
#| `gpio-charger` of type Mains on gpio0 PB3 active high (the stock `dc_det_gpio`), the R36S's
#| kernel fragment builds that driver, and the launcher (`RK_DC_ONLINE` in `src/device/r36s.c`,
#| pixel2.c's `charger_online` in `plat_charge_read` and `plat_battery`) and lastoff read its
#| online for the cable; and no Charge Limit on the R36S (its profile's `no_charge_limit`, through
#| main.c's `charge_limit_offered`), as that charger cannot be stopped

check-dc-charger:
	@sh tools/dc-charger-check.sh
