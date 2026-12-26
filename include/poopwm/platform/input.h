#ifndef POOPWM_PLATFORM_INPUT_H
#define POOPWM_PLATFORM_INPUT_H

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/platform/drag.h"

#include <stdbool.h>
#include <stdint.h>

struct poop_grab;
struct poop_press;
struct wl_client;
struct wl_display;
struct wlr_backend;
struct wlr_cursor;
struct wlr_output_layout;
struct wlr_scene;
struct wlr_seat;
struct wlr_surface;

// The seat, and the devices that the user operates it with.
struct poop_input;

// What the user does that is not for an app alone. Each gets data.
struct poop_input_handler {
	// A shortcut was pressed. Apps don't see its key.
	void (*shortcut)(void *data, enum poop_shortcut shortcut);
	// A mouse button was pressed there. The app gets it afterwards.
	void (*click)(void *data, double x, double y);
	// One was pressed there that may move or resize the window. False if there
	// is none that could follow the mouse. Then it is a click.
	bool (*grip)(void *data, enum poop_grip grip, double x, double y);
	void *data;
};

// Creates the seat and takes all devices that backend finds from now on, so
// call this before the backend starts. The cursor moves on the monitors in
// layout, and what it does goes to the app below it in scene. On error, *out is
// NULL.
enum poop_error poop_input_create(struct poop_input **out,
	struct wl_display *display, struct wlr_backend *backend,
	struct wlr_output_layout *layout, struct wlr_scene *scene,
	const struct poop_input_handler *handler);

// What apps get their input from.
struct wlr_seat *poop_input_seat(const struct poop_input *input);

// The last key or mouse button that the user pressed.
const struct poop_press *poop_input_press(const struct poop_input *input);

// Gives the keys to an app, or to nobody if surface is NULL. Menus that are
// open elsewhere close. While something is dragged, the app has to wait. Call
// this again before surface is destroyed.
void poop_input_focus(struct poop_input *input, struct wlr_surface *surface);

// Whether the user holds a button that they have pressed in this app, and the
// event with this serial was about that. Then it may ask for the mouse.
bool poop_input_is_held(const struct poop_input *input,
	const struct wl_client *client, uint32_t serial);

// The same for apps that don't know such serials. The button is held in this
// surface.
bool poop_input_is_pressed(
	const struct poop_input *input, const struct wlr_surface *surface);

// As poop_drags_set_agent() and poop_drags_drop().
void poop_input_set_drag_agent(
	struct poop_input *input, const struct poop_drag_agent *agent);
void poop_input_drop(struct poop_input *input, const struct wl_client *client);

// As poop_pointers_grab(), poop_pointers_end_grab() and poop_pointers_cursor().
void poop_input_grab(
	struct poop_input *input, const struct poop_grab *grab, const char *shape);
void poop_input_end_grab(struct poop_input *input);
const struct wlr_cursor *poop_input_cursor(const struct poop_input *input);

// Call this when something else may be below the cursor now, although nobody
// has moved it, or when a video may have been covered.
void poop_input_look_again(struct poop_input *input);

// Call this before the layout is destroyed. The backend may be gone already.
// NULL is allowed.
void poop_input_destroy(struct poop_input *input);

#endif
