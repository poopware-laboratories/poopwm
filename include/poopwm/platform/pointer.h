#ifndef POOPWM_PLATFORM_POINTER_H
#define POOPWM_PLATFORM_POINTER_H

#include "poopwm/core/error.h"

struct poop_drags;
struct poop_input_handler;
struct poop_press;
struct wlr_output;
struct wlr_output_layout;
struct wlr_pointer;
struct wlr_scene;
struct wlr_seat;

// All mice, touchpads and the like together. They move the same cursor, which
// is only visible while there is one of them.
struct poop_pointers;

// The cursor moves on the monitors in layout. The app below it in scene learns
// what it does, and may change how it looks. Elsewhere, that comes from the
// environment: $XCURSOR_THEME, and $XCURSOR_SIZE in pixels at scale 1. handler
// learns about clicks, press about each button, and drags where the cursor is.
// On error, *out is NULL.
enum poop_error poop_pointers_create(struct poop_pointers **out,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene, struct poop_drags *drags, struct poop_press *press,
	const struct poop_input_handler *handler);

// Uses this one, too, until it is unplugged. It moves the cursor only on this
// monitor while that exists. NULL is all of them.
void poop_pointers_add(struct poop_pointers *pointers,
	struct wlr_pointer *pointer, struct wlr_output *monitor);

// Finds out again what is below the cursor.
void poop_pointers_look_again(struct poop_pointers *pointers);

// Call this before what the pointers were created with is destroyed. NULL is
// allowed.
void poop_pointers_destroy(struct poop_pointers *pointers);

#endif
