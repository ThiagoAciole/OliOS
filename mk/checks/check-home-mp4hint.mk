CHECKS += check-home-mp4hint
#| the home's foot offers SELECT for MP4 only when MP4 has something to play: Spotlight and Grid,
#| light and dark, on a card with no music and on one with a song (a misplaced Music folder showed
#| "SELECT MP4" while SELECT did nothing, 1.1.1-rc.3 on the Pixel 2)

check-home-mp4hint: native
	@'$(PYIMG)' tools/home-mp4hint-check.py
