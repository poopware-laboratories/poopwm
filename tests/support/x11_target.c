#include "x11_target.h"

#include "poop_test.h"
#include "x11_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	ALL_BITS = 32,
	MAX_TYPES = 64,
	INLINE_TYPES = 3,
};

static const char PROPERTY[] = "DROPPED";

static xcb_atom_t atom(const struct poop_x11_target *target, const char *name) {
	return poop_x11_app_atom(target->app, name);
}

static void tell(const struct poop_x11_target *target, const char *message,
	uint32_t second, uint32_t third, uint32_t fifth) {
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = target->source,
		.type = atom(target, message),
		.data = {.data32 = {target->window, second, third, 0, fifth}},
	};
	xcb_send_event(target->app->x11, 0, target->source, XCB_EVENT_MASK_NO_EVENT,
		(const char *)&event);
	assert_true(xcb_flush(target->app->x11) > 0);
}

void poop_x11_target_answer(const struct poop_x11_target *target) {
	const char *wish = target->wish != NULL ? target->wish : "XdndActionCopy";
	if (target->refuses)
		tell(target, "XdndStatus", 0, 0, XCB_ATOM_NONE);
	else
		tell(target, "XdndStatus", 1, 0, atom(target, wish));
}

void poop_x11_target_finish(
	const struct poop_x11_target *target, const char *action) {
	// Before version 5, there was nothing but the window.
	bool can_tell = target->version >= 5;
	bool has_worked = can_tell && action != NULL;
	tell(target, "XdndFinished", has_worked ? 1 : 0,
		has_worked ? atom(target, action) : XCB_ATOM_NONE, 0);
}

static void add_type(struct poop_x11_target *target, xcb_atom_t type) {
	struct poop_x11_app *app = target->app;
	xcb_get_atom_name_reply_t *reply =
		poop_x11_app_wait(app, xcb_get_atom_name(app->x11, type).sequence);
	assert_non_null(reply);
	size_t used = strlen(target->types);
	(void)snprintf(target->types + used, sizeof(target->types) - used, "%.*s ",
		xcb_get_atom_name_name_length(reply), xcb_get_atom_name_name(reply));
	free(reply);
}

static void hear_enter(struct poop_x11_target *target, const uint32_t *data) {
	target->enters++;
	target->source = data[0];
	target->version = data[1] >> 24U;
	target->has_list = (data[1] & 1U) != 0;
	target->types[0] = '\0';
	uint32_t types[MAX_TYPES] = {data[2], data[3], data[4]};
	size_t count = INLINE_TYPES;
	if (target->has_list)
		count = poop_x11_app_get(
			target->app, target->source, "XdndTypeList", types, MAX_TYPES);
	for (size_t i = 0; i < count; i++)
		if (types[i] != XCB_ATOM_NONE)
			add_type(target, types[i]);
}

static void hear_place(struct poop_x11_target *target, const uint32_t *data) {
	target->places++;
	target->x = (int)(data[2] >> 16U);
	target->y = (int)(data[2] & 0xffffU);
	target->time = data[3];
	target->action = data[4];
	if (!target->is_slow)
		poop_x11_target_answer(target);
}

static void hear_message(
	struct poop_x11_target *target, const xcb_client_message_event_t *event) {
	const uint32_t *data = event->data.data32;
	if (event->type == atom(target, "XdndEnter")) {
		hear_enter(target, data);
		return;
	}
	bool is_place = event->type == atom(target, "XdndPosition");
	bool is_leave = event->type == atom(target, "XdndLeave");
	bool is_drop = event->type == atom(target, "XdndDrop");
	if (is_place || is_leave || is_drop)
		assert_int_equal(data[0], target->source);
	if (is_place)
		hear_place(target, data);
	if (is_leave)
		target->leaves++;
	if (is_drop) {
		target->drops++;
		target->time = data[2];
	}
}

// Returns how much there was.
static size_t take_part(struct poop_x11_target *target, xcb_atom_t *type) {
	struct poop_x11_app *app = target->app;
	xcb_get_property_reply_t *reply = poop_x11_app_wait(app,
		xcb_get_property(app->x11, 1, target->reader, atom(target, PROPERTY),
			XCB_GET_PROPERTY_TYPE_ANY, 0, UINT32_MAX / 4)
			.sequence);
	assert_non_null(reply);
	*type = reply->type;
	size_t length = (size_t)xcb_get_property_value_length(reply);
	if (target->size == 0 && *type != atom(target, "INCR"))
		(void)snprintf(target->data, sizeof(target->data), "%.*s", (int)length,
			(const char *)xcb_get_property_value(reply));
	free(reply);
	return length;
}

static void hear_answer(
	struct poop_x11_target *target, const xcb_selection_notify_event_t *event) {
	target->has_data = event->property != XCB_ATOM_NONE;
	target->has_answer = true;
	if (!target->has_data)
		return;
	xcb_atom_t type = XCB_ATOM_NONE;
	size_t length = take_part(target, &type);
	target->has_parts = type == atom(target, "INCR");
	target->has_answer = !target->has_parts;
	if (!target->has_parts)
		target->size = length;
}

// An empty part is the last one.
static void hear_part(struct poop_x11_target *target) {
	xcb_atom_t type = XCB_ATOM_NONE;
	size_t length = take_part(target, &type);
	target->size += length;
	target->has_answer = length == 0;
}

static void hear(void *data, const xcb_generic_event_t *event) {
	const void *any = event;
	const xcb_client_message_event_t *message = any;
	const xcb_selection_notify_event_t *answer = any;
	const xcb_property_notify_event_t *part = any;
	unsigned type = event->response_type & 0x7fU;
	struct poop_x11_target *target = data;
	for (; target != NULL; target = target->next) {
		if (type == XCB_CLIENT_MESSAGE && message->window == target->window)
			hear_message(target, message);
		if (type == XCB_SELECTION_NOTIFY && answer->requestor == target->reader)
			hear_answer(target, answer);
		if (type == XCB_PROPERTY_NOTIFY && part->window == target->reader &&
			part->state == XCB_PROPERTY_NEW_VALUE && target->has_parts &&
			!target->has_answer)
			hear_part(target);
	}
}

void poop_x11_target_start(struct poop_x11_target *target,
	struct poop_x11_app *app, xcb_window_t window, uint32_t version) {
	*target = (struct poop_x11_target){
		.app = app, .window = window, .next = app->listener_data};
	app->listener = hear;
	app->listener_data = target;
	target->reader = xcb_generate_id(app->x11);
	const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
	xcb_create_window(app->x11, XCB_COPY_FROM_PARENT, target->reader,
		app->screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
	xcb_change_property(app->x11, XCB_PROP_MODE_REPLACE, window,
		atom(target, "XdndAware"), XCB_ATOM_ATOM, ALL_BITS, 1, &version);
}

void poop_x11_target_ask(struct poop_x11_target *target, const char *format) {
	target->has_answer = false;
	target->has_parts = false;
	target->size = 0;
	target->data[0] = '\0';
	xcb_convert_selection(target->app->x11, target->reader,
		atom(target, "XdndSelection"), atom(target, format),
		atom(target, PROPERTY), target->time);
	assert_true(xcb_flush(target->app->x11) > 0);
}
