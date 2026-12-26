#ifndef POOPWM_PLATFORM_XWAYLAND_H
#define POOPWM_PLATFORM_XWAYLAND_H

#include <stdbool.h>
#include <stdint.h>

struct wl_client;
struct wl_display;
struct wlr_surface;

// The pictures of X11 apps. Xwayland names each one with a serial, and so does
// the X server to its window manager. See x11_windows.h for the rest.
struct poop_xwayland;

// Gets data. This server can show a picture now, and has not done that before.
typedef void poop_xwayland_handler(void *data, const struct wl_client *server,
	uint64_t serial, struct wlr_surface *surface);

// NULL without memory. Goes with the display.
struct poop_xwayland *poop_xwayland_create(
	struct wl_display *display, poop_xwayland_handler *handler, void *data);

// From now on, this app is an X server. Nobody else learns about its protocol,
// see sandbox.h. False without memory.
bool poop_xwayland_welcome(struct wl_client *server);

bool poop_xwayland_is_server(const struct wl_client *client);

// The surface with this serial from this server, if it has a picture, or NULL.
struct wlr_surface *poop_xwayland_find(const struct poop_xwayland *xwayland,
	const struct wl_client *server, uint64_t serial);

#endif
