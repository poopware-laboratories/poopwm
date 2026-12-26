#include "poopwm/x11/traits.h"

#include "poopwm/core/x11_hints.h"
#include "poopwm/x11/atoms.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/res.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	MAX_LENGTH = 64, // of a property, in units of 4 bytes
	MAX_TYPES = 8,
	NAME_SIZE = 64,
};

enum property {
	HINTS,
	OWNER,
	PROTOCOLS,
	SIZES,
	STATE,
	TYPE,
	PROPERTY_COUNT,
};

// The same order.
static void list_properties(
	const struct poop_atoms *atoms, xcb_atom_t out[static PROPERTY_COUNT]) {
	out[HINTS] = XCB_ATOM_WM_HINTS;
	out[OWNER] = XCB_ATOM_WM_TRANSIENT_FOR;
	out[PROTOCOLS] = atoms->ids[POOP_ATOM_WM_PROTOCOLS];
	out[SIZES] = XCB_ATOM_WM_NORMAL_HINTS;
	out[STATE] = atoms->ids[POOP_ATOM_NET_WM_STATE];
	out[TYPE] = atoms->ids[POOP_ATOM_NET_WM_WINDOW_TYPE];
}

// The numbers in a property. None if it isn't there or holds something else.
struct numbers {
	const uint32_t *values;
	size_t count;
};

static struct numbers read_numbers(const xcb_get_property_reply_t *reply) {
	if (reply == NULL || reply->format != 32)
		return (struct numbers){.values = NULL, .count = 0};
	size_t size = (size_t)xcb_get_property_value_length(reply);
	return (struct numbers){.values = xcb_get_property_value(reply),
		.count = size / sizeof(uint32_t)};
}

static bool has(struct numbers numbers, xcb_atom_t wanted) {
	for (size_t i = 0; i < numbers.count; i++)
		if (numbers.values[i] == wanted)
			return true;
	return false;
}

// Few apps say it, so there is one more question only for them.
static bool read_type(xcb_connection_t *x11, struct numbers types) {
	size_t count = types.count < MAX_TYPES ? types.count : MAX_TYPES;
	xcb_get_atom_name_cookie_t cookies[MAX_TYPES];
	for (size_t i = 0; i < count; i++)
		cookies[i] = xcb_get_atom_name(x11, types.values[i]);
	char texts[MAX_TYPES][NAME_SIZE];
	const char *names[MAX_TYPES];
	for (size_t i = 0; i < count; i++) {
		xcb_get_atom_name_reply_t *reply =
			xcb_get_atom_name_reply(x11, cookies[i], NULL);
		size_t length = 0;
		if (reply != NULL)
			length = (size_t)xcb_get_atom_name_name_length(reply);
		if (length >= NAME_SIZE)
			length = 0;
		if (length > 0)
			memcpy(texts[i], xcb_get_atom_name_name(reply), length);
		texts[i][length] = '\0';
		names[i] = texts[i];
		free(reply);
	}
	return poop_x11_floats(names, count);
}

static xcb_res_query_client_ids_cookie_t ask_for_process(
	xcb_connection_t *x11, xcb_window_t window) {
	const xcb_res_client_id_spec_t who = {
		.client = window, .mask = XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID};
	return xcb_res_query_client_ids(x11, 1, &who);
}

static uint32_t read_process(
	xcb_connection_t *x11, xcb_res_query_client_ids_cookie_t cookie) {
	xcb_res_query_client_ids_reply_t *reply =
		xcb_res_query_client_ids_reply(x11, cookie, NULL);
	uint32_t process = 0;
	if (reply != NULL && xcb_res_query_client_ids_ids_length(reply) > 0) {
		const xcb_res_client_id_value_t *id =
			xcb_res_query_client_ids_ids_iterator(reply).data;
		if (xcb_res_client_id_value_value_length(id) > 0)
			process = *xcb_res_client_id_value_value(id);
	}
	free(reply);
	return process;
}

static void understand(xcb_connection_t *x11, const struct poop_atoms *atoms,
	const struct numbers *found, struct poop_traits *traits) {
	const xcb_atom_t *ids = atoms->ids;
	traits->owner =
		found[OWNER].count > 0 ? found[OWNER].values[0] : XCB_WINDOW_NONE;
	traits->limits = poop_x11_limits(found[SIZES].values, found[SIZES].count);
	traits->focus = poop_x11_focus(found[HINTS].values, found[HINTS].count,
		has(found[PROTOCOLS], ids[POOP_ATOM_WM_TAKE_FOCUS]));
	traits->can_close = has(found[PROTOCOLS], ids[POOP_ATOM_WM_DELETE_WINDOW]);
	traits->is_modal = has(found[STATE], ids[POOP_ATOM_NET_WM_STATE_MODAL]);
	traits->is_fullscreen =
		has(found[STATE], ids[POOP_ATOM_NET_WM_STATE_FULLSCREEN]);
	// Whatever belongs to a window is a dialog, unless it says otherwise.
	traits->floats = found[OWNER].count > 0;
	if (found[TYPE].count > 0)
		traits->floats = read_type(x11, found[TYPE]);
}

bool poop_traits_read(xcb_connection_t *x11, const struct poop_atoms *atoms,
	xcb_window_t window, struct poop_traits *traits) {
	xcb_atom_t properties[PROPERTY_COUNT];
	list_properties(atoms, properties);
	xcb_get_property_cookie_t cookies[PROPERTY_COUNT];
	for (size_t i = 0; i < PROPERTY_COUNT; i++)
		cookies[i] = xcb_get_property(x11, 0, window, properties[i],
			XCB_GET_PROPERTY_TYPE_ANY, 0, MAX_LENGTH);
	xcb_get_geometry_cookie_t size = xcb_get_geometry(x11, window);
	xcb_get_window_attributes_cookie_t kind =
		xcb_get_window_attributes(x11, window);
	xcb_res_query_client_ids_cookie_t process = ask_for_process(x11, window);

	xcb_get_property_reply_t *replies[PROPERTY_COUNT];
	struct numbers found[PROPERTY_COUNT];
	for (size_t i = 0; i < PROPERTY_COUNT; i++) {
		replies[i] = xcb_get_property_reply(x11, cookies[i], NULL);
		found[i] = read_numbers(replies[i]);
	}
	xcb_get_geometry_reply_t *geometry =
		xcb_get_geometry_reply(x11, size, NULL);
	xcb_get_window_attributes_reply_t *attributes =
		xcb_get_window_attributes_reply(x11, kind, NULL);
	bool is_there = geometry != NULL && attributes != NULL;
	*traits = (struct poop_traits){.process = read_process(x11, process)};
	if (is_there) {
		traits->width = geometry->width;
		traits->height = geometry->height;
		traits->is_visible = attributes->_class != XCB_WINDOW_CLASS_INPUT_ONLY;
		understand(x11, atoms, found, traits);
	}
	free(geometry);
	free(attributes);
	for (size_t i = 0; i < PROPERTY_COUNT; i++)
		free(replies[i]);
	return is_there;
}

bool poop_traits_depend_on(
	const struct poop_atoms *atoms, xcb_atom_t property) {
	xcb_atom_t properties[PROPERTY_COUNT];
	list_properties(atoms, properties);
	for (size_t i = 0; i < PROPERTY_COUNT; i++)
		if (i != STATE && properties[i] == property)
			return true;
	return false;
}
