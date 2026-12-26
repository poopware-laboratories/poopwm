#include "poopwm/x11/drops.h"

#include "poopwm/x11/access.h"
#include "poopwm/x11/atoms.h"
#include "poopwm/x11/names.h"
#include "poopwm/x11/offer.h"
#include "poopwm/x11/send.h"
#include "poopwm/x11/to_x11.h"

#include <wayland-client-protocol.h>
#include <wayland-util.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	VERSION = 5, // of XDND
	OLDEST_VERSION = 3, // that anybody uses
	FEW = 3, // formats that a message has room for
	MAX_DEPTH = 32, // of windows in each other
	ALL_BITS = 32, // the numbers in a message have that many
};

// What wl_data_device_manager calls them.
enum {
	NOTHING = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE,
	COPY = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
	MOVE = WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE,
	ASK = WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK,
};

struct poop_drop_site {
	struct poop_drops *drops;
	xcb_window_t window;
	struct wl_surface *surface;
};

// Something that the user drags.
struct thing {
	struct poop_offer offer;
	struct wl_data_offer *proxy;
	uint32_t actions; // which its app allows
	uint32_t formats[POOP_MAX_FORMATS]; // as X11 apps know them
	size_t format_count;
};

// Its way through one X11 window. The app there gets one place after the other,
// and has to answer each time.
struct visit {
	xcb_window_t window;
	xcb_window_t target; // takes drops: the window, a part of it, or none
	uint32_t version; // which the target and we know
	uint32_t serial;
	uint32_t time;
	int16_t x; // in the window
	int16_t y;
	bool has_moved; // since the last place that the target got
	bool is_waiting; // for an answer of the target
	bool is_welcome;
	uint32_t action; // what the target wants to do
	bool is_dropped; // by the user
	bool is_over; // the target knows that it was dropped
};

struct poop_drops {
	xcb_connection_t *x11;
	const struct poop_atoms *atoms;
	struct wl_compositor *compositor;
	struct wl_data_device *device;
	struct poop_to_x11 *to;
	xcb_window_t root;
	xcb_window_t source; // where everything comes from
	struct thing *newest; // poopwm has not told us yet where it is
	struct thing *thing; // or NULL. Until the target has it
	struct visit visit; // only with a thing
};

static xcb_atom_t atom(const struct poop_drops *drops, enum poop_atom name) {
	return drops->atoms->ids[name];
}

// What can be done with a thing.

// A copy is what nobody regrets.
static uint32_t suggest(const struct thing *thing) {
	static const uint32_t all[] = {COPY, MOVE, ASK};
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
		if ((thing->actions & all[i]) != 0)
			return all[i];
	return NOTHING;
}

static xcb_atom_t name_action(const struct poop_drops *drops, uint32_t action) {
	if (action == MOVE)
		return atom(drops, POOP_ATOM_XDND_ACTION_MOVE);
	if (action == ASK)
		return atom(drops, POOP_ATOM_XDND_ACTION_ASK);
	return atom(drops, POOP_ATOM_XDND_ACTION_COPY);
}

// X11 apps know more than Wayland apps, and may want what the other one doesn't
// allow.
static uint32_t read_action(const struct poop_drops *drops, xcb_atom_t name) {
	uint32_t action = COPY;
	if (name == atom(drops, POOP_ATOM_XDND_ACTION_MOVE))
		action = MOVE;
	if (name == atom(drops, POOP_ATOM_XDND_ACTION_ASK))
		action = ASK;
	const struct thing *thing = drops->thing;
	return (thing->actions & action) != 0 ? action : suggest(thing);
}

// Tells the Wayland app what would happen now.
static void judge(struct poop_drops *drops, bool is_welcome, uint32_t action) {
	const struct thing *thing = drops->thing;
	struct visit *visit = &drops->visit;
	const struct poop_names *types = &thing->offer.types;
	visit->is_welcome = is_welcome;
	visit->action = action;
	wl_data_offer_accept(thing->proxy, visit->serial,
		is_welcome && types->count > 0 ? types->all[0] : NULL);
	uint32_t shown = is_welcome ? action : (uint32_t)NOTHING;
	wl_data_offer_set_actions(thing->proxy, shown, shown);
}

// Without having been finished, its app hears that nothing has come of it.
static void free_thing(struct thing *thing) {
	if (thing == NULL)
		return;
	wl_data_offer_destroy(thing->proxy);
	poop_names_clear(&thing->offer.types);
	free(thing);
}

static void forget(struct poop_drops *drops) {
	free_thing(drops->thing);
	drops->thing = NULL;
}

// What we tell X11 apps.

static void tell(const struct poop_drops *drops, enum poop_atom message,
	uint32_t second, uint32_t third, uint32_t fourth, uint32_t fifth) {
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = drops->visit.target,
		.type = atom(drops, message),
		.data = {.data32 = {drops->source, second, third, fourth, fifth}},
	};
	poop_x11_send(drops->x11, drops->visit.target, XCB_EVENT_MASK_NO_EVENT,
		&event, sizeof(event));
}

static void enter_target(const struct poop_drops *drops) {
	const struct thing *thing = drops->thing;
	uint32_t about = drops->visit.version << 24U;
	if (thing->format_count > FEW) {
		about |= 1U;
		xcb_change_property(drops->x11, XCB_PROP_MODE_REPLACE, drops->source,
			atom(drops, POOP_ATOM_XDND_TYPE_LIST), XCB_ATOM_ATOM, ALL_BITS,
			(uint32_t)thing->format_count, thing->formats);
	}
	tell(drops, POOP_ATOM_XDND_ENTER, about, thing->formats[0],
		thing->formats[1], thing->formats[2]);
}

static void leave_target(struct poop_drops *drops) {
	struct visit *visit = &drops->visit;
	if (visit->target != XCB_WINDOW_NONE)
		tell(drops, POOP_ATOM_XDND_LEAVE, 0, 0, 0, 0);
	visit->target = XCB_WINDOW_NONE;
}

// Where in this window the cursor is, and on which part. NULL if it is gone.
static xcb_translate_coordinates_reply_t *locate(
	const struct poop_drops *drops, xcb_window_t window) {
	const struct visit *visit = &drops->visit;
	return xcb_translate_coordinates_reply(drops->x11,
		xcb_translate_coordinates(
			drops->x11, visit->window, window, visit->x, visit->y),
		NULL);
}

static void send_place(struct poop_drops *drops) {
	struct visit *visit = &drops->visit;
	xcb_translate_coordinates_reply_t *place = locate(drops, drops->root);
	if (place == NULL)
		return;
	uint32_t both =
		(uint32_t)(uint16_t)place->dst_x << 16U | (uint16_t)place->dst_y;
	free(place);
	tell(drops, POOP_ATOM_XDND_POSITION, 0, both, visit->time,
		name_action(drops, suggest(drops->thing)));
	visit->has_moved = false;
	visit->is_waiting = true;
}

// Who takes drops.

// 0 if it is no window for us.
static uint32_t read_version(
	const struct poop_drops *drops, xcb_window_t window) {
	xcb_get_property_reply_t *reply = xcb_get_property_reply(drops->x11,
		xcb_get_property(drops->x11, 0, window,
			atom(drops, POOP_ATOM_XDND_AWARE), XCB_GET_PROPERTY_TYPE_ANY, 0, 1),
		NULL);
	uint32_t version = 0;
	if (reply != NULL && reply->format == ALL_BITS &&
		xcb_get_property_value_length(reply) >= (int)sizeof(version))
		memcpy(&version, xcb_get_property_value(reply), sizeof(version));
	free(reply);
	if (version < OLDEST_VERSION)
		return 0;
	return version < VERSION ? version : VERSION;
}

static xcb_window_t find_target(
	const struct poop_drops *drops, uint32_t *version) {
	xcb_window_t window = drops->visit.window;
	*version = read_version(drops, window);
	for (int depth = 0; *version == 0 && depth < MAX_DEPTH; depth++) {
		xcb_translate_coordinates_reply_t *place = locate(drops, window);
		window = place != NULL ? place->child : XCB_WINDOW_NONE;
		free(place);
		if (window == XCB_WINDOW_NONE)
			return XCB_WINDOW_NONE;
		*version = read_version(drops, window);
	}
	return *version != 0 ? window : XCB_WINDOW_NONE;
}

// Of the windows in the root window, we hear anyway.
static void watch_end(const struct poop_drops *drops, xcb_window_t part) {
	const uint32_t events = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
	if (part != XCB_WINDOW_NONE && part != drops->visit.window)
		xcb_change_window_attributes(
			drops->x11, part, XCB_CW_EVENT_MASK, &events);
}

static void look_for_target(struct poop_drops *drops) {
	struct visit *visit = &drops->visit;
	if (visit->target == visit->window)
		return;
	uint32_t version = 0;
	xcb_window_t target = find_target(drops, &version);
	if (target == visit->target)
		return;
	leave_target(drops);
	visit->target = target;
	visit->version = version;
	watch_end(drops, target);
	if (target != XCB_WINDOW_NONE)
		enter_target(drops);
	// Until the target has answered, we expect the best. Otherwise, somebody
	// who drops faster than that would be refused.
	judge(drops, target != XCB_WINDOW_NONE, suggest(drops->thing));
}

// The next step, unless the target has not answered the last one yet.
static void go_on(struct poop_drops *drops) {
	struct visit *visit = &drops->visit;
	if (drops->thing == NULL || visit->is_waiting || visit->is_over)
		return;
	if (visit->has_moved) {
		look_for_target(drops);
		if (visit->target != XCB_WINDOW_NONE)
			send_place(drops);
	}
	if (!visit->is_dropped || visit->is_waiting)
		return;
	if (visit->target != XCB_WINDOW_NONE && visit->is_welcome) {
		tell(drops, POOP_ATOM_XDND_DROP, 0, visit->time, 0, 0);
		visit->is_over = true;
		return;
	}
	leave_target(drops);
	forget(drops);
}

// What poopwm tells us.

static void handle_type(
	void *data, struct wl_data_offer *proxy, const char *type) {
	(void)proxy;
	struct thing *thing = data;
	(void)poop_names_add(&thing->offer.types, type, strlen(type));
}

// Apps that are too old to say what they allow expect a copy.
static void handle_actions(
	void *data, struct wl_data_offer *proxy, uint32_t actions) {
	(void)proxy;
	struct thing *thing = data;
	static const uint32_t known =
		(uint32_t)COPY | (uint32_t)MOVE | (uint32_t)ASK;
	thing->actions = (actions & ~known) == 0 ? actions : (uint32_t)COPY;
}

// Always what we have wished for.
static void ignore_action(
	void *data, struct wl_data_offer *proxy, uint32_t action) {
	(void)data;
	(void)proxy;
	(void)action;
}

static const struct wl_data_offer_listener offer_listener = {
	.offer = handle_type,
	.source_actions = handle_actions,
	.action = ignore_action,
};

static void receive(void *proxy, const char *type, int fd) {
	wl_data_offer_receive(proxy, type, fd);
}

static void handle_offer(
	void *data, struct wl_data_device *device, struct wl_data_offer *proxy) {
	(void)device;
	struct poop_drops *drops = data;
	free_thing(drops->newest);
	drops->newest = calloc(1, sizeof(*drops->newest));
	if (drops->newest == NULL) {
		wl_data_offer_destroy(proxy);
		return;
	}
	drops->newest->proxy = proxy;
	drops->newest->offer.proxy = proxy;
	drops->newest->offer.receive = receive;
	wl_data_offer_add_listener(proxy, &offer_listener, drops->newest);
}

static void go_to(struct visit *visit, wl_fixed_t x, wl_fixed_t y) {
	visit->x = (int16_t)wl_fixed_to_int(x);
	visit->y = (int16_t)wl_fixed_to_int(y);
	visit->has_moved = true;
}

// If something was dropped before, nobody can have it any more.
static void handle_enter(void *data, struct wl_data_device *device,
	uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
	struct wl_data_offer *proxy) {
	(void)device;
	(void)proxy;
	struct poop_drops *drops = data;
	forget(drops);
	drops->thing = drops->newest;
	drops->newest = NULL;
	if (drops->thing == NULL)
		return;
	if (surface == NULL) { // we have removed the window meanwhile
		forget(drops);
		return;
	}
	const struct poop_drop_site *site = wl_surface_get_user_data(surface);
	drops->visit = (struct visit){.window = site->window, .serial = serial};
	drops->thing->format_count = poop_offer_formats(
		&drops->thing->offer, drops->x11, drops->thing->formats);
	xcb_set_selection_owner(drops->x11, drops->source,
		atom(drops, POOP_ATOM_XDND_SELECTION), XCB_CURRENT_TIME);
	go_to(&drops->visit, x, y);
	look_for_target(drops);
	if (drops->visit.target == XCB_WINDOW_NONE)
		judge(drops, false, NOTHING); // the last window may have liked it
}

// The first one comes right behind the above, and has a time, which that has
// not.
static void handle_motion(void *data, struct wl_data_device *device,
	uint32_t time, wl_fixed_t x, wl_fixed_t y) {
	(void)device;
	struct poop_drops *drops = data;
	drops->visit.time = time;
	go_to(&drops->visit, x, y);
	go_on(drops);
}

// This also comes after a drop.
static void handle_leave(void *data, struct wl_data_device *device) {
	(void)device;
	struct poop_drops *drops = data;
	if (drops->thing == NULL || drops->visit.is_dropped)
		return;
	leave_target(drops);
	forget(drops);
}

static void handle_drop(void *data, struct wl_data_device *device) {
	(void)device;
	struct poop_drops *drops = data;
	drops->visit.is_dropped = true;
	go_on(drops);
}

// That is for apps that have the keys.
static void handle_clipboard(
	void *data, struct wl_data_device *device, struct wl_data_offer *proxy) {
	(void)device;
	(void)proxy;
	struct poop_drops *drops = data;
	free_thing(drops->newest);
	drops->newest = NULL;
}

static const struct wl_data_device_listener device_listener = {
	.data_offer = handle_offer,
	.enter = handle_enter,
	.leave = handle_leave,
	.motion = handle_motion,
	.drop = handle_drop,
	.selection = handle_clipboard,
};

// What X11 apps tell us.

static void handle_status(struct poop_drops *drops, const uint32_t *data) {
	struct visit *visit = &drops->visit;
	if (visit->is_over)
		return;
	visit->is_waiting = false;
	judge(drops, (data[1] & 1U) != 0, read_action(drops, data[4]));
	go_on(drops);
}

// Old apps don't say whether it has worked. The Wayland app deletes what was
// moved.
static void handle_finished(struct poop_drops *drops, const uint32_t *data) {
	const struct visit *visit = &drops->visit;
	if (!visit->is_over)
		return;
	bool has_worked = true;
	uint32_t action = visit->action;
	if (visit->version >= VERSION) {
		has_worked = (data[1] & 1U) != 0;
		action = read_action(drops, data[2]);
	}
	if (has_worked && (action == COPY || action == MOVE)) {
		judge(drops, true, action);
		wl_data_offer_finish(drops->thing->proxy);
	}
	forget(drops);
}

static void handle_message(
	struct poop_drops *drops, const xcb_client_message_event_t *event) {
	const uint32_t *data = event->data.data32;
	if (event->window != drops->source || event->format != ALL_BITS ||
		drops->thing == NULL || data[0] != drops->visit.target)
		return;
	if (event->type == atom(drops, POOP_ATOM_XDND_STATUS))
		handle_status(drops, data);
	else if (event->type == atom(drops, POOP_ATOM_XDND_FINISHED))
		handle_finished(drops, data);
}

static void handle_end(struct poop_drops *drops, xcb_window_t window) {
	struct visit *visit = &drops->visit;
	if (drops->thing == NULL || window != visit->target)
		return;
	visit->target = XCB_WINDOW_NONE;
	visit->is_waiting = false;
	if (visit->is_dropped)
		forget(drops);
	else
		judge(drops, false, NOTHING);
}

void poop_drops_handle(
	struct poop_drops *drops, const xcb_generic_event_t *event) {
	if (drops == NULL)
		return;
	const void *any = event;
	poop_to_x11_handle(drops->to, event);
	unsigned type = event->response_type & 0x7fU; // also if an app sent it
	if (type == XCB_CLIENT_MESSAGE) {
		handle_message(drops, any);
	} else if (type == XCB_DESTROY_NOTIFY) {
		const xcb_destroy_notify_event_t *destroy = any;
		handle_end(drops, destroy->window);
	} else if (type == XCB_SELECTION_REQUEST) {
		const xcb_selection_request_event_t *request = any;
		if (request->selection == atom(drops, POOP_ATOM_XDND_SELECTION))
			poop_offer_answer(
				drops->thing != NULL ? &drops->thing->offer : NULL, drops->x11,
				drops->atoms, drops->to, request, XCB_CURRENT_TIME);
	}
}

struct poop_drops *poop_drops_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_access *access) {
	if (access->compositor == NULL || access->drags == NULL ||
		access->seat == NULL)
		return NULL;
	struct poop_drops *drops = calloc(1, sizeof(*drops));
	if (drops == NULL)
		return NULL;
	drops->x11 = x11;
	drops->atoms = atoms;
	drops->compositor = access->compositor;
	drops->to = poop_to_x11_create(x11, atoms, access->loop);
	drops->device =
		wl_data_device_manager_get_data_device(access->drags, access->seat);
	if (drops->to == NULL || drops->device == NULL) {
		poop_drops_destroy(drops);
		return NULL;
	}
	wl_data_device_add_listener(drops->device, &device_listener, drops);
	drops->root = xcb_setup_roots_iterator(xcb_get_setup(x11)).data->root;
	drops->source = xcb_generate_id(x11);
	xcb_create_window(x11, XCB_COPY_FROM_PARENT, drops->source, drops->root, 0,
		0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, 0, NULL);
	return drops;
}

void poop_drops_destroy(struct poop_drops *drops) {
	if (drops == NULL)
		return;
	free_thing(drops->newest);
	free_thing(drops->thing);
	poop_to_x11_destroy(drops->to);
	if (drops->device != NULL)
		wl_data_device_release(drops->device);
	free(drops);
}

struct poop_drop_site *poop_drops_add(
	struct poop_drops *drops, xcb_window_t window) {
	struct poop_drop_site *site =
		drops != NULL ? calloc(1, sizeof(*site)) : NULL;
	if (site == NULL)
		return NULL;
	site->window = window;
	site->surface = wl_compositor_create_surface(drops->compositor);
	if (site->surface == NULL) {
		free(site);
		return NULL;
	}
	wl_surface_set_user_data(site->surface, site);
	return site;
}

void poop_drops_remove(struct poop_drop_site *site) {
	if (site == NULL)
		return;
	wl_surface_destroy(site->surface);
	free(site);
}

struct wl_surface *poop_drop_site_surface(const struct poop_drop_site *site) {
	return site->surface;
}
