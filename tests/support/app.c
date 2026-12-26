#include "app.h"

#include "exchange.h"
#include "extras.h"
#include "poop_test.h"
#include "scaling.h"

#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wayland-util.h>

#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <xdg-decoration-unstable-v1-client-protocol.h>
#include <xdg-dialog-v1-client-protocol.h>
#include <xdg-shell-client-protocol.h>
#include <xkbcommon/xkbcommon.h>

enum {
	PATIENCE = 1000,
	BYTES_PER_PIXEL = 4,
	XKB_OFFSET = 8, // from the numbers of Linux to those of X11
};

static void append(char *text, size_t size, char sign, uint32_t number) {
	size_t length = strlen(text);
	(void)snprintf(
		text + length, size - length, "%c%u ", sign, (unsigned)number);
}

static void handle_enter(void *data, struct wl_pointer *pointer,
	uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	(void)pointer;
	struct poop_app *app = data;
	app->serial = serial;
	app->pointed = surface;
	app->x = wl_fixed_to_int(x);
	app->y = wl_fixed_to_int(y);
}

static void handle_leave(void *data, struct wl_pointer *pointer,
	uint32_t serial, struct wl_surface *surface) {
	(void)pointer;
	(void)serial;
	struct poop_app *app = data;
	if (surface != NULL)
		assert_ptr_equal(surface, app->pointed);
	app->pointed = NULL;
}

static void handle_motion(void *data, struct wl_pointer *pointer, uint32_t time,
	wl_fixed_t x, wl_fixed_t y) {
	(void)pointer;
	(void)time;
	struct poop_app *app = data;
	assert_non_null(app->pointed);
	app->x = wl_fixed_to_int(x);
	app->y = wl_fixed_to_int(y);
}

static void handle_button(void *data, struct wl_pointer *pointer,
	uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
	(void)pointer;
	(void)time;
	struct poop_app *app = data;
	app->serial = serial;
	append(app->clicks, sizeof(app->clicks),
		state == WL_POINTER_BUTTON_STATE_PRESSED ? '+' : '-', button);
}

static void ignore_axis(void *data, struct wl_pointer *pointer, uint32_t time,
	uint32_t axis, wl_fixed_t value) {
	(void)data;
	(void)pointer;
	(void)time;
	(void)axis;
	(void)value;
}

static void handle_frame(void *data, struct wl_pointer *pointer) {
	(void)pointer;
	struct poop_app *app = data;
	app->frames++;
}

static const struct wl_pointer_listener pointer_listener = {
	.enter = handle_enter,
	.leave = handle_leave,
	.motion = handle_motion,
	.button = handle_button,
	.axis = ignore_axis,
	.frame = handle_frame,
};

static void handle_keymap(void *data, struct wl_keyboard *keyboard,
	uint32_t format, int32_t fd, uint32_t size) {
	(void)keyboard;
	struct poop_app *app = data;
	free(app->layout);
	app->layout = NULL;
	if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		app->layout = malloc(size);
		assert_non_null(app->layout);
		assert_int_equal(pread(fd, app->layout, size, 0), size);
	}
	close(fd);
}

static void handle_focus(void *data, struct wl_keyboard *keyboard,
	uint32_t serial, struct wl_surface *surface, struct wl_array *keys) {
	(void)keyboard;
	struct poop_app *app = data;
	app->serial = serial;
	app->focused = surface;
	app->entries++;
	const uint32_t *held = keys->data;
	for (size_t i = 0; i < keys->size / sizeof(*held); i++)
		append(app->keys, sizeof(app->keys), '=', held[i]);
}

static void handle_focus_lost(void *data, struct wl_keyboard *keyboard,
	uint32_t serial, struct wl_surface *surface) {
	(void)keyboard;
	(void)serial;
	struct poop_app *app = data;
	// If the last keyboard goes, wlroots says so once for each app.
	if (surface != NULL && app->focused != NULL)
		assert_ptr_equal(surface, app->focused);
	app->focused = NULL;
}

// Adds what the key means to the text.
static void type(struct poop_app *app, uint32_t key) {
	if (app->layout == NULL)
		return;
	struct xkb_context *context =
		xkb_context_new(XKB_CONTEXT_NO_DEFAULT_INCLUDES);
	assert_non_null(context);
	struct xkb_keymap *keymap = xkb_keymap_new_from_string(context, app->layout,
		XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
	assert_non_null(keymap);
	struct xkb_state *state = xkb_state_new(keymap);
	assert_non_null(state);
	(void)xkb_state_update_mask(
		state, app->depressed, app->latched, app->locked, 0, 0, app->group);
	size_t length = strlen(app->typed);
	(void)xkb_state_key_get_utf8(state, key + XKB_OFFSET, app->typed + length,
		sizeof(app->typed) - length);
	xkb_state_unref(state);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
}

static void handle_key(void *data, struct wl_keyboard *keyboard,
	uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
	(void)keyboard;
	(void)time;
	struct poop_app *app = data;
	app->serial = serial;
	bool is_press = state == WL_KEYBOARD_KEY_STATE_PRESSED;
	append(app->keys, sizeof(app->keys), is_press ? '+' : '-', key);
	if (is_press)
		type(app, key);
}

static void handle_modifiers(void *data, struct wl_keyboard *keyboard,
	uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked,
	uint32_t group) {
	(void)keyboard;
	(void)serial;
	struct poop_app *app = data;
	app->depressed = depressed;
	app->latched = latched;
	app->locked = locked;
	app->group = group;
}

static void handle_repetition(
	void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay) {
	(void)keyboard;
	(void)delay;
	struct poop_app *app = data;
	app->repetitions = rate;
}

static const struct wl_keyboard_listener keyboard_listener = {
	.keymap = handle_keymap,
	.enter = handle_focus,
	.leave = handle_focus_lost,
	.key = handle_key,
	.modifiers = handle_modifiers,
	.repeat_info = handle_repetition,
};

static void handle_capabilities(
	void *data, struct wl_seat *seat, uint32_t capabilities) {
	struct poop_app *app = data;
	bool has_pointer =
		(capabilities & (uint32_t)WL_SEAT_CAPABILITY_POINTER) != 0;
	if (has_pointer && app->pointer == NULL) {
		app->pointer = wl_seat_get_pointer(seat);
		assert_non_null(app->pointer);
		(void)wl_pointer_add_listener(app->pointer, &pointer_listener, app);
	} else if (!has_pointer && app->pointer != NULL) {
		wl_pointer_destroy(app->pointer);
		app->pointer = NULL;
		app->pointed = NULL;
	}
	bool has_keyboard =
		(capabilities & (uint32_t)WL_SEAT_CAPABILITY_KEYBOARD) != 0;
	if (has_keyboard && app->keyboard == NULL) {
		app->keyboard = wl_seat_get_keyboard(seat);
		assert_non_null(app->keyboard);
		(void)wl_keyboard_add_listener(app->keyboard, &keyboard_listener, app);
	} else if (!has_keyboard && app->keyboard != NULL) {
		wl_keyboard_destroy(app->keyboard);
		app->keyboard = NULL;
		app->focused = NULL;
	}
}

static void ignore_name(void *data, struct wl_seat *seat, const char *name) {
	(void)data;
	(void)seat;
	(void)name;
}

static const struct wl_seat_listener seat_listener = {
	.capabilities = handle_capabilities,
	.name = ignore_name,
};

static void answer_ping(
	void *data, struct xdg_wm_base *shell, uint32_t serial) {
	(void)data;
	xdg_wm_base_pong(shell, serial);
}

static const struct xdg_wm_base_listener shell_listener = {
	.ping = answer_ping,
};

// wlroots has the protocol of KDE, but no header of it for apps.
extern const struct wl_interface
	org_kde_kwin_server_decoration_manager_interface;

struct older_listener {
	void (*default_mode)(void *data, struct wl_proxy *manager, uint32_t mode);
};

static void handle_older_mode(
	void *data, struct wl_proxy *manager, uint32_t mode) {
	(void)manager;
	struct poop_app *app = data;
	app->older_mode = mode;
}

static const struct older_listener older_listener = {
	.default_mode = handle_older_mode,
};

static void handle_global(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	struct poop_app *app = data;
	if (strcmp(interface, "wl_compositor") == 0) {
		app->compositor =
			wl_registry_bind(registry, name, &wl_compositor_interface, 6);
	} else if (strcmp(interface, "wl_shm") == 0) {
		app->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, "wl_seat") == 0) {
		app->seat = wl_registry_bind(registry, name, &wl_seat_interface, 5);
		(void)wl_seat_add_listener(app->seat, &seat_listener, app);
	} else if (strcmp(interface, "xdg_wm_base") == 0) {
		app->shell =
			wl_registry_bind(registry, name, &xdg_wm_base_interface, version);
		(void)xdg_wm_base_add_listener(app->shell, &shell_listener, app);
	} else if (strcmp(interface, "zxdg_decoration_manager_v1") == 0) {
		app->decorations = wl_registry_bind(
			registry, name, &zxdg_decoration_manager_v1_interface, 1);
	} else if (strcmp(interface, "org_kde_kwin_server_decoration_manager") ==
		0) {
		app->older_decorations = wl_registry_bind(registry, name,
			&org_kde_kwin_server_decoration_manager_interface, 1);
		(void)wl_proxy_add_listener(
			app->older_decorations, (void (**)(void))&older_listener, app);
	}
	poop_exchange_bind(&app->exchange, registry, name, interface);
	poop_scaling_bind(&app->scaling, registry, name, interface);
	poop_extras_bind(&app->extras, registry, name, interface);
}

static void ignore_removal(
	void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = handle_global,
	.global_remove = ignore_removal,
};

// Lets both sides read what is there, without waiting.
static void take_turns(struct poop_app *app) {
	(void)wl_display_flush(app->display);
	assert_int_equal(
		wl_event_loop_dispatch(wl_display_get_event_loop(app->server), 0), 0);
	wl_display_flush_clients(app->server);
	while (wl_display_prepare_read(app->display) != 0)
		(void)wl_display_dispatch_pending(app->display);
	struct pollfd ready = {
		.fd = wl_display_get_fd(app->display), .events = POLLIN};
	if (poll(&ready, 1, 0) > 0)
		(void)wl_display_read_events(app->display);
	else
		wl_display_cancel_read(app->display);
	(void)wl_display_dispatch_pending(app->display);
	if (wl_display_get_error(app->display) != 0)
		app->is_broken = true;
}

static void handle_done(
	void *data, struct wl_callback *callback, uint32_t serial) {
	(void)callback;
	(void)serial;
	bool *is_done = data;
	*is_done = true;
}

static const struct wl_callback_listener callback_listener = {
	.done = handle_done,
};

void poop_app_sync(struct poop_app *app) {
	// The first answer may lead to more to say, such as the size of a window.
	for (int i = 0; i < 2 && !app->is_broken; i++) {
		bool is_done = false;
		struct wl_callback *callback = wl_display_sync(app->display);
		assert_non_null(callback);
		(void)wl_callback_add_listener(callback, &callback_listener, &is_done);
		for (int turns = 0; turns < PATIENCE && !is_done && !app->is_broken;
			turns++)
			take_turns(app);
		wl_callback_destroy(callback);
		assert_true(is_done || app->is_broken);
	}
}

// Something that an app looks for among what the compositor offers.
struct search {
	const struct wl_interface *interface;
	uint32_t version;
	void *found;
};

static void compare_global(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	struct search *search = data;
	if (strcmp(interface, search->interface->name) != 0)
		return;
	assert_int_equal(version, search->version);
	search->found =
		wl_registry_bind(registry, name, search->interface, search->version);
}

static const struct wl_registry_listener search_listener = {
	.global = compare_global,
	.global_remove = ignore_removal,
};

void *poop_app_bind(struct poop_app *app, const struct wl_interface *interface,
	uint32_t version) {
	struct search search = {.interface = interface, .version = version};
	struct wl_registry *registry = wl_display_get_registry(app->display);
	assert_non_null(registry);
	(void)wl_registry_add_listener(registry, &search_listener, &search);
	poop_app_sync(app);
	wl_registry_destroy(registry);
	assert_non_null(search.found);
	return search.found;
}

void poop_app_start_at(
	struct poop_app *app, struct wl_display *server, int socket) {
	*app = (struct poop_app){.server = server, .exchange.app = app};
	app->display = wl_display_connect_to_fd(socket);
	assert_non_null(app->display);
	app->registry = wl_display_get_registry(app->display);
	assert_non_null(app->registry);
	(void)wl_registry_add_listener(app->registry, &registry_listener, app);
	poop_app_sync(app);
	assert_false(app->is_broken);
}

void poop_app_start(struct poop_app *app, struct wl_display *server) {
	int sockets[2] = {-1, -1};
	assert_int_equal(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets), 0);
	struct wl_client *client = wl_client_create(server, sockets[0]);
	assert_non_null(client);
	poop_app_start_at(app, server, sockets[1]);
	app->client = client;
}

// Lets the compositor notice that the app is gone.
static void leave(const struct poop_app *app) {
	for (int i = 0; i < 2; i++)
		(void)wl_event_loop_dispatch(wl_display_get_event_loop(app->server), 0);
}

void poop_app_crash(struct poop_app *app) {
	(void)shutdown(wl_display_get_fd(app->display), SHUT_RDWR);
	app->is_broken = true;
	leave(app);
}

void poop_app_stop(struct poop_app *app) {
	while (app->windows != NULL)
		poop_app_close(app->windows);
	poop_exchange_finish(&app->exchange);
	poop_scaling_finish(&app->scaling);
	poop_extras_finish(&app->extras);
	if (app->cursor != NULL)
		wl_surface_destroy(app->cursor);
	if (app->cursor_buffer != NULL)
		wl_buffer_destroy(app->cursor_buffer);
	if (app->older_decorations != NULL)
		wl_proxy_destroy(app->older_decorations);
	if (app->pointer != NULL)
		wl_pointer_destroy(app->pointer);
	if (app->keyboard != NULL)
		wl_keyboard_destroy(app->keyboard);
	free(app->layout);
	if (app->decorations != NULL)
		zxdg_decoration_manager_v1_destroy(app->decorations);
	if (app->shell != NULL)
		xdg_wm_base_destroy(app->shell);
	if (app->seat != NULL)
		wl_seat_destroy(app->seat);
	if (app->shm != NULL)
		wl_shm_destroy(app->shm);
	if (app->compositor != NULL)
		wl_compositor_destroy(app->compositor);
	wl_registry_destroy(app->registry);
	wl_display_disconnect(app->display);
	if (!app->is_broken)
		leave(app);
	*app = (struct poop_app){0};
}

static void handle_surface_configure(
	void *data, struct xdg_surface *surface, uint32_t serial) {
	struct poop_app_window *window = data;
	window->configures++;
	xdg_surface_ack_configure(surface, serial);
}

static const struct xdg_surface_listener surface_listener = {
	.configure = handle_surface_configure,
};

static void handle_toplevel_configure(void *data, struct xdg_toplevel *toplevel,
	int32_t width, int32_t height, struct wl_array *states) {
	(void)toplevel;
	struct poop_app_window *window = data;
	window->width = width;
	window->height = height;
	window->is_active = false;
	window->is_tiled = false;
	window->is_fullscreen = false;
	window->is_resizing = false;
	const uint32_t *state = states->data;
	for (size_t i = 0; i < states->size / sizeof(*state); i++) {
		if (state[i] == XDG_TOPLEVEL_STATE_ACTIVATED)
			window->is_active = true;
		if (state[i] == XDG_TOPLEVEL_STATE_TILED_LEFT)
			window->is_tiled = true;
		if (state[i] == XDG_TOPLEVEL_STATE_FULLSCREEN)
			window->is_fullscreen = true;
		if (state[i] == XDG_TOPLEVEL_STATE_RESIZING)
			window->is_resizing = true;
	}
}

static void handle_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
	(void)toplevel;
	struct poop_app_window *window = data;
	window->is_asked_to_close = true;
}

static void handle_bounds(
	void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height) {
	(void)toplevel;
	struct poop_app_window *window = data;
	window->bounds_width = width;
	window->bounds_height = height;
}

static void handle_window_capabilities(
	void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities) {
	(void)toplevel;
	struct poop_app_window *window = data;
	const uint32_t *capability = capabilities->data;
	window->capability_count = (int)(capabilities->size / sizeof(*capability));
	window->can_be_fullscreen = false;
	for (int i = 0; i < window->capability_count; i++)
		if (capability[i] == XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN)
			window->can_be_fullscreen = true;
}

static const struct xdg_toplevel_listener toplevel_listener = {
	.configure = handle_toplevel_configure,
	.close = handle_toplevel_close,
	.configure_bounds = handle_bounds,
	.wm_capabilities = handle_window_capabilities,
};

static void handle_mode(
	void *data, struct zxdg_toplevel_decoration_v1 *decoration, uint32_t mode) {
	(void)decoration;
	struct poop_app_window *window = data;
	window->decoration_mode = mode;
}

static const struct zxdg_toplevel_decoration_v1_listener decoration_listener = {
	.configure = handle_mode,
};

static void create_surface(
	struct poop_app *app, struct poop_app_window *window) {
	*window = (struct poop_app_window){.app = app, .next = app->windows};
	app->windows = window;
	assert_non_null(app->compositor);
	assert_non_null(app->shell);
	window->surface = wl_compositor_create_surface(app->compositor);
	assert_non_null(window->surface);
	window->xdg_surface =
		xdg_wm_base_get_xdg_surface(app->shell, window->surface);
	assert_non_null(window->xdg_surface);
	(void)xdg_surface_add_listener(
		window->xdg_surface, &surface_listener, window);
	poop_scaling_watch(&app->scaling, &window->scaling, window->surface);
}

static void create_toplevel(
	struct poop_app *app, struct poop_app_window *window) {
	create_surface(app, window);
	window->toplevel = xdg_surface_get_toplevel(window->xdg_surface);
	assert_non_null(window->toplevel);
	(void)xdg_toplevel_add_listener(
		window->toplevel, &toplevel_listener, window);
	if (app->decorations != NULL) {
		window->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(
			app->decorations, window->toplevel);
		(void)zxdg_toplevel_decoration_v1_add_listener(
			window->decoration, &decoration_listener, window);
	}
}

void poop_app_prepare(struct poop_app *app, struct poop_app_window *window) {
	create_toplevel(app, window);
	wl_surface_commit(window->surface);
	poop_app_sync(app);
}

// Announces the window, and draws it in the size that the compositor wants. If
// that is none, it is this one.
static void show_first_picture(
	struct poop_app_window *window, uint32_t color, int width, int height) {
	wl_surface_commit(window->surface);
	poop_app_sync(window->app);
	window->color = color;
	if (window->app->is_broken)
		return;
	assert_int_equal(window->configures, 1);
	poop_app_draw(window, window->width > 0 ? window->width : width,
		window->height > 0 ? window->height : height);
}

void poop_app_open(
	struct poop_app *app, struct poop_app_window *window, uint32_t color) {
	create_toplevel(app, window);
	show_first_picture(window, color, 100, 100);
}

void poop_app_open_dialog(struct poop_app *app, struct poop_app_window *owner,
	struct poop_app_window *dialog, uint32_t color, int width, int height) {
	create_toplevel(app, dialog);
	if (owner != NULL)
		xdg_toplevel_set_parent(dialog->toplevel, owner->toplevel);
	show_first_picture(dialog, color, width, height);
}

void poop_app_open_foreign_dialog(struct poop_app *app, const char *handle,
	int version, struct poop_app_window *dialog, uint32_t color, int width,
	int height) {
	create_toplevel(app, dialog);
	poop_app_belong_to(dialog, handle, version);
	show_first_picture(dialog, color, width, height);
}

void poop_app_open_fixed(struct poop_app *app, struct poop_app_window *window,
	uint32_t color, int width, int height) {
	create_toplevel(app, window);
	xdg_toplevel_set_min_size(
		window->toplevel, width > 0 ? width : 10, height > 0 ? height : 10);
	xdg_toplevel_set_max_size(window->toplevel, width, height);
	show_first_picture(
		window, color, width > 0 ? width : 100, height > 0 ? height : 100);
}

static void handle_popup_configure(void *data, struct xdg_popup *popup,
	int32_t x, int32_t y, int32_t width, int32_t height) {
	(void)popup;
	struct poop_app_window *window = data;
	window->x = x;
	window->y = y;
	window->width = width;
	window->height = height;
}

static void handle_popup_done(void *data, struct xdg_popup *popup) {
	(void)popup;
	struct poop_app_window *window = data;
	window->is_asked_to_close = true;
}

static void ignore_reposition(
	void *data, struct xdg_popup *popup, uint32_t token) {
	(void)data;
	(void)popup;
	(void)token;
}

static const struct xdg_popup_listener popup_listener = {
	.configure = handle_popup_configure,
	.popup_done = handle_popup_done,
	.repositioned = ignore_reposition,
};

// Below the point at x and y.
static struct xdg_positioner *create_positioner(
	struct xdg_wm_base *shell, int x, int y, int width, int height) {
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(shell);
	assert_non_null(positioner);
	xdg_positioner_set_size(positioner, width, height);
	xdg_positioner_set_anchor_rect(positioner, x, y, 1, 1);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
	xdg_positioner_set_constraint_adjustment(positioner,
		(uint32_t)XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X |
			(uint32_t)XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
	return positioner;
}

void poop_app_move_menu(struct poop_app_window *menu, int x, int y) {
	struct xdg_positioner *positioner =
		create_positioner(menu->app->shell, x, y, menu->width, menu->height);
	xdg_popup_reposition(menu->popup, positioner, 0);
	xdg_positioner_destroy(positioner);
	poop_app_sync(menu->app);
	wl_surface_commit(menu->surface);
	poop_app_sync(menu->app);
}

void poop_app_open_menu(struct poop_app_window *parent,
	struct poop_app_window *menu, int x, int y, int width, int height,
	bool grab) {
	struct poop_app *app = parent->app;
	create_surface(app, menu);
	struct xdg_positioner *positioner =
		create_positioner(app->shell, x, y, width, height);
	menu->popup = xdg_surface_get_popup(
		menu->xdg_surface, parent->xdg_surface, positioner);
	assert_non_null(menu->popup);
	xdg_positioner_destroy(positioner);
	(void)xdg_popup_add_listener(menu->popup, &popup_listener, menu);
	if (grab)
		xdg_popup_grab(menu->popup, app->seat, app->serial);
	wl_surface_commit(menu->surface);
	poop_app_sync(app);
	if (app->is_broken || menu->configures == 0)
		return;
	menu->color = 0xffffff;
	poop_app_draw(menu, menu->width, menu->height);
}

// One color, with a black shadow around it that is part of the size.
// The columns have the two colors in turn.
static struct wl_buffer *create_buffer(struct wl_shm *shm, int width,
	int height, const uint32_t colors[2], int shadow) {
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	assert_non_null(runtime_dir);
	char path[256];
	(void)snprintf(path, sizeof(path), "%s/picture-XXXXXX", runtime_dir);
	int file = mkstemp(path);
	assert_true(file >= 0);
	assert_int_equal(unlink(path), 0);
	size_t count = (size_t)width * (size_t)height;
	size_t size = count * BYTES_PER_PIXEL;
	assert_int_equal(ftruncate(file, (off_t)size), 0);
	uint32_t *pixels =
		mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
	if (pixels == MAP_FAILED)
		fail_msg("could not map a picture");
	for (int y = shadow; y < height - shadow; y++)
		for (int x = shadow; x < width - shadow; x++)
			pixels[y * width + x] = colors[x % 2];
	(void)munmap(pixels, size);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, file, (int32_t)size);
	close(file);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height,
		width * BYTES_PER_PIXEL, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	return buffer;
}

void poop_app_show_picture(
	struct poop_app_window *window, struct wl_buffer *buffer) {
	struct wl_buffer *before = window->buffer;
	if (before == NULL)
		window->scaling.first_scale = window->scaling.scale;
	window->buffer = buffer;
	wl_surface_attach(window->surface, buffer, 0, 0);
	wl_surface_damage_buffer(window->surface, 0, 0, INT32_MAX, INT32_MAX);
	wl_surface_commit(window->surface);
	poop_app_sync(window->app);
	if (before != NULL)
		wl_buffer_destroy(before);
}

void poop_app_draw_with_shadow(
	struct poop_app_window *window, int width, int height, int shadow) {
	xdg_surface_set_window_geometry(
		window->xdg_surface, shadow, shadow, width, height);
	poop_app_show_picture(window,
		create_buffer(window->app->shm, width + 2 * shadow, height + 2 * shadow,
			(const uint32_t[]){window->color, window->color}, shadow));
}

void poop_app_draw(struct poop_app_window *window, int width, int height) {
	poop_app_draw_with_shadow(window, width, height, 0);
}

struct wl_buffer *poop_app_paint(
	struct poop_app *app, int width, int height, uint32_t color) {
	return create_buffer(
		app->shm, width, height, (const uint32_t[]){color, color}, 0);
}

struct wl_buffer *poop_app_paint_columns(
	struct poop_app *app, int width, int height, uint32_t color) {
	return create_buffer(
		app->shm, width, height, (const uint32_t[]){color, 0}, 0);
}

void poop_app_set_cursor(struct poop_app *app, int size) {
	assert_non_null(app->pointer);
	if (app->cursor != NULL) {
		wl_surface_destroy(app->cursor);
		wl_buffer_destroy(app->cursor_buffer);
	}
	app->cursor = wl_compositor_create_surface(app->compositor);
	assert_non_null(app->cursor);
	wl_pointer_set_cursor(app->pointer, app->serial, app->cursor, 0, 0);
	app->cursor_buffer = poop_app_paint(app, size, size, 0xffffff);
	wl_surface_attach(app->cursor, app->cursor_buffer, 0, 0);
	wl_surface_damage_buffer(app->cursor, 0, 0, size, size);
	wl_surface_commit(app->cursor);
	poop_app_sync(app);
}

void poop_app_ask_for_title_bar(struct poop_app_window *window) {
	assert_non_null(window->decoration);
	zxdg_toplevel_decoration_v1_set_mode(
		window->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
	poop_app_sync(window->app);
}

void poop_app_maximize(struct poop_app_window *window) {
	xdg_toplevel_set_maximized(window->toplevel);
	poop_app_sync(window->app);
}

void poop_app_move(struct poop_app_window *window, uint32_t serial) {
	xdg_toplevel_move(window->toplevel, window->app->seat, serial);
	poop_app_sync(window->app);
}

void poop_app_resize(
	struct poop_app_window *window, uint32_t serial, uint32_t sides) {
	xdg_toplevel_resize(window->toplevel, window->app->seat, serial, sides);
	poop_app_sync(window->app);
}

void poop_app_set_limits(struct poop_app_window *window, int min_width,
	int min_height, int max_width, int max_height) {
	xdg_toplevel_set_min_size(window->toplevel, min_width, min_height);
	xdg_toplevel_set_max_size(window->toplevel, max_width, max_height);
}

void poop_app_set_fullscreen(
	struct poop_app_window *window, bool is_fullscreen) {
	if (is_fullscreen)
		xdg_toplevel_set_fullscreen(window->toplevel, NULL);
	else
		xdg_toplevel_unset_fullscreen(window->toplevel);
	poop_app_sync(window->app);
}

void poop_app_open_fullscreen(
	struct poop_app *app, struct poop_app_window *window, uint32_t color) {
	poop_app_open_covering(app, window, color, NULL);
}

void poop_app_cover(struct poop_app_window *window, struct wl_output *monitor) {
	xdg_toplevel_set_fullscreen(window->toplevel, monitor);
	poop_app_sync(window->app);
}

void poop_app_open_covering(struct poop_app *app,
	struct poop_app_window *window, uint32_t color, struct wl_output *monitor) {
	create_toplevel(app, window);
	xdg_toplevel_set_fullscreen(window->toplevel, monitor);
	show_first_picture(window, color, 100, 100);
}

void poop_app_open_with_token(struct poop_app *app,
	struct poop_app_window *window, uint32_t color, const char *token) {
	create_toplevel(app, window);
	poop_app_ask_for_focus(window, token);
	show_first_picture(window, color, 100, 100);
}

void poop_app_hide(struct poop_app_window *window) {
	wl_surface_attach(window->surface, NULL, 0, 0);
	wl_surface_commit(window->surface);
	poop_app_sync(window->app);
}

void poop_app_show(struct poop_app_window *window) {
	wl_surface_commit(window->surface);
	poop_app_sync(window->app);
}

void poop_app_forget_menus(struct poop_app_window *window) {
	if (window->decoration != NULL)
		zxdg_toplevel_decoration_v1_destroy(window->decoration);
	window->decoration = NULL;
	xdg_toplevel_destroy(window->toplevel);
	window->toplevel = NULL;
	poop_app_sync(window->app);
}

void poop_app_close(struct poop_app_window *window) {
	struct poop_app *app = window->app;
	struct poop_app_window **place = &app->windows;
	while (*place != window)
		place = &(*place)->next;
	*place = window->next;
	if (window->decoration != NULL)
		zxdg_toplevel_decoration_v1_destroy(window->decoration);
	if (window->dialog != NULL)
		xdg_dialog_v1_destroy(window->dialog);
	if (window->toplevel != NULL)
		xdg_toplevel_destroy(window->toplevel);
	if (window->popup != NULL)
		xdg_popup_destroy(window->popup);
	xdg_surface_destroy(window->xdg_surface);
	poop_scaling_forget(&window->scaling);
	wl_surface_destroy(window->surface);
	if (window->buffer != NULL)
		wl_buffer_destroy(window->buffer);
	*window = (struct poop_app_window){.app = app};
	if (!app->is_broken)
		poop_app_sync(app);
}
