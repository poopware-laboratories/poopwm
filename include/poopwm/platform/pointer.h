#ifndef POOPWM_PLATFORM_POINTER_H
#define POOPWM_PLATFORM_POINTER_H

#include "poopwm/core/error.h"

struct poop_drags;
struct poop_input_handler;
struct poop_press;
struct wlr_cursor;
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
// learns about clicks and grips, press about each button, and drags where the
// cursor is. On error, *out is NULL.
enum poop_error poop_pointers_create(struct poop_pointers **out,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene, struct poop_drags *drags, struct poop_press *press,
	const struct poop_input_handler *handler);

// Uses this one, too, until it is unplugged. It moves the cursor only on this
// monitor while that exists. NULL is all of them.
void poop_pointers_add(struct poop_pointers *pointers,
	struct wlr_pointer *pointer, struct wlr_output *monitor);

// What gets the mouse instead of the apps. Both get data.
struct poop_grab {
	void (*move)(void *data, double x, double y); // the cursor is there now
	void (*end)(void *data); // the button is no longer held
	void *data;
};

// Takes the mouse away from the apps while the user holds the button that they
// pressed last. Menus close. shape is a name from the cursor theme.
void poop_pointers_grab(struct poop_pointers *pointers,
	const struct poop_grab *grab, const char *shape);

// Gives it back earlier, without a call to end. The app below the cursor gets
// it when somebody looks again.
void poop_pointers_end_grab(struct poop_pointers *pointers);

// Where the cursor is, and more. It exists as long as the pointers.
const struct wlr_cursor *poop_pointers_cursor(
	const struct poop_pointers *pointers);

// Finds out again what is below the cursor.
void poop_pointers_look_again(struct poop_pointers *pointers);

// Call this before what the pointers were created with is destroyed. NULL is
// allowed.
void poop_pointers_destroy(struct poop_pointers *pointers);

#endif
