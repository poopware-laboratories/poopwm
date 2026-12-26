#include "poopwm/x11/drags.h"

#include "poopwm/x11/access.h"
#include "poopwm/x11/atoms.h"
#include "poopwm/x11/drops.h"
#include "poopwm/x11/from_x11.h"
#include "poopwm/x11/listing.h"
#include "poopwm/x11/names.h"
#include "poopwm/x11/xdnd.h"

#include <wayland-client-protocol.h>
#include <wayland-server-core.h>

#include <poopwm-x11-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xproto.h>

enum {
	EVERYTHING = INT16_MAX, // no place in an X server is beyond that
	PATIENCE_MS = 5000, // with an app after the user has let go
	HURRY_MS = 1000, // for others to say whether they want what was dropped
	ALL_BITS = 32, // the numbers in a message or property have that many
	MAX_ACTIONS = 16,
	WANTS_PLACES = 2, // a flag of XdndStatus
	NOTHING = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE,
	COPY = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
	ASK = WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK,
};

// What whoever is below the cursor would do now.
struct opinion {
	bool is_wanted;
	uint32_t action;
};

// Something that an app drags over our window. To poopwm, each time that it
// enters is a drag of its own.
struct visit {
	xcb_window_t app; // where it comes from. None if there is nothing
	uint32_t version; // of XDND, which the app and we know
	struct poop_listing listing;
	xcb_atom_t wish; // what the app wants to happen
	uint32_t actions; // so it allows these
	struct wl_data_source *source; // or NULL if poopwm doesn't take it
	struct opinion opinion;
	struct opinion told; // what the app knows of that
	bool is_dropped; // by the app
	bool is_over; // poopwm knows that it was dropped
};

struct poop_x11_drags {
	xcb_connection_t *x11;
	const struct poop_atoms *atoms;
	unsigned owner_event; // the number of the event about a new owner
	struct poopwm_x11_server_v1 *server;
	struct wl_data_device_manager *manager;
	struct wl_data_device *device;
	struct wl_surface *origin; // where all drags begin. It is never visible
	struct wl_event_source *deadline;
	struct poop_from_x11 *from;
	xcb_window_t ours; // drags what comes from Wayland apps
	xcb_window_t window; // which covers everything
	bool is_shown;
	bool can_drag; // an X11 app has something. Many keep it forever
	uint32_t below; // the cursor
	struct visit visit;
};

static xcb_atom_t atom(
	const struct poop_x11_drags *drags, enum poop_atom name) {
	return drags->atoms->ids[name];
}

// Our window.

static void show(struct poop_x11_drags *drags, bool is_shown) {
	if (drags->is_shown == is_shown)
		return;
	drags->is_shown = is_shown;
	if (!is_shown) {
		xcb_unmap_window(drags->x11, drags->window);
		return;
	}
	const uint32_t above = XCB_STACK_MODE_ABOVE;
	xcb_configure_window(
		drags->x11, drags->window, XCB_CONFIG_WINDOW_STACK_MODE, &above);
	xcb_map_window(drags->x11, drags->window);
}

// Between its own windows, an app needs nobody. Once the user has let go, it
// still has to find our window until it is done.
static void update_window(struct poop_x11_drags *drags) {
	if (drags->below == POOPWM_X11_SERVER_V1_BELOW_OTHER)
		show(drags, drags->can_drag);
	else if (drags->below == POOPWM_X11_SERVER_V1_BELOW_ITSELF ||
		drags->visit.app == XCB_WINDOW_NONE)
		show(drags, false);
}

// What we tell the app.

static void tell(const struct poop_x11_drags *drags, enum poop_atom message,
	const uint32_t rest[static 4]) {
	poop_xdnd_tell(drags->x11, drags->atoms, drags->window, drags->visit.app,
		message, rest);
}

static bool is_welcome(const struct opinion *opinion) {
	return opinion->is_wanted && opinion->action != NOTHING;
}

static void send_status(struct poop_x11_drags *drags) {
	struct visit *visit = &drags->visit;
	visit->told = visit->opinion;
	bool welcome = is_welcome(&visit->opinion);
	const uint32_t rest[4] = {
		(welcome ? 1U : 0U) | (unsigned)WANTS_PLACES,
		0,
		0,
		welcome ? poop_xdnd_name_action(drags->atoms, visit->opinion.action)
				: XCB_ATOM_NONE,
	};
	tell(drags, POOP_ATOM_XDND_STATUS, rest);
}

static void destroy_source(struct visit *visit) {
	if (visit->source != NULL)
		wl_data_source_destroy(visit->source);
	visit->source = NULL;
	visit->opinion = (struct opinion){0};
}

static void end_visit(struct poop_x11_drags *drags) {
	struct visit *visit = &drags->visit;
	destroy_source(visit);
	poop_listing_clear(&visit->listing);
	*visit = (struct visit){0};
	wl_event_source_timer_update(drags->deadline, 0);
	update_window(drags);
}

// Old apps don't get to know whether it has worked.
static void finish(struct poop_x11_drags *drags, bool has_worked) {
	const struct visit *visit = &drags->visit;
	uint32_t rest[4] = {0};
	if (visit->version >= POOP_XDND_VERSION && has_worked) {
		rest[0] = 1;
		rest[1] = poop_xdnd_name_action(drags->atoms, visit->opinion.action);
	}
	tell(drags, POOP_ATOM_XDND_FINISHED, rest);
	end_visit(drags);
}

static void drop(struct poop_x11_drags *drags) {
	drags->visit.is_over = true;
	wl_event_source_timer_update(drags->deadline, HURRY_MS);
	poopwm_x11_server_v1_drop(drags->server);
}

// What poopwm tells us.

static void handle_change(struct poop_x11_drags *drags) {
	const struct visit *visit = &drags->visit;
	bool welcome = is_welcome(&visit->opinion);
	if (visit->is_dropped) {
		if (welcome && !visit->is_over)
			drop(drags);
	} else if (welcome != is_welcome(&visit->told) ||
		visit->opinion.action != visit->told.action) {
		send_status(drags);
	}
}

static void handle_target(
	void *data, struct wl_data_source *source, const char *type) {
	(void)source;
	struct poop_x11_drags *drags = data;
	drags->visit.opinion.is_wanted = type != NULL;
	handle_change(drags);
}

static void handle_action(
	void *data, struct wl_data_source *source, uint32_t action) {
	(void)source;
	struct poop_x11_drags *drags = data;
	drags->visit.opinion.action = action;
	handle_change(drags);
}

static void handle_send(
	void *data, struct wl_data_source *source, const char *type, int32_t fd) {
	(void)source;
	const struct poop_x11_drags *drags = data;
	xcb_atom_t format = poop_listing_find(&drags->visit.listing, type);
	if (format != XCB_ATOM_NONE)
		poop_from_x11_fetch(
			drags->from, atom(drags, POOP_ATOM_XDND_SELECTION), format, fd);
	else
		close(fd);
}

// Nobody has taken it, or poopwm didn't let us drag it.
static void handle_cancelled(void *data, struct wl_data_source *source) {
	(void)source;
	struct poop_x11_drags *drags = data;
	destroy_source(&drags->visit);
	if (drags->visit.is_dropped)
		finish(drags, false);
	else
		handle_change(drags);
}

// Now it can take as long as it wants, for example to ask the user.
static void handle_performed(void *data, struct wl_data_source *source) {
	(void)source;
	const struct poop_x11_drags *drags = data;
	wl_event_source_timer_update(drags->deadline, 0);
}

static void handle_finished(void *data, struct wl_data_source *source) {
	(void)source;
	finish(data, true);
}

static const struct wl_data_source_listener source_listener = {
	.target = handle_target,
	.send = handle_send,
	.cancelled = handle_cancelled,
	.dnd_drop_performed = handle_performed,
	.dnd_finished = handle_finished,
	.action = handle_action,
};

static void start_drag(struct poop_x11_drags *drags) {
	struct visit *visit = &drags->visit;
	destroy_source(visit);
	visit->source = wl_data_device_manager_create_data_source(drags->manager);
	if (visit->source == NULL)
		return;
	wl_data_source_add_listener(visit->source, &source_listener, drags);
	for (size_t i = 0; i < visit->listing.format_count; i++)
		wl_data_source_offer(visit->source, visit->listing.formats[i].type);
	wl_data_source_set_actions(visit->source, visit->actions);
	wl_data_device_start_drag(
		drags->device, visit->source, drags->origin, NULL, 0);
}

// What the app tells us.

// A list of atoms that the app has written on its window.
static xcb_get_property_reply_t *read_list(const struct poop_x11_drags *drags,
	enum poop_atom property, uint32_t size, size_t *count) {
	xcb_get_property_reply_t *reply = xcb_get_property_reply(drags->x11,
		xcb_get_property(drags->x11, 0, drags->visit.app, atom(drags, property),
			XCB_GET_PROPERTY_TYPE_ANY, 0, size),
		NULL);
	*count = 0;
	if (reply != NULL && reply->format == ALL_BITS)
		*count =
			(size_t)xcb_get_property_value_length(reply) / sizeof(xcb_atom_t);
	return reply;
}

// A copy is always possible. Others may not know anything else.
static uint32_t read_actions(
	const struct poop_x11_drags *drags, xcb_atom_t wish) {
	uint32_t wanted = poop_xdnd_read_action(drags->atoms, wish);
	uint32_t actions = wanted | (uint32_t)COPY;
	if (wanted != ASK)
		return actions;
	size_t count = 0;
	xcb_get_property_reply_t *reply =
		read_list(drags, POOP_ATOM_XDND_ACTION_LIST, MAX_ACTIONS, &count);
	const xcb_atom_t *names =
		reply != NULL ? xcb_get_property_value(reply) : NULL;
	for (size_t i = 0; i < count; i++)
		actions |= poop_xdnd_read_action(drags->atoms, names[i]);
	free(reply);
	return actions;
}

static void handle_enter(struct poop_x11_drags *drags, const uint32_t *data) {
	struct visit *visit = &drags->visit;
	if (visit->is_dropped)
		finish(drags, false); // the user goes on with something else
	end_visit(drags);
	uint32_t version = poop_xdnd_agree(data[1] >> 24U);
	if (version == 0)
		return;
	visit->app = data[0];
	visit->version = version;
	if ((data[1] & 1U) != 0) {
		size_t count = 0;
		xcb_get_property_reply_t *reply =
			read_list(drags, POOP_ATOM_XDND_TYPE_LIST, POOP_MAX_NAMES, &count);
		if (reply != NULL)
			poop_listing_read(&visit->listing, drags->x11,
				xcb_get_property_value(reply), count);
		free(reply);
	} else {
		size_t count = 0;
		while (count < POOP_XDND_FEW && data[2 + count] != XCB_ATOM_NONE)
			count++;
		poop_listing_read(&visit->listing, drags->x11, data + 2, count);
	}
	if (drags->below == POOPWM_X11_SERVER_V1_BELOW_NOTHING)
		wl_event_source_timer_update(drags->deadline, PATIENCE_MS);
}

// We know better where the cursor is. But the app can change its mind, for
// example because the user presses Shift.
static void handle_position(
	struct poop_x11_drags *drags, const uint32_t *data) {
	struct visit *visit = &drags->visit;
	if (visit->is_dropped)
		return;
	uint32_t actions = visit->actions;
	if (visit->wish != data[4])
		actions = read_actions(drags, data[4]);
	bool is_new = visit->source == NULL || visit->actions != actions;
	visit->wish = data[4];
	visit->actions = actions;
	if (is_new)
		start_drag(drags);
	send_status(drags);
}

// Whoever is below the cursor may not have answered yet, and poopwm wouldn't
// wait for that.
static void handle_drop(struct poop_x11_drags *drags) {
	struct visit *visit = &drags->visit;
	if (visit->is_dropped)
		return;
	visit->is_dropped = true;
	if (visit->source == NULL)
		finish(drags, false);
	else if (is_welcome(&visit->opinion))
		drop(drags);
	else
		wl_event_source_timer_update(drags->deadline, HURRY_MS);
}

static void handle_message(
	struct poop_x11_drags *drags, const xcb_client_message_event_t *event) {
	const uint32_t *data = event->data.data32;
	if (event->window != drags->window || event->format != ALL_BITS)
		return;
	if (event->type == atom(drags, POOP_ATOM_XDND_ENTER)) {
		handle_enter(drags, data);
		return;
	}
	if (drags->visit.app == XCB_WINDOW_NONE || data[0] != drags->visit.app)
		return;
	if (event->type == atom(drags, POOP_ATOM_XDND_POSITION))
		handle_position(drags, data);
	else if (event->type == atom(drags, POOP_ATOM_XDND_LEAVE))
		end_visit(drags);
	else if (event->type == atom(drags, POOP_ATOM_XDND_DROP))
		handle_drop(drags);
}

// What happens otherwise.

static int handle_deadline(void *data) {
	struct poop_x11_drags *drags = data;
	if (drags->visit.is_dropped)
		finish(drags, false);
	else
		end_visit(drags);
	return 0;
}

// An app that ends has nothing any more, either.
static void handle_owner(struct poop_x11_drags *drags, xcb_window_t owner) {
	drags->can_drag = owner != XCB_WINDOW_NONE && owner != drags->ours;
	if (drags->can_drag)
		update_window(drags);
	else
		end_visit(drags);
}

void poop_x11_drags_look(struct poop_x11_drags *drags, uint32_t below) {
	if (drags == NULL)
		return;
	drags->below = below;
	if (drags->visit.app != XCB_WINDOW_NONE && !drags->visit.is_dropped)
		wl_event_source_timer_update(drags->deadline,
			below == POOPWM_X11_SERVER_V1_BELOW_NOTHING ? PATIENCE_MS : 0);
	update_window(drags);
}

void poop_x11_drags_handle(
	struct poop_x11_drags *drags, const xcb_generic_event_t *event) {
	if (drags == NULL)
		return;
	const void *any = event;
	poop_from_x11_handle(drags->from, event);
	unsigned type = event->response_type & 0x7fU; // also if an app sent it
	if (type == XCB_CLIENT_MESSAGE) {
		handle_message(drags, any);
	} else if (type == drags->owner_event) {
		const xcb_xfixes_selection_notify_event_t *change = any;
		if (change->selection == atom(drags, POOP_ATOM_XDND_SELECTION))
			handle_owner(drags, change->owner);
	}
}

static void create_window(struct poop_x11_drags *drags) {
	xcb_connection_t *x11 = drags->x11;
	drags->window = xcb_generate_id(x11);
	const uint32_t unmanaged = 1;
	xcb_create_window(x11, XCB_COPY_FROM_PARENT, drags->window,
		xcb_setup_roots_iterator(xcb_get_setup(x11)).data->root, 0, 0,
		EVERYTHING, EVERYTHING, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT, &unmanaged);
	const uint32_t version = POOP_XDND_VERSION;
	xcb_change_property(x11, XCB_PROP_MODE_REPLACE, drags->window,
		atom(drags, POOP_ATOM_XDND_AWARE), XCB_ATOM_ATOM, ALL_BITS, 1,
		&version);
	const uint32_t changes =
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE;
	xcb_xfixes_select_selection_input(
		x11, drags->window, atom(drags, POOP_ATOM_XDND_SELECTION), changes);
}

struct poop_x11_drags *poop_x11_drags_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, const struct poop_access *access,
	struct poopwm_x11_server_v1 *server, const struct poop_drops *drops) {
	const xcb_query_extension_reply_t *xfixes =
		xcb_get_extension_data(x11, &xcb_xfixes_id);
	struct poop_x11_drags *drags =
		xfixes != NULL && drops != NULL ? calloc(1, sizeof(*drags)) : NULL;
	if (drags == NULL)
		return NULL;
	*drags = (struct poop_x11_drags){
		.x11 = x11,
		.atoms = atoms,
		.owner_event =
			(unsigned)xfixes->first_event + XCB_XFIXES_SELECTION_NOTIFY,
		.server = server,
		.manager = access->drags,
		.device = poop_drops_device(drops),
		.ours = poop_drops_window(drops),
	};
	drags->origin = wl_compositor_create_surface(access->compositor);
	drags->deadline =
		wl_event_loop_add_timer(access->loop, handle_deadline, drags);
	drags->from = poop_from_x11_create(x11, atoms, access->loop);
	if (drags->origin == NULL || drags->deadline == NULL ||
		drags->from == NULL) {
		poop_x11_drags_destroy(drags);
		return NULL;
	}
	create_window(drags);
	return drags;
}

void poop_x11_drags_destroy(struct poop_x11_drags *drags) {
	if (drags == NULL)
		return;
	destroy_source(&drags->visit);
	poop_listing_clear(&drags->visit.listing);
	poop_from_x11_destroy(drags->from);
	if (drags->deadline != NULL)
		wl_event_source_remove(drags->deadline);
	if (drags->origin != NULL)
		wl_surface_destroy(drags->origin);
	free(drags);
}
