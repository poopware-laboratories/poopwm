#include "x11_app.h"

#include "helper.h"
#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>
#include <xcb/xproto.h>

enum {
	ALL_BITS = 32,
	MAX_NUMBERS = 64,
	LAST_PAD = 6, // the end of every event
};

void *poop_x11_app_wait(struct poop_x11_app *app, unsigned sequence) {
	assert_true(xcb_flush(app->x11) > 0);
	void *reply = NULL;
	xcb_generic_error_t *error = NULL;
	POOP_HELPER_UNTIL(app->helper,
		xcb_poll_for_reply(app->x11, sequence, &reply, &error) != 0);
	free(error);
	return reply;
}

static struct poop_x11_app_window *find_window(
	const struct poop_x11_app *app, xcb_window_t id) {
	struct poop_x11_app_window *window = app->windows;
	while (window != NULL && window->id != id)
		window = window->next;
	return window;
}

static void hear_place(const struct poop_x11_app *app,
	const xcb_configure_notify_event_t *event, uint32_t rest) {
	struct poop_x11_app_window *window = find_window(app, event->window);
	if (window == NULL)
		return;
	window->x = event->x;
	window->y = event->y;
	window->width = event->width;
	window->height = event->height;
	window->places++;
	window->rest = rest;
}

static void hear_message(
	struct poop_x11_app *app, const xcb_client_message_event_t *event) {
	struct poop_x11_app_window *window = find_window(app, event->window);
	if (window == NULL)
		return;
	uint32_t message = event->data.data32[0];
	if (message == poop_x11_app_atom(app, "WM_DELETE_WINDOW"))
		window->close_requests++;
	if (message == poop_x11_app_atom(app, "WM_TAKE_FOCUS"))
		window->focus_offers++;
}

static void hear(struct poop_x11_app *app, const xcb_generic_event_t *event) {
	const void *any = event;
	unsigned type = event->response_type & 0x7fU;
	if (type == XCB_CONFIGURE_NOTIFY)
		hear_place(app, any, event->pad[LAST_PAD]);
	if (type == XCB_CLIENT_MESSAGE)
		hear_message(app, any);
	if (app->listener != NULL)
		app->listener(app->listener_data, event);
	if (type != XCB_MAP_NOTIFY && type != XCB_UNMAP_NOTIFY)
		return;
	// Both begin in the same way.
	const xcb_map_notify_event_t *event_of_window = any;
	struct poop_x11_app_window *window =
		find_window(app, event_of_window->window);
	if (window == NULL)
		return;
	window->is_mapped = type == XCB_MAP_NOTIFY;
	if (window->is_mapped)
		window->width_at_start = window->width;
}

void poop_x11_app_read(struct poop_x11_app *app) {
	for (;;) {
		xcb_generic_event_t *event = xcb_poll_for_event(app->x11);
		if (event == NULL)
			return;
		hear(app, event);
		free(event);
	}
}

// Whether a list of names contains this one.
static bool has(struct poop_x11_app *app, xcb_window_t id, const char *property,
	const char *name) {
	uint32_t atoms[MAX_NUMBERS];
	size_t count = poop_x11_app_get(app, id, property, atoms, MAX_NUMBERS);
	xcb_atom_t wanted = poop_x11_app_atom(app, name);
	for (size_t i = 0; i < count; i++)
		if (atoms[i] == wanted)
			return true;
	return false;
}

void poop_x11_app_start(struct poop_x11_app *app, struct poop_helper *helper) {
	*app = (struct poop_x11_app){.helper = helper};
	app->x11 = poop_helper_connect(helper);
	assert_non_null(app->x11);
	app->screen = xcb_setup_roots_iterator(xcb_get_setup(app->x11)).data;
	// Otherwise, every test would wait for windows that never open.
	if (!has(app, app->screen->root, "_NET_SUPPORTED",
			"_NET_REQUEST_FRAME_EXTENTS"))
		fail_msg("nobody manages the windows of X11 apps");
	// Both are needed later, when nobody may wait.
	(void)poop_x11_app_atom(app, "WM_DELETE_WINDOW");
	(void)poop_x11_app_atom(app, "WM_TAKE_FOCUS");
}

void poop_x11_app_stop(struct poop_x11_app *app) {
	xcb_disconnect(app->x11);
	app->x11 = NULL;
}

// The helper answers this one at once, but only after everything before it.
static void ask_helper(struct poop_x11_app *app, xcb_window_t window) {
	xcb_atom_t extents = poop_x11_app_atom(app, "_NET_FRAME_EXTENTS");
	xcb_delete_property(app->x11, window, extents);
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = window,
		.type = poop_x11_app_atom(app, "_NET_REQUEST_FRAME_EXTENTS"),
	};
	const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT;
	xcb_send_event(app->x11, 0, app->screen->root, mask, (const char *)&event);
	uint32_t borders[4];
	POOP_HELPER_UNTIL(app->helper,
		poop_x11_app_get(app, window, "_NET_FRAME_EXTENTS", borders, 4) == 4);
}

void poop_x11_app_sync(struct poop_x11_app *app) {
	xcb_window_t window = xcb_generate_id(app->x11);
	xcb_create_window(app->x11, XCB_COPY_FROM_PARENT, window, app->screen->root,
		0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, 0,
		NULL);
	// From the app to poopwm, and back.
	for (int i = 0; i < 3; i++) {
		ask_helper(app, window);
		poop_helper_turn(app->helper, 0);
	}
	xcb_destroy_window(app->x11, window);
	assert_true(xcb_flush(app->x11) > 0);
	poop_x11_app_read(app);
}

static void create(struct poop_x11_app *app, struct poop_x11_app_window *window,
	uint32_t color, bool is_menu) {
	const uint32_t values[] = {
		color, is_menu ? 1 : 0, XCB_EVENT_MASK_STRUCTURE_NOTIFY};
	const uint32_t mask = (uint32_t)XCB_CW_BACK_PIXEL |
		(uint32_t)XCB_CW_OVERRIDE_REDIRECT | (uint32_t)XCB_CW_EVENT_MASK;
	window->app = app;
	window->id = xcb_generate_id(app->x11);
	window->next = app->windows;
	app->windows = window;
	xcb_create_window(app->x11, XCB_COPY_FROM_PARENT, window->id,
		app->screen->root, (int16_t)window->x, (int16_t)window->y,
		(uint16_t)window->width, (uint16_t)window->height, 0,
		XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, mask, values);
}

void poop_x11_app_create(struct poop_x11_app *app,
	struct poop_x11_app_window *window, uint32_t color, int width, int height) {
	*window = (struct poop_x11_app_window){.width = width, .height = height};
	create(app, window, color, false);
}

void poop_x11_app_create_menu(struct poop_x11_app *app,
	struct poop_x11_app_window *menu, uint32_t color, int x, int y, int width,
	int height) {
	*menu = (struct poop_x11_app_window){
		.x = x, .y = y, .width = width, .height = height};
	create(app, menu, color, true);
}

static bool is_mapped(struct poop_x11_app_window *window) {
	poop_x11_app_read(window->app);
	return window->is_mapped;
}

void poop_x11_app_show(struct poop_x11_app_window *window) {
	xcb_map_window(window->app->x11, window->id);
	assert_true(xcb_flush(window->app->x11) > 0);
	POOP_HELPER_UNTIL(window->app->helper, is_mapped(window));
	poop_x11_app_sync(window->app);
}

void poop_x11_app_hide(struct poop_x11_app_window *window) {
	xcb_unmap_window(window->app->x11, window->id);
	assert_true(xcb_flush(window->app->x11) > 0);
	POOP_HELPER_UNTIL(window->app->helper, !is_mapped(window));
	poop_x11_app_sync(window->app);
}

xcb_atom_t poop_x11_app_atom(struct poop_x11_app *app, const char *name) {
	for (size_t i = 0; i < app->atom_count; i++)
		if (strcmp(app->atoms[i].name, name) == 0)
			return app->atoms[i].atom;
	xcb_intern_atom_cookie_t cookie =
		xcb_intern_atom(app->x11, 0, (uint16_t)strlen(name), name);
	xcb_intern_atom_reply_t *reply = poop_x11_app_wait(app, cookie.sequence);
	assert_non_null(reply);
	xcb_atom_t atom = reply->atom;
	free(reply);
	if (app->atom_count >= sizeof(app->atoms) / sizeof(app->atoms[0]))
		fail_msg("the app has asked for too many names");
	app->atoms[app->atom_count].name = name;
	app->atoms[app->atom_count++].atom = atom;
	return atom;
}

void poop_x11_app_set(struct poop_x11_app_window *window, const char *property,
	xcb_atom_t type, const uint32_t *values, size_t count) {
	xcb_change_property(window->app->x11, XCB_PROP_MODE_REPLACE, window->id,
		poop_x11_app_atom(window->app, property), type, ALL_BITS,
		(uint32_t)count, values);
}

void poop_x11_app_set_names(struct poop_x11_app_window *window,
	const char *property, const char *first, const char *second) {
	const uint32_t atoms[] = {poop_x11_app_atom(window->app, first),
		second != NULL ? poop_x11_app_atom(window->app, second) : 0};
	poop_x11_app_set(
		window, property, XCB_ATOM_ATOM, atoms, second != NULL ? 2 : 1);
}

size_t poop_x11_app_get(struct poop_x11_app *app, xcb_window_t id,
	const char *property, uint32_t *values, size_t size) {
	xcb_get_property_cookie_t cookie =
		xcb_get_property(app->x11, 0, id, poop_x11_app_atom(app, property),
			XCB_GET_PROPERTY_TYPE_ANY, 0, (uint32_t)size);
	xcb_get_property_reply_t *reply = poop_x11_app_wait(app, cookie.sequence);
	assert_non_null(reply);
	size_t count = (size_t)xcb_get_property_value_length(reply) / 4;
	if (count > size)
		count = size;
	if (count > 0)
		memcpy(values, xcb_get_property_value(reply), count * 4);
	free(reply);
	return count;
}

bool poop_x11_app_has(struct poop_x11_app_window *window, const char *property,
	const char *name) {
	return has(window->app, window->id, property, name);
}

void poop_x11_app_ask(struct poop_x11_app_window *window, const char *message,
	const uint32_t data[static 5]) {
	xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = window->id,
		.type = poop_x11_app_atom(window->app, message),
	};
	memcpy(event.data.data32, data, sizeof(event.data.data32));
	const uint32_t mask = (uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT |
		(uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
	xcb_send_event(window->app->x11, 0, window->app->screen->root, mask,
		(const char *)&event);
	poop_x11_app_sync(window->app);
}

xcb_window_t poop_x11_app_focused(struct poop_x11_app *app) {
	xcb_get_input_focus_cookie_t cookie = xcb_get_input_focus(app->x11);
	xcb_get_input_focus_reply_t *reply =
		poop_x11_app_wait(app, cookie.sequence);
	assert_non_null(reply);
	xcb_window_t focused = reply->focus;
	free(reply);
	return focused;
}
