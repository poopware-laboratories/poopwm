#ifndef POOPWM_PLATFORM_DRAG_H
#define POOPWM_PLATFORM_DRAG_H

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stdint.h>

struct wl_client;
struct wlr_scene;
struct wlr_seat;
struct wlr_surface;

// Drag and drop between apps, with the mouse.
struct poop_drags;

// Who wants to know about them. Both get data.
struct poop_drags_handler {
	// Somebody has to call poop_drags_watch().
	void (*began)(void *data);
	// The app has kept the keys if it had an agent.
	void (*ended)(void *data, bool has_kept_keys);
	void *data;
};

// Lets an app start one while the user holds a button on it. Its picture is
// above everything else in scene. While it lasts, no app gets keys or the
// pointer, unless an agent has started it. On error, *out is NULL.
enum poop_error poop_drags_create(struct poop_drags **out,
	struct wlr_seat *seat, struct wlr_scene *scene,
	const struct poop_drags_handler *handler);

// Takes part in drags for apps that can't. Each gets data.
struct poop_drag_agent {
	// Which surface hears what is dragged over this one. Usually, that is the
	// same.
	struct wlr_surface *(*find)(void *data, struct wlr_surface *surface);
	// The user holds a button on holder, and the cursor is over the other one.
	// Both can be NULL.
	void (*held)(void *data, const struct wlr_surface *holder,
		const struct wlr_surface *over);
	// Whether this client may drag something for an app now.
	bool (*may_start)(void *data, const struct wl_client *client);
	void *data;
};

// There can be one, which has to exist until the next call. NULL is none.
void poop_drags_set_agent(
	struct poop_drags *drags, const struct poop_drag_agent *agent);

// The surface that gets the pointer when the cursor is over this one. Without a
// drag, that is always the same. NULL is allowed.
struct wlr_surface *poop_drags_find(
	const struct poop_drags *drags, struct wlr_surface *surface);

// Tells where the cursor is, so that the picture is there, too.
void poop_drags_move(struct poop_drags *drags, double x, double y);

// Tells on which surface the user holds a button, and what is below the cursor.
// Both can be NULL. x and y are in the latter. An app with an agent keeps the
// pointer, so its drag learns from here where it is.
void poop_drags_watch(struct poop_drags *drags,
	const struct wlr_surface *holder, struct wlr_surface *over, double x,
	double y, uint32_t time);

// Whether the user has let go, but the agent has not said yet what comes of it.
// Until then, the app keeps the pointer.
bool poop_drags_waits(const struct poop_drags *drags);

// Call this before a button is pressed. Nobody waits any longer then.
void poop_drags_give_up(struct poop_drags *drags);

// Call this when a button was released. A drop ends the drag, but wlroots waits
// until no other button is held either.
void poop_drags_settle(struct poop_drags *drags);

// The app of this client, which is an agent, has let go.
void poop_drags_drop(struct poop_drags *drags, const struct wl_client *client);

// Apps have to be gone. Call this before the seat and the scene are destroyed.
// NULL is allowed.
void poop_drags_destroy(struct poop_drags *drags);

#endif
