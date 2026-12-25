#ifndef POOPWM_PLATFORM_INPUT_H
#define POOPWM_PLATFORM_INPUT_H

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"

struct wl_display;
struct wlr_backend;
struct wlr_output_layout;
struct wlr_seat;

// The seat, and the devices that the user operates it with.
struct poop_input;

// Is told which shortcut was pressed. Apps don't see its key.
typedef void (*poop_on_shortcut)(void *data, enum poop_shortcut shortcut);

// Creates the seat and takes all devices that backend finds from now on, so
// call this before the backend starts. The cursor moves on the monitors in
// layout. on_shortcut gets data. On error, *out is NULL.
enum poop_error poop_input_create(struct poop_input **out,
	struct wl_display *display, struct wlr_backend *backend,
	struct wlr_output_layout *layout, poop_on_shortcut on_shortcut, void *data);

// What apps get their input from.
struct wlr_seat *poop_input_seat(const struct poop_input *input);

// Call this before the layout is destroyed. The backend may be gone already.
// NULL is allowed.
void poop_input_destroy(struct poop_input *input);

#endif
