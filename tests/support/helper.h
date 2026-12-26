// Our helper for X11 apps, as a program of its own, with a real Xwayland. The
// compositor is in this process. So whoever waits for the others has to let it
// work meanwhile.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_HELPER_H
#define POOP_HELPER_H

#include "process.h"

#include "poopwm/platform/x11_socket.h"

#include <stdbool.h>
#include <sys/types.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct wl_client;
struct wl_display;

struct poop_helper {
	struct wl_display *display;
	struct wl_client *client; // the helper, as the compositor knows it
	struct poop_process process;
	struct poop_x11_socket listener;
	char folder[128]; // all files are here
	int patience_ms; // before a test that waits for something fails
	int break_ms; // that the compositor takes, again and again, for each app
	xcb_window_t first_owner; // had the selected text when the last app came
};

// Starts it. Xwayland is replaced by a script that counts, and then becomes the
// real one. Without has_xwayland, there is none.
void poop_helper_start(
	struct poop_helper *helper, struct wl_display *display, bool has_xwayland);

// Disconnects it, expects it to end well, and removes the files.
void poop_helper_stop(struct poop_helper *helper);

// Expects it to have ended with an error, and to have said this.
void poop_helper_expect_failure(struct poop_helper *helper, const char *text);

// Lets the compositor work for a moment, and also the others. Fails the test
// after too many turns.
void poop_helper_turn(struct poop_helper *helper, int turn);

// Waits until this becomes true.
#define POOP_HELPER_UNTIL(helper, condition) \
	do \
		for (int turn_ = 0; !(condition); turn_++) \
			poop_helper_turn((helper), turn_); \
	while (false)

bool poop_helper_has_ended(const struct poop_helper *helper);

// How often Xwayland was started, and its process. 0 if it was not.
int poop_helper_starts(const struct poop_helper *helper);
pid_t poop_helper_xwayland(const struct poop_helper *helper);

// Connects an X11 app. NULL if the server doesn't want it, or the helper ends.
xcb_connection_t *poop_helper_connect(struct poop_helper *helper);

#endif
