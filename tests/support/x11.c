#include "x11.h"

#include "app.h"
#include "poop_test.h"

#include <wayland-client-core.h>
#include <wayland-client-protocol.h>

#include <poopwm-x11-v1-client-protocol.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <unistd.h>
#include <xwayland-shell-v1-client-protocol.h>

static void handle_focus(void *data, struct poopwm_x11_server_v1 *server,
	struct poopwm_x11_window_v1 *window) {
	(void)server;
	struct poop_x11 *x11 = data;
	x11->focused = window;
	x11->focus_changes++;
}

static void handle_held(
	void *data, struct poopwm_x11_server_v1 *server, uint32_t below) {
	(void)server;
	struct poop_x11 *x11 = data;
	x11->below = below;
	x11->below_changes++;
}

static const struct poopwm_x11_server_v1_listener server_listener = {
	.focus = handle_focus,
	.held = handle_held,
};

static void handle_place(void *data, struct poopwm_x11_window_v1 *resource,
	int32_t x, int32_t y, int32_t width, int32_t height,
	uint32_t is_fullscreen) {
	(void)resource;
	struct poop_x11_window *window = data;
	window->x = x;
	window->y = y;
	window->width = width;
	window->height = height;
	window->is_fullscreen = is_fullscreen != 0;
	window->places++;
}

static void handle_close(void *data, struct poopwm_x11_window_v1 *resource) {
	(void)resource;
	struct poop_x11_window *window = data;
	window->close_requests++;
}

static const struct poopwm_x11_window_v1_listener window_listener = {
	.place = handle_place,
	.close = handle_close,
};

void poop_x11_start(struct poop_x11 *x11, struct wl_display *display) {
	*x11 = (struct poop_x11){0};
	poop_app_start(&x11->helper, display);
	x11->manager = poop_app_bind(&x11->helper, &poopwm_x11_v1_interface, 1);
	int ends[2] = {-1, -1};
	assert_int_equal(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
	x11->server = poopwm_x11_v1_create_server(x11->manager, ends[0]);
	assert_non_null(x11->server);
	(void)poopwm_x11_server_v1_add_listener(x11->server, &server_listener, x11);
	poop_app_sync(&x11->helper);
	assert_false(x11->helper.is_broken);
	(void)close(ends[0]);
	poop_app_start_at(&x11->xwayland, display, ends[1]);
	x11->shell = poop_app_bind(&x11->xwayland, &xwayland_shell_v1_interface, 1);
}

void poop_x11_stop(struct poop_x11 *x11) {
	xwayland_shell_v1_destroy(x11->shell);
	poop_app_stop(&x11->xwayland);
	poopwm_x11_server_v1_destroy(x11->server);
	poopwm_x11_v1_destroy(x11->manager);
	poop_app_stop(&x11->helper);
}

void poop_x11_sync(struct poop_x11 *x11) {
	// What one says can make the compositor tell the other.
	poop_app_sync(&x11->xwayland);
	poop_app_sync(&x11->helper);
	poop_app_sync(&x11->xwayland);
}

void poop_x11_prepare(
	struct poop_x11 *x11, struct poop_x11_window *window, uint32_t color) {
	*window = (struct poop_x11_window){
		.x11 = x11, .color = color, .serial = ++x11->serials};
	window->window = poopwm_x11_server_v1_create_window(x11->server);
	assert_non_null(window->window);
	(void)poopwm_x11_window_v1_add_listener(
		window->window, &window_listener, window);
}

void poop_x11_ask(struct poop_x11_window *window, int width, int height) {
	poopwm_x11_window_v1_open(window->window, width, height);
	poop_x11_sync(window->x11);
}

void poop_x11_draw_as(struct poop_x11_window *window, int width, int height) {
	struct poop_app *xwayland = &window->x11->xwayland;
	struct wl_buffer *before = window->buffer;
	window->buffer = poop_app_paint(xwayland, width, height, window->color);
	if (window->surface == NULL) {
		window->surface = wl_compositor_create_surface(xwayland->compositor);
		assert_non_null(window->surface);
		window->role = xwayland_shell_v1_get_xwayland_surface(
			window->x11->shell, window->surface);
		assert_non_null(window->role);
		xwayland_surface_v1_set_serial(window->role, window->serial, 0);
	}
	wl_surface_attach(window->surface, window->buffer, 0, 0);
	wl_surface_damage_buffer(window->surface, 0, 0, INT32_MAX, INT32_MAX);
	wl_surface_commit(window->surface);
	poop_x11_sync(window->x11);
	if (before != NULL)
		wl_buffer_destroy(before);
}

void poop_x11_draw(struct poop_x11_window *window) {
	// Without a place, there is no size.
	assert_int_not_equal(window->places, 0);
	poop_x11_draw_as(window, window->width, window->height);
}

void poop_x11_match(struct poop_x11_window *window) {
	if (window->window != NULL)
		poopwm_x11_window_v1_set_serial(window->window, 0, window->serial);
	else
		poopwm_x11_popup_v1_set_serial(window->popup, 0, window->serial);
	poop_x11_sync(window->x11);
}

void poop_x11_open(struct poop_x11 *x11, struct poop_x11_window *window,
	uint32_t color, int width, int height) {
	poop_x11_prepare(x11, window, color);
	poop_x11_ask(window, width, height);
	poop_x11_match(window);
	poop_x11_draw(window);
}

void poop_x11_open_popup(struct poop_x11 *x11, struct poop_x11_window *popup,
	const struct poop_x11_window *owner, uint32_t color, int x, int y,
	int width, int height) {
	*popup = (struct poop_x11_window){
		.x11 = x11, .color = color, .serial = ++x11->serials};
	popup->popup = poopwm_x11_server_v1_create_popup(x11->server);
	assert_non_null(popup->popup);
	if (owner != NULL)
		poopwm_x11_popup_v1_set_owner(popup->popup, owner->window);
	poopwm_x11_popup_v1_place(popup->popup, x, y);
	poop_x11_match(popup);
	poop_x11_draw_as(popup, width, height);
}

void poop_x11_erase(struct poop_x11_window *window) {
	xwayland_surface_v1_destroy(window->role);
	wl_surface_destroy(window->surface);
	wl_buffer_destroy(window->buffer);
	window->role = NULL;
	window->surface = NULL;
	window->buffer = NULL;
	poop_x11_sync(window->x11);
}

void poop_x11_forget(struct poop_x11_window *window) {
	if (window->window != NULL)
		poopwm_x11_window_v1_destroy(window->window);
	else
		poopwm_x11_popup_v1_destroy(window->popup);
	window->window = NULL;
	window->popup = NULL;
	poop_x11_sync(window->x11);
}

void poop_x11_close(struct poop_x11_window *window) {
	poop_x11_forget(window);
	poop_x11_erase(window);
}
