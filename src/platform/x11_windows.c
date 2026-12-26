#include "poopwm/platform/x11_windows.h"

#include "poopwm/core/frame.h"
#include "poopwm/core/layout.h"
#include "poopwm/core/pull.h"
#include "poopwm/platform/drag.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/view.h"
#include "poopwm/platform/xwayland.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/edges.h>

#include <poopwm-x11-v1-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

enum { VERSION = 1 };

struct poop_x11_windows {
	struct wl_display *display;
	struct poop_windows *windows;
	struct poop_input *input;
	struct poop_drag_agent agent;
	struct poop_xwayland *xwayland; // goes with the display
	struct wl_global *global;
	struct wl_list servers; // server.link
};

struct server {
	struct wl_list link;
	struct poop_x11_windows *x11;
	struct wl_resource *resource;
	struct wl_client *client; // or NULL if it is gone
	struct wl_listener client_destroy;
	struct wl_list pictures; // picture.link
	const struct x11_window *focused; // or NULL
	const struct picture *held; // on which the user holds a button, or NULL
	enum poopwm_x11_server_v1_below below; // the cursor, while there is one
	bool may_start; // a drag, because an app could want that
};

// What a window and a popup have in common.
struct picture {
	struct wl_list link;
	struct server *server;
	struct wl_resource *resource;
	struct x11_window *window; // or NULL if this is a popup
	struct popup *popup; // or NULL if this is a window
	uint64_t serial; // or 0 if we don't know it yet
	struct wlr_surface *surface; // or NULL while there is nothing to see
	struct wl_listener commit;
	struct wl_listener unmap;
	struct wlr_surface *drop_surface; // of the helper, or NULL
	struct wl_listener drop_surface_destroy;
};

struct x11_window {
	struct picture picture;
	struct poop_view view;
	struct poop_limits limits;
	bool floats;
	struct x11_window *owner; // or NULL
	bool is_modal;
	bool wants_fullscreen;
	bool is_expected; // the app wants to show it
	struct poop_rect place; // which the helper knows
	bool is_fullscreen; // which it knows, too
};

struct popup {
	struct picture picture;
	struct x11_window *owner; // or NULL
	struct wlr_scene_tree *tree; // or NULL while there is nothing to see
	// It shows what an app drags, so the mouse is for what is below it.
	bool is_dragged;
	wlr_scene_buffer_point_accepts_input_func_t accepts; // otherwise
	int x;
	int y;
};

static void handle_destroy(
	struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}

// Windows, as windows.c sees them.

static struct x11_window *window_of(const struct poop_view *view) {
	struct x11_window *window = wl_container_of(view, window, view);
	return window;
}

static struct poop_view_wishes ask(const struct poop_view *view) {
	const struct x11_window *window = window_of(view);
	const struct wlr_surface *surface = window->picture.surface;
	const struct poop_rect *place = &window->place;
	int width = surface != NULL ? surface->current.width : place->width;
	int height = surface != NULL ? surface->current.height : place->height;
	return (struct poop_view_wishes){
		.picture = {0, 0, width, height},
		.limits = window->limits,
		.floats = window->floats,
		.owner = window->owner != NULL ? &window->owner->view : NULL,
		.blocks_owner = window->is_modal,
		.wants_fullscreen = window->wants_fullscreen,
		.fullscreen_output = NULL,
		.is_settled = width == place->width && height == place->height,
	};
}

static void send_place(const struct x11_window *window) {
	const struct poop_rect *place = &window->place;
	poopwm_x11_window_v1_send_place(window->picture.resource, place->x,
		place->y, place->width, place->height, window->is_fullscreen ? 1 : 0);
}

static void place(
	struct poop_view *view, const struct poop_rect *place, bool is_fullscreen) {
	struct x11_window *window = window_of(view);
	const struct poop_rect *known = &window->place;
	if (known->x == place->x && known->y == place->y &&
		known->width == place->width && known->height == place->height &&
		window->is_fullscreen == is_fullscreen)
		return;
	window->place = *place;
	window->is_fullscreen = is_fullscreen;
	send_place(window);
}

static void set_focus(struct poop_view *view, bool has_focus) {
	const struct x11_window *window = window_of(view);
	struct server *server = window->picture.server;
	// Another window of this server can have it already.
	if (!has_focus && server->focused != window)
		return;
	server->focused = has_focus ? window : NULL;
	poopwm_x11_server_v1_send_focus(
		server->resource, has_focus ? window->picture.resource : NULL);
}

// X11 apps don't need to know.
static void set_resizing(struct poop_view *view, bool is_resizing) {
	(void)view;
	(void)is_resizing;
}

static void send_close(struct poop_view *view) {
	poopwm_x11_window_v1_send_close(window_of(view)->picture.resource);
}

static const struct poop_view_calls view_calls = {
	.ask = ask,
	.place = place,
	.set_focus = set_focus,
	.set_resizing = set_resizing,
	.close = send_close,
};

// Pictures come and go.

static void drop_content(struct poop_view *view) {
	wlr_scene_node_destroy(&view->content->node);
	view->content = NULL;
	view->surface = NULL;
}

static bool show_window(struct x11_window *window) {
	struct poop_view *view = &window->view;
	view->content =
		wlr_scene_subsurface_tree_create(view->tree, window->picture.surface);
	if (view->content == NULL)
		return false;
	view->surface = window->picture.surface;
	if (poop_view_open(view))
		return true;
	drop_content(view);
	return false;
}

static void hide_window(struct x11_window *window) {
	poop_view_close(&window->view);
	drop_content(&window->view);
}

static void place_popup(const struct popup *popup) {
	if (popup->tree == NULL)
		return;
	int x = 0;
	int y = 0;
	(void)wlr_scene_node_coords(&popup->tree->node.parent->node, &x, &y);
	wlr_scene_node_set_position(&popup->tree->node, popup->x - x, popup->y - y);
}

static bool show_popup(struct popup *popup) {
	const struct server *server = popup->picture.server;
	struct wlr_scene_tree *parent = poop_windows_popups(server->x11->windows);
	if (popup->owner != NULL)
		parent = popup->owner->view.popups;
	popup->tree =
		wlr_scene_subsurface_tree_create(parent, popup->picture.surface);
	place_popup(popup);
	return popup->tree != NULL;
}

static bool accept_nothing(
	struct wlr_scene_buffer *buffer, double *x, double *y) {
	(void)buffer;
	(void)x;
	(void)y;
	return false;
}

static void let_pass(
	struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	(void)x;
	(void)y;
	struct popup *popup = data;
	popup->accepts = buffer->point_accepts_input;
	buffer->point_accepts_input = accept_nothing;
}

static void stop_passing(
	struct wlr_scene_buffer *buffer, int x, int y, void *data) {
	(void)x;
	(void)y;
	const struct popup *popup = data;
	buffer->point_accepts_input = popup->accepts;
}

static void set_dragged(struct popup *popup, bool is_dragged) {
	if (popup->tree == NULL || popup->is_dragged == is_dragged)
		return;
	popup->is_dragged = is_dragged;
	wlr_scene_node_for_each_buffer(
		&popup->tree->node, is_dragged ? let_pass : stop_passing, popup);
}

static void hide_popup(struct popup *popup) {
	wlr_scene_node_destroy(&popup->tree->node);
	popup->tree = NULL;
	popup->is_dragged = false;
}

static void hide(struct picture *picture) {
	if (picture->surface == NULL)
		return;
	wl_list_remove(&picture->commit.link);
	wl_list_remove(&picture->unmap.link);
	if (picture->window != NULL)
		hide_window(picture->window);
	else
		hide_popup(picture->popup);
	picture->surface = NULL;
	if (picture->server->held == picture)
		picture->server->held = NULL;
}

static void handle_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct picture *picture = wl_container_of(listener, picture, commit);
	if (picture->window != NULL)
		poop_view_drawn(&picture->window->view);
}

static void handle_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct picture *picture = wl_container_of(listener, picture, unmap);
	hide(picture);
}

static void show(struct picture *picture, struct wlr_surface *surface) {
	picture->surface = surface;
	bool has_worked = false;
	if (picture->window != NULL)
		has_worked = show_window(picture->window);
	else
		has_worked = show_popup(picture->popup);
	if (!has_worked) {
		picture->surface = NULL;
		// To disconnect the helper would end all other X11 apps, too.
		if (picture->window != NULL)
			poopwm_x11_window_v1_send_close(picture->resource);
		return;
	}
	picture->commit.notify = handle_commit;
	wl_signal_add(&surface->events.commit, &picture->commit);
	picture->unmap.notify = handle_unmap;
	wl_signal_add(&surface->events.unmap, &picture->unmap);
}

static struct picture *find_picture(
	const struct server *server, uint64_t serial) {
	struct picture *picture = NULL;
	wl_list_for_each(picture, &server->pictures, link) {
		if (picture->serial == serial)
			return picture;
	}
	return NULL;
}

// The picture is there, and perhaps the window is, too.
static void handle_picture(void *data, const struct wl_client *client,
	uint64_t serial, struct wlr_surface *surface) {
	const struct poop_x11_windows *x11 = data;
	const struct server *server = NULL;
	wl_list_for_each(server, &x11->servers, link) {
		struct picture *picture =
			server->client == client ? find_picture(server, serial) : NULL;
		if (picture != NULL)
			show(picture, surface);
	}
}

// The window is there, and perhaps the picture is, too.
static void set_serial(struct picture *picture, uint32_t high, uint32_t low) {
	const struct server *server = picture->server;
	uint64_t serial = (uint64_t)high << 32U | low;
	if (serial == 0 || picture->serial != 0 ||
		find_picture(server, serial) != NULL) {
		wl_resource_post_error(server->resource,
			POOPWM_X11_SERVER_V1_ERROR_SERIAL, "This serial is not possible");
		return;
	}
	picture->serial = serial;
	struct wlr_surface *surface =
		poop_xwayland_find(server->x11->xwayland, server->client, serial);
	if (surface != NULL)
		show(picture, surface);
}

static void change_drop_surface(
	struct picture *picture, struct wlr_surface *surface) {
	if (picture->drop_surface != NULL)
		wl_list_remove(&picture->drop_surface_destroy.link);
	picture->drop_surface = surface;
	if (surface != NULL)
		wl_signal_add(&surface->events.destroy, &picture->drop_surface_destroy);
}

static void handle_drop_surface_destroy(
	struct wl_listener *listener, void *data) {
	(void)data;
	struct picture *picture =
		wl_container_of(listener, picture, drop_surface_destroy);
	change_drop_surface(picture, NULL);
}

static void set_drop_surface(
	struct picture *picture, struct wl_resource *resource) {
	picture->drop_surface_destroy.notify = handle_drop_surface_destroy;
	change_drop_surface(
		picture, resource != NULL ? wlr_surface_from_resource(resource) : NULL);
}

// Nobody can use it after that, but the helper may not know yet.
static void retire(struct picture *picture) {
	hide(picture);
	change_drop_surface(picture, NULL);
	wl_list_remove(&picture->link);
	wl_resource_set_user_data(picture->resource, NULL);
}

static void retire_popup(struct popup *popup) {
	retire(&popup->picture);
	free(popup);
}

static void retire_window(struct x11_window *window) {
	struct picture *picture = NULL;
	wl_list_for_each(picture, &window->picture.server->pictures, link) {
		if (picture->window != NULL && picture->window->owner == window)
			picture->window->owner = NULL;
		if (picture->popup == NULL || picture->popup->owner != window)
			continue;
		hide(picture);
		picture->popup->owner = NULL;
	}
	retire(&window->picture);
	poop_windows_remove(&window->view);
	free(window);
}

// Requests about a window.

static void handle_window_destroy(struct wl_resource *resource) {
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL)
		retire_window(window);
}

static void handle_set_process(
	struct wl_client *client, struct wl_resource *resource, uint32_t pid) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL)
		window->view.pid = (pid_t)pid;
}

static void handle_set_limits(struct wl_client *client,
	struct wl_resource *resource, int32_t min_width, int32_t min_height,
	int32_t max_width, int32_t max_height) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL)
		window->limits = (struct poop_limits){
			.min_width = min_width,
			.min_height = min_height,
			.max_width = max_width,
			.max_height = max_height,
		};
}

static void handle_set_floating(
	struct wl_client *client, struct wl_resource *resource, uint32_t floats) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL)
		window->floats = floats != 0;
}

// NULL if there is none in this server.
static struct x11_window *find_owner(
	const struct server *server, struct wl_resource *resource) {
	struct x11_window *owner =
		resource != NULL ? wl_resource_get_user_data(resource) : NULL;
	return owner != NULL && owner->picture.server == server ? owner : NULL;
}

static bool belongs_to(
	const struct x11_window *window, const struct x11_window *owner) {
	while (window != NULL && window != owner)
		window = window->owner;
	return window != NULL;
}

static void handle_set_owner(struct wl_client *client,
	struct wl_resource *resource, struct wl_resource *owner_resource,
	uint32_t is_modal) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window == NULL)
		return;
	struct x11_window *owner =
		find_owner(window->picture.server, owner_resource);
	if (belongs_to(owner, window)) {
		wl_resource_post_error(window->picture.server->resource,
			POOPWM_X11_SERVER_V1_ERROR_OWNER, "A window belongs to itself");
		return;
	}
	window->owner = owner;
	window->is_modal = owner != NULL && is_modal != 0;
}

static void handle_set_fullscreen(struct wl_client *client,
	struct wl_resource *resource, uint32_t is_fullscreen) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window == NULL)
		return;
	window->wants_fullscreen = is_fullscreen != 0;
	if (window->picture.surface != NULL)
		poop_view_change_fullscreen(&window->view);
}

// False if the helper has made a mistake, which ends it.
static bool is_size(
	const struct x11_window *window, int32_t width, int32_t height) {
	if (width > 0 && height > 0)
		return true;
	wl_resource_post_error(window->picture.server->resource,
		POOPWM_X11_SERVER_V1_ERROR_SIZE, "A size of %dx%d is not possible",
		width, height);
	return false;
}

static void handle_open(struct wl_client *client, struct wl_resource *resource,
	int32_t width, int32_t height) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window == NULL || !is_size(window, width, height))
		return;
	if (window->is_expected) {
		wl_resource_post_error(window->picture.server->resource,
			POOPWM_X11_SERVER_V1_ERROR_ORDER, "The window has opened already");
		return;
	}
	window->is_expected = true;
	poop_view_expect(&window->view);
	const struct poop_view_plan plan = poop_view_make_plan(&window->view);
	window->place = plan.place;
	window->is_fullscreen = plan.is_fullscreen;
	if (plan.has_choice)
		window->place = poop_frame_center(plan.place, width, height);
	send_place(window);
}

static void handle_set_window_serial(struct wl_client *client,
	struct wl_resource *resource, uint32_t high, uint32_t low) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window == NULL)
		return;
	if (!window->is_expected) {
		wl_resource_post_error(window->picture.server->resource,
			POOPWM_X11_SERVER_V1_ERROR_ORDER, "The window has not opened yet");
		return;
	}
	set_serial(&window->picture, high, low);
}

static void handle_resize(struct wl_client *client,
	struct wl_resource *resource, int32_t width, int32_t height) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window == NULL || !is_size(window, width, height))
		return;
	const struct poop_rect before = window->place;
	if (window->picture.surface != NULL)
		poop_view_resize(&window->view, width, height);
	const struct poop_rect *now = &window->place;
	if (window->is_expected && now->x == before.x && now->y == before.y &&
		now->width == before.width && now->height == before.height)
		send_place(window);
}

static void handle_take(
	struct wl_client *client, struct wl_resource *resource, uint32_t sides) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	static const uint32_t all = (uint32_t)WLR_EDGE_LEFT |
		(uint32_t)WLR_EDGE_RIGHT | (uint32_t)WLR_EDGE_TOP |
		(uint32_t)WLR_EDGE_BOTTOM;
	if (window != NULL && window->picture.surface != NULL)
		poop_view_take(&window->view, 0, sides & all);
}

static void handle_ask_for_focus(
	struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL && window->picture.surface != NULL)
		poop_view_ask_for_focus(&window->view);
}

static void handle_set_window_drop_surface(struct wl_client *client,
	struct wl_resource *resource, struct wl_resource *surface) {
	(void)client;
	struct x11_window *window = wl_resource_get_user_data(resource);
	if (window != NULL)
		set_drop_surface(&window->picture, surface);
}

static const struct poopwm_x11_window_v1_interface window_calls = {
	.destroy = handle_destroy,
	.set_process = handle_set_process,
	.set_limits = handle_set_limits,
	.set_floating = handle_set_floating,
	.set_owner = handle_set_owner,
	.set_fullscreen = handle_set_fullscreen,
	.open = handle_open,
	.set_serial = handle_set_window_serial,
	.resize = handle_resize,
	.take = handle_take,
	.ask_for_focus = handle_ask_for_focus,
	.set_drop_surface = handle_set_window_drop_surface,
};

// Requests about a popup.

static void handle_popup_destroy(struct wl_resource *resource) {
	struct popup *popup = wl_resource_get_user_data(resource);
	if (popup != NULL)
		retire_popup(popup);
}

static void handle_set_popup_owner(struct wl_client *client,
	struct wl_resource *resource, struct wl_resource *owner) {
	(void)client;
	struct popup *popup = wl_resource_get_user_data(resource);
	if (popup != NULL && popup->tree == NULL)
		popup->owner = find_owner(popup->picture.server, owner);
}

static void handle_place_popup(struct wl_client *client,
	struct wl_resource *resource, int32_t x, int32_t y) {
	(void)client;
	struct popup *popup = wl_resource_get_user_data(resource);
	if (popup == NULL)
		return;
	const struct picture *held = popup->picture.server->held;
	if (held != NULL && held != &popup->picture &&
		(popup->x != x || popup->y != y))
		set_dragged(popup, true);
	popup->x = x;
	popup->y = y;
	place_popup(popup);
}

static void handle_set_popup_serial(struct wl_client *client,
	struct wl_resource *resource, uint32_t high, uint32_t low) {
	(void)client;
	struct popup *popup = wl_resource_get_user_data(resource);
	if (popup != NULL)
		set_serial(&popup->picture, high, low);
}

static void handle_set_popup_drop_surface(struct wl_client *client,
	struct wl_resource *resource, struct wl_resource *surface) {
	(void)client;
	struct popup *popup = wl_resource_get_user_data(resource);
	if (popup != NULL)
		set_drop_surface(&popup->picture, surface);
}

static const struct poopwm_x11_popup_v1_interface popup_calls = {
	.destroy = handle_destroy,
	.set_owner = handle_set_popup_owner,
	.place = handle_place_popup,
	.set_serial = handle_set_popup_serial,
	.set_drop_surface = handle_set_popup_drop_surface,
};

// X servers.

static void add_picture(struct server *server, struct picture *picture,
	struct wl_resource *for_it) {
	picture->server = server;
	picture->resource = for_it;
	wl_list_insert(&server->pictures, &picture->link);
}

// If the X server is gone already, nothing comes of the window.
static void handle_create_window(
	struct wl_client *client, struct wl_resource *resource, uint32_t id) {
	struct server *server = wl_resource_get_user_data(resource);
	struct wl_resource *created = wl_resource_create(client,
		&poopwm_x11_window_v1_interface, wl_resource_get_version(resource), id);
	if (created == NULL) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(
		created, &window_calls, NULL, handle_window_destroy);
	if (server->client == NULL)
		return;
	struct x11_window *window = calloc(1, sizeof(*window));
	if (window != NULL) {
		window->picture.window = window;
		window->view.calls = &view_calls;
		window->view.client = server->client;
		window->view.has_company = true;
	}
	if (window == NULL ||
		!poop_windows_add(server->x11->windows, &window->view)) {
		free(window);
		wl_client_post_no_memory(client);
		return;
	}
	add_picture(server, &window->picture, created);
	wl_resource_set_user_data(created, window);
}

static void handle_create_popup(
	struct wl_client *client, struct wl_resource *resource, uint32_t id) {
	struct server *server = wl_resource_get_user_data(resource);
	struct popup *popup = calloc(1, sizeof(*popup));
	struct wl_resource *created = NULL;
	if (popup != NULL)
		created = wl_resource_create(client, &poopwm_x11_popup_v1_interface,
			wl_resource_get_version(resource), id);
	if (created == NULL) {
		free(popup);
		wl_client_post_no_memory(client);
		return;
	}
	popup->picture.popup = popup;
	add_picture(server, &popup->picture, created);
	wl_resource_set_implementation(
		created, &popup_calls, popup, handle_popup_destroy);
}

static void handle_drop(
	struct wl_client *client, struct wl_resource *resource) {
	const struct server *server = wl_resource_get_user_data(resource);
	poop_input_drop(server->x11->input, client);
}

static const struct poopwm_x11_server_v1_interface server_calls = {
	.destroy = handle_destroy,
	.create_window = handle_create_window,
	.create_popup = handle_create_popup,
	.drop = handle_drop,
};

static void retire_all(const struct server *server) {
	struct picture *picture = NULL;
	struct picture *next = NULL;
	// Popups first, because they can belong to windows.
	wl_list_for_each_safe(picture, next, &server->pictures, link) {
		if (picture->popup != NULL)
			retire_popup(picture->popup);
	}
	wl_list_for_each_safe(picture, next, &server->pictures, link)
		retire_window(picture->window);
}

static void handle_client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct server *server = wl_container_of(listener, server, client_destroy);
	retire_all(server);
	wl_list_remove(&server->client_destroy.link);
	server->client = NULL;
}

static void handle_server_destroy(struct wl_resource *resource) {
	struct server *server = wl_resource_get_user_data(resource);
	if (server->client != NULL)
		wl_client_destroy(server->client);
	retire_all(server); // what the helper has added since
	wl_list_remove(&server->link);
	free(server);
}

static void handle_create_server(struct wl_client *client,
	struct wl_resource *resource, uint32_t id, int32_t connection) {
	struct poop_x11_windows *x11 = wl_resource_get_user_data(resource);
	struct server *server = calloc(1, sizeof(*server));
	struct wl_resource *created = NULL;
	if (server != NULL)
		created = wl_resource_create(client, &poopwm_x11_server_v1_interface,
			wl_resource_get_version(resource), id);
	if (created != NULL)
		server->client = wl_client_create(x11->display, connection);
	if (server == NULL || server->client == NULL)
		close(connection);
	if (server == NULL || server->client == NULL ||
		!poop_xwayland_welcome(server->client)) {
		if (server != NULL && server->client != NULL)
			wl_client_destroy(server->client);
		free(server);
		wl_client_post_no_memory(client);
		return;
	}
	server->x11 = x11;
	server->resource = created;
	server->client_destroy.notify = handle_client_destroy;
	wl_client_add_destroy_listener(server->client, &server->client_destroy);
	wl_list_init(&server->pictures);
	wl_list_insert(&x11->servers, &server->link);
	wl_resource_set_implementation(
		created, &server_calls, server, handle_server_destroy);
}

static const struct poopwm_x11_v1_interface calls = {
	.destroy = handle_destroy,
	.create_server = handle_create_server,
};

static void handle_bind(
	struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *resource =
		wl_resource_create(client, &poopwm_x11_v1_interface, (int)version, id);
	if (resource == NULL) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &calls, data, NULL);
}

// Drag and drop.

static const struct picture *find_shown(
	const struct server *server, const struct wlr_surface *surface) {
	const struct picture *picture = NULL;
	if (surface == NULL)
		return NULL;
	wl_list_for_each(picture, &server->pictures, link) {
		if (picture->surface == surface)
			return picture;
	}
	return NULL;
}

static struct wlr_surface *find_drop(void *data, struct wlr_surface *surface) {
	const struct poop_x11_windows *x11 = data;
	const struct server *server = NULL;
	wl_list_for_each(server, &x11->servers, link) {
		const struct picture *picture = find_shown(server, surface);
		if (picture != NULL && picture->drop_surface != NULL)
			return picture->drop_surface;
	}
	return surface;
}

static void take_back_popups(const struct server *server) {
	const struct picture *picture = NULL;
	wl_list_for_each(picture, &server->pictures, link) {
		if (picture->popup != NULL)
			set_dragged(picture->popup, false);
	}
}

static void handle_held(void *data, const struct wlr_surface *holder,
	const struct wlr_surface *over) {
	const struct poop_x11_windows *x11 = data;
	struct server *server = NULL;
	wl_list_for_each(server, &x11->servers, link) {
		enum poopwm_x11_server_v1_below below =
			POOPWM_X11_SERVER_V1_BELOW_NOTHING;
		server->held = find_shown(server, holder);
		if (server->held == NULL)
			take_back_popups(server);
		else if (find_shown(server, over) != NULL)
			below = POOPWM_X11_SERVER_V1_BELOW_ITSELF;
		else
			below = POOPWM_X11_SERVER_V1_BELOW_OTHER;
		// Some apps only say what they drag when the user has let go already.
		if (holder != NULL)
			server->may_start = below == POOPWM_X11_SERVER_V1_BELOW_OTHER;
		if (server->below != below)
			poopwm_x11_server_v1_send_held(server->resource, below);
		server->below = below;
	}
}

static bool may_start(void *data, const struct wl_client *client) {
	const struct poop_x11_windows *x11 = data;
	const struct server *server = NULL;
	wl_list_for_each(server, &x11->servers, link) {
		if (server->may_start &&
			wl_resource_get_client(server->resource) == client)
			return true;
	}
	return false;
}

struct poop_x11_windows *poop_x11_windows_create(struct wl_display *display,
	struct poop_windows *windows, struct poop_input *input) {
	struct poop_x11_windows *x11 = calloc(1, sizeof(*x11));
	if (x11 == NULL)
		return NULL;
	x11->display = display;
	x11->windows = windows;
	x11->input = input;
	wl_list_init(&x11->servers);
	x11->xwayland = poop_xwayland_create(display, handle_picture, x11);
	if (x11->xwayland != NULL)
		x11->global = wl_global_create(
			display, &poopwm_x11_v1_interface, VERSION, x11, handle_bind);
	if (x11->global == NULL) {
		free(x11);
		return NULL;
	}
	x11->agent = (struct poop_drag_agent){.find = find_drop,
		.held = handle_held,
		.may_start = may_start,
		.data = x11};
	poop_input_set_drag_agent(input, &x11->agent);
	return x11;
}

void poop_x11_windows_destroy(struct poop_x11_windows *x11) {
	if (x11 == NULL)
		return;
	poop_input_set_drag_agent(x11->input, NULL);
	wl_global_destroy(x11->global);
	free(x11);
}
