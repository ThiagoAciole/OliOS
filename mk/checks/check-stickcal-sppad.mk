CHECKS += check-stickcal-sppad
#| The TrimUI Smart Pro's sticks as the stick calibration drives them
#| (`src/device/sppad_sticks.c`), against sppad's own side (`tools/sppad_frame.c`) on sppad's own
#| socket code (`tools/sppad_ctl.c`): the socket's folder made 0700 and its user's, the socket 0600,
#| a link or a file where the folder goes refused and a folder open to others closed, a peer of
#| another user closed unanswered with its command not done, a command whose asker has gone not
#| done late, and no file left by the asker; said calibrated only while sppad's socket is there; before any calibration each direction
#| learning, read as minus the gain its first reach comes to; the measure's readings their
#| distance from the centre, each way's furthest kept under its own key and given back as that
#| way's gain, so 99% of each way is its end with its sign and 90% short of it; a cancel putting
#| back exactly what was there, Try It's Y between that and the calibration, Reset learning every
#| way again; sppad not answering taking nothing and waiting no more than 300 ms a question; one
#| full scale, eight ways and 1000 for both sides
