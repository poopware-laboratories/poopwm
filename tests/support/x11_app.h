// A real X11 app, which talks to the Xwayland that our helper has started. The
// compositor is in this process, so all waiting goes through the helper.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_X11_APP_H
#define POOP_X11_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

struct poop_helper;

struct poop_x11_app {
	struct poop_helper *helper;
	xcb_connection_t *x11;
	xcb_screen_t *screen;
	struct poop_x11_app_window *windows; // all of them, a list
	struct {
		const char *name;
		xcb_atom_t atom;
	} atoms[48]; // which it has asked for already
	size_t atom_count;
	// Hears of every event, unless it is NULL.
	void (*listener)(void *data, const xcb_generic_event_t *event);
	void *listener_data;
};

struct poop_x11_app_window {
	struct poop_x11_app_window *next;
	struct poop_x11_app *app;
	xcb_window_t id;
	int x; // where it is, as the app has last heard
	int y;
	int width;
	int height;
	int places; // how often it has heard so
	uint32_t rest; // what came behind the last place, which is no part of it
	int width_at_start; // when it appeared
	bool is_mapped;
	int close_requests;
	int focus_offers;
};

void poop_x11_app_start(struct poop_x11_app *app, struct poop_helper *helper);

// Its windows disappear.
void poop_x11_app_stop(struct poop_x11_app *app);

// Until our helper has handled everything that the app has done, and the app
// has heard of the consequences.
void poop_x11_app_sync(struct poop_x11_app *app);

// Takes the events that have arrived.
void poop_x11_app_read(struct poop_x11_app *app);

// The answer to the request with this number, or NULL if it has failed. Lets
// the compositor work meanwhile. Whoever calls it frees the answer.
void *poop_x11_app_wait(struct poop_x11_app *app, unsigned sequence);

// Creates a window in one color, 0xRRGGBB, but doesn't show it.
void poop_x11_app_create(struct poop_x11_app *app,
	struct poop_x11_app_window *window, uint32_t color, int width, int height);

// The same for one that no window manager may touch, at this place.
void poop_x11_app_create_menu(struct poop_x11_app *app,
	struct poop_x11_app_window *menu, uint32_t color, int x, int y, int width,
	int height);

// Shows or hides it, and waits until that has worked.
void poop_x11_app_show(struct poop_x11_app_window *window);
void poop_x11_app_hide(struct poop_x11_app_window *window);

// The name has to be a constant.
xcb_atom_t poop_x11_app_atom(struct poop_x11_app *app, const char *name);

// Writes a property that consists of numbers. The names are of atoms.
void poop_x11_app_set(struct poop_x11_app_window *window, const char *property,
	xcb_atom_t type, const uint32_t *values, size_t count);
void poop_x11_app_set_names(struct poop_x11_app_window *window,
	const char *property, const char *first, const char *second);

// Reads one, up to size numbers. Returns how many there are.
size_t poop_x11_app_get(struct poop_x11_app *app, xcb_window_t id,
	const char *property, uint32_t *values, size_t size);

// Whether a list of atoms, such as _NET_WM_STATE, has this one.
bool poop_x11_app_has(
	struct poop_x11_app_window *window, const char *property, const char *name);

// Asks the window manager for something.
void poop_x11_app_ask(struct poop_x11_app_window *window, const char *message,
	const uint32_t data[static 5]);

// Which window gets the keys, as the X server sees it.
xcb_window_t poop_x11_app_focused(struct poop_x11_app *app);

#endif
