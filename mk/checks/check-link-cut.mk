CHECKS += check-link-cut
#| the Link Cable's cut, which lets a core waiting in its read go the moment the link is lost (the
#| cable out, a bye, no beat; `src/linknet.c`'s `linknet_cut`, SOCK_DESTROY): every Link Cable
#| handheld's kernel has `INET_DIAG`, `INET_TCP_DIAG` and `INET_DIAG_DESTROY` (the Pixel 2's
#| `linux.config` and its fragment, the R36S's, `brick_defconfig` and `smartpro_defconfig` as
#| their patches leave them, and each profile with `link_wifi` or `link_cable` has its row, the Smart
#| Pro's too); and on Linux a stand-in core blocked in `recv` on a loopback
#| connection with no timeout, the host's and then the joiner's, let go by the cut with
#| ECONNABORTED within half a second (the last link's connection still in TIME_WAIT beside it,
#| which the Brick's 4.9 would refuse to destroy), that connection alone: one from another address to the
#| same listening socket, an outgoing one whose own port is the game's, one to the joiner on
#| another port and one to another machine listening on the game's port all stay, and the
#| listening socket takes the next one (`tools/linkcut-check.c`, as root through `sudo -n` or in a
#| namespace of its own; it says it skipped on a Mac, without the right, or on a kernel without
#| the option)

check-link-cut:
	@sh tools/linkcut-check.sh
