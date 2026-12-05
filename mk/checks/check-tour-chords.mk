CHECKS += check-tour-chords
# Timed (CHECKS_TIMED): chords pressed together and SELECT+START held, as the
# tutorial's steps take them
CHECKS_TIMED += check-tour-chords
#| MENU's two chords in the tutorial on every handheld, in desk mode over its control socket:
#| MENU+L1 in Settings saves the screenshot and lands the step, as MENU alone does (the Brick test
#| of 1.1.1-rc.3: the shot was taken and Settings went on waiting); MENU+L2 is Lock the Screen's
#| press and locks only the stage, and SELECT+START held opens it

check-tour-chords: native
	@python3 -I tools/tour-chords-check.py
