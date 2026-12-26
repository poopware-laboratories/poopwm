// An X11 app that drags something, as XDND wants it. It asks the X server which
// window is below the mouse, and talks to that one. All toolkits do it so.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_X11_SOURCE_H
#define POOP_X11_SOURCE_H

#include "x11_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xcb/xproto.h>

struct poop_x11_source {
	struct poop_x11_app *app;
	xcb_window_t window; // where everything comes from

	// What it does:
	uint32_t version; // of XDND
	const char *text;
	const char *const *formats; // their names. The last one is NULL
	const char *action; // that it wants
	xcb_window_t target; // that knows of it, or none
	xcb_window_t receiver; // on which it has dropped the last one

	// What it has heard from the target:
	int answers;
	bool is_welcome;
	xcb_atom_t action_there;
	int ends;
	bool has_worked;
	int requests; // how often somebody wanted the text
};

// The text can be had as UTF8_STRING, until the test changes that.
void poop_x11_source_start(struct poop_x11_source *source,
	struct poop_x11_app *app, xcb_window_t window, const char *text);

// Tells the X server that it has something to drag, or nothing any more.
void poop_x11_source_take(struct poop_x11_source *source);
void poop_x11_source_give_up(struct poop_x11_source *source);

// Which window is below the mouse, or none.
xcb_window_t poop_x11_source_find(struct poop_x11_source *source);

// What an app does whenever the mouse has moved. Says whether there is somebody
// who knows XDND.
bool poop_x11_source_move(struct poop_x11_source *source);

void poop_x11_source_leave(struct poop_x11_source *source);
void poop_x11_source_drop(struct poop_x11_source *source);

// One of its messages. The rest is what comes behind the window.
void poop_x11_source_tell(const struct poop_x11_source *source,
	xcb_window_t target, const char *message, const uint32_t rest[static 4]);

#endif
