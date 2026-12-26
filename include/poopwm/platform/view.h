#ifndef POOPWM_PLATFORM_VIEW_H
#define POOPWM_PLATFORM_VIEW_H

#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_windows;
struct wl_client;
struct wlr_output;
struct wlr_scene_tree;
struct wlr_surface;

// The line between windows.c, which knows where windows are and what the user
// does with them, and the protocols in which apps talk about their windows.
// Each protocol has a file of its own, which adds its windows here.
struct poop_view;

// What the app says about its window at the moment.
struct poop_view_wishes {
	struct poop_rect picture; // the part of its surface that is the window
	struct poop_limits limits; // of its size, without our border. 0 for none
	bool floats; // it is made for a size of its own, whatever the limits are
	const struct poop_view *owner; // which it is a dialog of, or NULL
	bool blocks_owner; // until somebody has answered it
	bool wants_fullscreen;
	struct wlr_output *fullscreen_output; // which it names, or NULL
	bool is_settled; // the picture has the size that we wanted last
};

// How to talk to the app.
struct poop_view_calls {
	struct poop_view_wishes (*ask)(const struct poop_view *view);
	// The window is here now. Does nothing if the app knows that already.
	void (*place)(struct poop_view *view, const struct poop_rect *place,
		bool is_fullscreen);
	void (*set_focus)(struct poop_view *view, bool has_focus);
	// The user pulls at its sides, so it can draw something simpler.
	void (*set_resizing)(struct poop_view *view, bool is_resizing);
	void (*close)(struct poop_view *view);
};

struct poop_view {
	// To fill in before poop_windows_add().
	const struct poop_view_calls *calls;
	struct wl_client *client;
	pid_t pid; // of the app, or 0 if nobody knows
	bool has_company; // other apps talk through this client, too
	struct wlr_surface *surface; // or NULL as long as it is not open
	// What the app draws, in the tree below, or NULL. Its origin is that of the
	// surface.
	struct wlr_scene_tree *content;

	// Filled in by poop_windows_add().
	struct wlr_scene_tree *tree;
	struct wlr_scene_tree *popups; // for menus, above all windows
	struct window *window;
};

// What an app should know before it draws for the first time.
struct poop_view_plan {
	struct poop_rect place; // or only how large it can be, if it has a choice
	bool has_choice;
	bool is_fullscreen;
};

// The window has no place until it opens. False without memory.
bool poop_windows_add(struct poop_windows *windows, struct poop_view *view);

// Above all windows, for menus that belong to none. Its origin is that of the
// layout.
struct wlr_scene_tree *poop_windows_popups(const struct poop_windows *windows);

// It has to be closed before. What is left in its trees goes with it.
void poop_windows_remove(struct poop_view *view);

// The app is about to open it. Call this once, before the first plan.
void poop_view_expect(struct poop_view *view);

// Also tells the surface at which scale to draw, if there is one.
struct poop_view_plan poop_view_make_plan(const struct poop_view *view);

// It has its first picture. False without memory, and then it stays closed.
bool poop_view_open(struct poop_view *view);

// It can open again later.
void poop_view_close(struct poop_view *view);

// It has a new picture, while it is open.
void poop_view_drawn(struct poop_view *view);

// It wants to be fullscreen now, or not any more, while it is open.
void poop_view_change_fullscreen(struct poop_view *view);

// The app wants another size, while it is open. A tile stays as it is.
void poop_view_resize(struct poop_view *view, int width, int height);

// The app wants the focus, while it is open. It only gets that if the user is
// busy with this app. Otherwise it could take the keys while they type.
void poop_view_ask_for_focus(struct poop_view *view);

// The app wants the mouse to move it, or to resize it if there are sides. It
// can only have that if the user holds a button in it, and if the serial is
// from that. Clients with several apps have no serials.
void poop_view_take(struct poop_view *view, uint32_t serial, unsigned sides);

#endif
