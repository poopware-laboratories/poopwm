#include "x11_source.h"

#include "poop_test.h"
#include "x11_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	NEWEST = 5,
	BYTES = 8,
	ALL_BITS = 32,
	INLINE_TYPES = 3,
	MAX_TYPES = 32,
};

static const char *const usual_formats[] = {"UTF8_STRING", NULL};

static xcb_atom_t atom(const struct poop_x11_source *source, const char *name) {
	return poop_x11_app_atom(source->app, name);
}

void poop_x11_source_tell(const struct poop_x11_source *source,
	xcb_window_t target, const char *message, const uint32_t rest[static 4]) {
	const uint32_t from = source->window;
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = target,
		.type = atom(source, message),
		.data = {.data32 = {from, rest[0], rest[1], rest[2], rest[3]}},
	};
	xcb_send_event(source->app->x11, 0, target, XCB_EVENT_MASK_NO_EVENT,
		(const char *)&event);
	assert_true(xcb_flush(source->app->x11) > 0);
}

static void answer_request(struct poop_x11_source *source,
	const xcb_selection_request_event_t *request) {
	source->requests++;
	xcb_change_property(source->app->x11, XCB_PROP_MODE_REPLACE,
		request->requestor, request->property, request->target, BYTES,
		(uint32_t)strlen(source->text), source->text);
	const union {
		xcb_selection_notify_event_t event;
		char bytes[32];
	} answer = {.event = {.response_type = XCB_SELECTION_NOTIFY,
					.time = request->time,
					.requestor = request->requestor,
					.selection = request->selection,
					.target = request->target,
					.property = request->property}};
	xcb_send_event(source->app->x11, 0, request->requestor,
		XCB_EVENT_MASK_NO_EVENT, answer.bytes);
	assert_true(xcb_flush(source->app->x11) > 0);
}

static void hear(void *data, const xcb_generic_event_t *event) {
	struct poop_x11_source *source = data;
	const void *any = event;
	unsigned type = event->response_type & 0x7fU;
	if (type == XCB_SELECTION_REQUEST)
		answer_request(source, any);
	const xcb_client_message_event_t *message = any;
	if (type != XCB_CLIENT_MESSAGE || message->window != source->window)
		return;
	const uint32_t *about = message->data.data32;
	if (message->type == atom(source, "XdndStatus")) {
		// It can also be about the place just before it was dropped.
		assert_true(about[0] == source->target || about[0] == source->receiver);
		source->answers++;
		source->is_welcome = (about[1] & 1U) != 0;
		source->action_there = about[4];
	}
	if (message->type == atom(source, "XdndFinished")) {
		assert_int_equal(about[0], source->receiver);
		source->ends++;
		source->has_worked = (about[1] & 1U) != 0;
		source->action_there = about[2];
	}
}

void poop_x11_source_start(struct poop_x11_source *source,
	struct poop_x11_app *app, xcb_window_t window, const char *text) {
	*source = (struct poop_x11_source){
		.app = app,
		.window = window,
		.version = NEWEST,
		.text = text,
		.formats = usual_formats,
		.action = "XdndActionCopy",
	};
	app->listener = hear;
	app->listener_data = source;
}

static void set_owner(
	const struct poop_x11_source *source, xcb_window_t window) {
	xcb_set_selection_owner(source->app->x11, window,
		atom(source, "XdndSelection"), XCB_CURRENT_TIME);
	poop_x11_app_sync(source->app);
}

void poop_x11_source_take(struct poop_x11_source *source) {
	set_owner(source, source->window);
}

void poop_x11_source_give_up(struct poop_x11_source *source) {
	set_owner(source, XCB_WINDOW_NONE);
}

static xcb_query_pointer_reply_t *find_mouse(
	const struct poop_x11_source *source) {
	struct poop_x11_app *app = source->app;
	xcb_query_pointer_reply_t *reply = poop_x11_app_wait(
		app, xcb_query_pointer(app->x11, app->screen->root).sequence);
	assert_non_null(reply);
	return reply;
}

xcb_window_t poop_x11_source_find(struct poop_x11_source *source) {
	xcb_query_pointer_reply_t *mouse = find_mouse(source);
	xcb_window_t window = mouse->child;
	free(mouse);
	return window;
}

static void enter(struct poop_x11_source *source, xcb_window_t target) {
	source->target = target;
	xcb_atom_t types[MAX_TYPES] = {XCB_ATOM_NONE};
	size_t count = 0;
	for (; source->formats[count] != NULL; count++)
		types[count] = atom(source, source->formats[count]);
	bool has_list = count > INLINE_TYPES;
	if (has_list)
		xcb_change_property(source->app->x11, XCB_PROP_MODE_REPLACE,
			source->window, atom(source, "XdndTypeList"), XCB_ATOM_ATOM,
			ALL_BITS, (uint32_t)count, types);
	const uint32_t rest[4] = {source->version << 24U | (has_list ? 1U : 0U),
		types[0], types[1], types[2]};
	poop_x11_source_tell(source, target, "XdndEnter", rest);
}

void poop_x11_source_leave(struct poop_x11_source *source) {
	static const uint32_t rest[4] = {0};
	if (source->target != XCB_WINDOW_NONE)
		poop_x11_source_tell(source, source->target, "XdndLeave", rest);
	source->target = XCB_WINDOW_NONE;
}

bool poop_x11_source_move(struct poop_x11_source *source) {
	uint32_t version = 0;
	xcb_window_t window = poop_x11_source_find(source);
	if (window != XCB_WINDOW_NONE)
		(void)poop_x11_app_get(source->app, window, "XdndAware", &version, 1);
	xcb_window_t target = version != 0 ? window : XCB_WINDOW_NONE;
	if (target != source->target) {
		poop_x11_source_leave(source);
		if (target != XCB_WINDOW_NONE)
			enter(source, target);
	}
	if (target == XCB_WINDOW_NONE)
		return false;
	xcb_query_pointer_reply_t *mouse = find_mouse(source);
	const uint32_t rest[4] = {0,
		(uint32_t)(uint16_t)mouse->root_x << 16U | (uint16_t)mouse->root_y,
		XCB_CURRENT_TIME, atom(source, source->action)};
	free(mouse);
	poop_x11_source_tell(source, target, "XdndPosition", rest);
	return true;
}

void poop_x11_source_drop(struct poop_x11_source *source) {
	static const uint32_t rest[4] = {0};
	poop_x11_source_tell(source, source->target, "XdndDrop", rest);
	source->receiver = source->target;
	source->target = XCB_WINDOW_NONE;
}
