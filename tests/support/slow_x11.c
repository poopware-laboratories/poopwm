// Part of a poopwm-x11 for tests, which waits before it writes to the X server,
// until something has arrived from there. Then xcb reads that while it writes.
// On a busy computer, this happens now and then to the usual one.
#include <poll.h>
#include <xcb/xcb.h>

enum { PATIENCE_MS = 50 };

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
int __real_xcb_flush(xcb_connection_t *x11);
int __wrap_xcb_flush(xcb_connection_t *x11);
int __wrap_xcb_flush(xcb_connection_t *x11) {
	struct pollfd server = {
		.fd = xcb_get_file_descriptor(x11), .events = POLLIN};
	(void)poll(&server, 1, PATIENCE_MS);
	return __real_xcb_flush(x11);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names
