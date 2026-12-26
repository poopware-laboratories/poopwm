#ifndef POOPWM_PLATFORM_DRAG_H
#define POOPWM_PLATFORM_DRAG_H

#include "poopwm/core/error.h"

struct wlr_scene;
struct wlr_seat;
struct wlr_surface;

// Drag and drop between apps, with the mouse.
struct poop_drags;

// Lets an app start one while the user holds a button on it. Its picture is
// above everything else in scene. While it lasts, no app gets keys or the
// pointer. ended gets data once that is over. On error, *out is NULL.
enum poop_error poop_drags_create(struct poop_drags **out,
	struct wlr_seat *seat, struct wlr_scene *scene, void (*ended)(void *data),
	void *data);

// Which surface hears what is dragged over this one. Usually, that is the same.
typedef struct wlr_surface *poop_drop_finder(
	void *data, struct wlr_surface *surface);

// Lets others take part in drags instead of surfaces that can't.
void poop_drags_set_finder(
	struct poop_drags *drags, poop_drop_finder *find, void *data);

// The surface that gets the pointer when the cursor is over this one. Without a
// drag, that is always the same. NULL is allowed.
struct wlr_surface *poop_drags_find(
	const struct poop_drags *drags, struct wlr_surface *surface);

// Tells where the cursor is, so that the picture is there, too.
void poop_drags_move(struct poop_drags *drags, double x, double y);

// Call this when a button was released. A drop ends the drag, but wlroots waits
// until no other button is held either.
void poop_drags_settle(struct poop_drags *drags);

// Apps have to be gone. Call this before the seat and the scene are destroyed.
// NULL is allowed.
void poop_drags_destroy(struct poop_drags *drags);

#endif
