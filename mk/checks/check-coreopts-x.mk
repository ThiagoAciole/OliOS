CHECKS += check-coreopts-x
#| X on the Core Settings page is Quit, as on the in-game menu's rows (DESIGN.md 11.28, 11.65): the
#| real launcher in desk mode's dummy window with Diatom's desktop build and its stub core as the
#| NES's, as the Brick and as the Pixel 2. The page opens from the menu with the stub's options, B
#| goes back to the menu with the game still paused, X closes the page and ends the game as Quit does

# X on the Core Settings page end to end (tools/coreopts-x-check.py): Diatom
# and its stub built first. Skipped without SDL2.
check-coreopts-x: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 tools/coreopts-x-check.py; \
	else echo "check-coreopts-x: skipped, no SDL2"; fi
