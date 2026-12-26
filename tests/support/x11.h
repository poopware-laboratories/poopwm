// X11 apps without X11: a stand-in for our helper, which knows the windows, and
// one for Xwayland, which has their pictures. A test decides which of the two
// is faster.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_X11_H
#define POOP_X11_H

#include "app.h"

#include <stdbool.h>
#include <stdint.h>

struct poopwm_x11_popup_v1;
struct poopwm_x11_server_v1;
struct poopwm_x11_v1;
struct poopwm_x11_window_v1;
struct wl_buffer;
struct wl_display;
struct wl_surface;
struct xwayland_shell_v1;
struct xwayland_surface_v1;

struct poop_x11 {
	struct poop_app helper;
	struct poop_app xwayland;
	struct poopwm_x11_v1 *manager;
	struct poopwm_x11_server_v1 *server;
	struct xwayland_shell_v1 *shell;
	const struct poopwm_x11_window_v1 *focused; // or NULL
	int focus_changes;
	uint32_t below; // what it is that the cursor is over while a button is held
	int below_changes;
	uint32_t serials; // how many are in use
};

// A window, or a popup such as a menu.
struct poop_x11_window {
	struct poop_x11 *x11;
	struct poopwm_x11_window_v1 *window; // NULL for a popup
	struct poopwm_x11_popup_v1 *popup; // NULL for a window
	struct wl_surface *surface; // or NULL without a picture
	struct xwayland_surface_v1 *role;
	struct wl_buffer *buffer;
	uint32_t color; // 0xRRGGBB
	uint32_t serial;
	int x; // what the compositor wants
	int y;
	int width;
	int height;
	bool is_fullscreen;
	int places; // how often it has said so
	int close_requests;
};

// Connects both to the compositor.
void poop_x11_start(struct poop_x11 *x11, struct wl_display *display);

// The test has to forget all windows before.
void poop_x11_stop(struct poop_x11 *x11);

// Until everybody has read everything.
void poop_x11_sync(struct poop_x11 *x11);

// Only the helper knows it so far, and has not opened it.
void poop_x11_prepare(
	struct poop_x11 *x11, struct poop_x11_window *window, uint32_t color);

// The helper asks where the window goes. This is the size that the app wants.
void poop_x11_ask(struct poop_x11_window *window, int width, int height);

// Xwayland has a picture in the size that the compositor wants.
void poop_x11_draw(struct poop_x11_window *window);
void poop_x11_draw_as(struct poop_x11_window *window, int width, int height);

// The helper tells which picture belongs to the window or popup.
void poop_x11_match(struct poop_x11_window *window);

// All of the above.
void poop_x11_open(struct poop_x11 *x11, struct poop_x11_window *window,
	uint32_t color, int width, int height);

// A popup at this place of the layout, of this window, or of none.
void poop_x11_open_popup(struct poop_x11 *x11, struct poop_x11_window *popup,
	const struct poop_x11_window *owner, uint32_t color, int x, int y,
	int width, int height);

// Xwayland destroys the picture. The helper may not know yet.
void poop_x11_erase(struct poop_x11_window *window);

// The helper says that it is gone. Xwayland may still have the picture.
void poop_x11_forget(struct poop_x11_window *window);

// Both.
void poop_x11_close(struct poop_x11_window *window);

#endif
