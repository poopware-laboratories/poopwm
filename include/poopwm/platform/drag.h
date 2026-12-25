#ifndef POOPWM_PLATFORM_DRAG_H
#define POOPWM_PLATFORM_DRAG_H

#include "poopwm/core/error.h"

struct wlr_scene;
struct wlr_seat;

// Drag and drop between apps, with the mouse.
struct poop_drags;

// Lets an app start one while the user holds a button on it. Its picture is
// above everything else in scene. While it lasts, no app gets keys or the
// pointer. ended gets data once that is over. On error, *out is NULL.
enum poop_error poop_drags_create(struct poop_drags **out,
	struct wlr_seat *seat, struct wlr_scene *scene, void (*ended)(void *data),
	void *data);

// Tells where the cursor is, so that the picture is there, too.
void poop_drags_move(struct poop_drags *drags, double x, double y);

// Apps have to be gone. Call this before the seat and the scene are destroyed.
// NULL is allowed.
void poop_drags_destroy(struct poop_drags *drags);

#endif
