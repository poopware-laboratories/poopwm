#include "poopwm/x11/clipboard.h"

#include "poopwm/core/x11_formats.h"
#include "poopwm/x11/atoms.h"
#include "poopwm/x11/from_x11.h"
#include "poopwm/x11/to_x11.h"

#include <wayland-client-core.h>

#include <ext-data-control-v1-client-protocol.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xproto.h>

enum {
	COPIED,
	SELECTED, // for the middle button
	SLOTS,
	MAX_FORMATS = 128, // of one thing. Office programs have about 30
	MAX_NAME = 1024, // the Wayland connection breaks at 4096
	ALL_BITS = 32, // the numbers in a property have that many
};

// Names of formats.
struct names {
	char *all[MAX_FORMATS];
	size_t count;
};

// What a Wayland app offers.
struct offer {
	struct ext_data_control_offer_v1 *proxy;
	struct names types;
};

// What an X11 app offers, as poopwm knows it.
struct copy {
	struct ext_data_control_source_v1 *proxy;
	struct names names;
	xcb_atom_t atoms[MAX_FORMATS]; // of the names
	struct poop_x11_format formats[MAX_FORMATS + 2];
	size_t format_count;
};

// The last one who copies something has it, on both sides:
//
// - If that is a Wayland app, there is an offer, and the selection of the X
//   server is ours.
// - If it is an X11 app, there is a copy, and we ignore all offers: they are
//   older, or our own.
struct slot {
	struct poop_clipboard *clipboard;
	xcb_atom_t selection;
	xcb_window_t window;
	struct offer *offer; // or NULL
	struct copy *copy; // or NULL
	bool is_ours; // in the X server
	uint32_t claim; // the number of the request that has made it ours
	xcb_timestamp_t since; // or 0 if the X server has not told us yet
};

struct poop_clipboard {
	xcb_connection_t *x11;
	const struct poop_atoms *atoms;
	unsigned owner_event; // the number of the event about a new owner
	struct ext_data_control_manager_v1 *manager;
	struct ext_data_control_device_v1 *device;
	struct offer *newest; // we don't know yet for which slot
	struct poop_from_x11 *from;
	struct poop_to_x11 *to;
	struct slot slots[SLOTS];
};

static xcb_atom_t atom(
	const struct poop_clipboard *clipboard, enum poop_atom name) {
	return clipboard->atoms->ids[name];
}

// Says whether there was room and memory for it.
static bool add_name(struct names *names, const char *name, size_t length) {
	if (names->count >= MAX_FORMATS || length > MAX_NAME)
		return false;
	char *own = strndup(name, length);
	if (own == NULL)
		return false;
	names->all[names->count++] = own;
	return true;
}

static void free_names(struct names *names) {
	for (size_t i = 0; i < names->count; i++)
		free(names->all[i]);
	names->count = 0;
}

static const char *const *view(const struct names *names) {
	return (const char *const *)names->all;
}

// Who has the selection of the X server.

static void claim(struct slot *slot) {
	xcb_void_cookie_t cookie = xcb_set_selection_owner(
		slot->clipboard->x11, slot->window, slot->selection, XCB_CURRENT_TIME);
	slot->is_ours = true;
	slot->claim = cookie.sequence;
	slot->since = 0;
}

// Only with the time, the X server knows that we don't mean the next owner. If
// we don't have it yet, this happens later.
static void release(struct slot *slot) {
	if (!slot->is_ours || slot->since == 0)
		return;
	xcb_set_selection_owner(
		slot->clipboard->x11, XCB_WINDOW_NONE, slot->selection, slot->since);
	slot->is_ours = false;
}

// What Wayland apps offer.

static void free_offer(struct offer *offer) {
	if (offer == NULL)
		return;
	ext_data_control_offer_v1_destroy(offer->proxy);
	free_names(&offer->types);
	free(offer);
}

static void handle_type(
	void *data, struct ext_data_control_offer_v1 *proxy, const char *type) {
	(void)proxy;
	struct offer *offer = data;
	(void)add_name(&offer->types, type, strlen(type));
}

static const struct ext_data_control_offer_v1_listener offer_listener = {
	.offer = handle_type};

static void handle_offer(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *proxy) {
	(void)device;
	struct poop_clipboard *clipboard = data;
	free_offer(clipboard->newest);
	clipboard->newest = calloc(1, sizeof(*clipboard->newest));
	if (clipboard->newest == NULL) {
		ext_data_control_offer_v1_destroy(proxy);
		return;
	}
	clipboard->newest->proxy = proxy;
	ext_data_control_offer_v1_add_listener(
		proxy, &offer_listener, clipboard->newest);
}

// proxy is what handle_offer() has just seen, or NULL.
static void replace_offer(
	struct slot *slot, const struct ext_data_control_offer_v1 *proxy) {
	struct offer *offer = NULL;
	if (proxy != NULL) {
		offer = slot->clipboard->newest;
		slot->clipboard->newest = NULL;
	}
	free_offer(slot->offer);
	slot->offer = NULL;
	if (slot->copy != NULL) {
		free_offer(offer);
		return;
	}
	slot->offer = offer;
	if (offer != NULL)
		claim(slot);
	else
		release(slot);
}

static void handle_copied(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *proxy) {
	(void)device;
	struct poop_clipboard *clipboard = data;
	replace_offer(&clipboard->slots[COPIED], proxy);
}

static void handle_selected(void *data,
	struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *proxy) {
	(void)device;
	struct poop_clipboard *clipboard = data;
	replace_offer(&clipboard->slots[SELECTED], proxy);
}

static void ignore_end(void *data, struct ext_data_control_device_v1 *device) {
	(void)data;
	(void)device;
}

static const struct ext_data_control_device_v1_listener device_listener = {
	.data_offer = handle_offer,
	.selection = handle_copied,
	.finished = ignore_end,
	.primary_selection = handle_selected,
};

// What X11 apps offer.

static void free_copy(struct copy *copy) {
	if (copy == NULL)
		return;
	if (copy->proxy != NULL)
		ext_data_control_source_v1_destroy(copy->proxy);
	free_names(&copy->names);
	free(copy);
}

static void handle_send(void *data, struct ext_data_control_source_v1 *source,
	const char *type, int32_t fd) {
	(void)source;
	const struct slot *slot = data;
	const struct copy *copy = slot->copy;
	for (size_t i = 0; i < copy->format_count; i++) {
		if (strcmp(copy->formats[i].type, type) != 0)
			continue;
		poop_from_x11_fetch(slot->clipboard->from, slot->selection,
			copy->atoms[copy->formats[i].name], fd);
		return;
	}
	close(fd);
}

// A Wayland app has copied something else, or somebody has cleared it. X11 apps
// don't get the old one any more, either.
static void handle_cancelled(
	void *data, struct ext_data_control_source_v1 *source) {
	(void)source;
	struct slot *slot = data;
	free_copy(slot->copy);
	slot->copy = NULL;
	claim(slot);
}

static const struct ext_data_control_source_v1_listener source_listener = {
	.send = handle_send, .cancelled = handle_cancelled};

// Asks for all names at once, so it waits for the X server only once.
static void read_names(const struct poop_clipboard *clipboard,
	struct copy *copy, const xcb_atom_t *atoms, size_t count) {
	xcb_get_atom_name_cookie_t cookies[MAX_FORMATS];
	for (size_t i = 0; i < count; i++)
		cookies[i] = xcb_get_atom_name(clipboard->x11, atoms[i]);
	for (size_t i = 0; i < count; i++) {
		xcb_get_atom_name_reply_t *reply =
			xcb_get_atom_name_reply(clipboard->x11, cookies[i], NULL);
		if (reply != NULL &&
			add_name(&copy->names, xcb_get_atom_name_name(reply),
				(size_t)xcb_get_atom_name_name_length(reply)))
			copy->atoms[copy->names.count - 1] = atoms[i];
		free(reply);
	}
	copy->format_count = poop_x11_format_types(
		view(&copy->names), copy->names.count, copy->formats, MAX_FORMATS + 2);
}

// The list that the app has written on our window. An app that offers nothing
// that others understand has an empty one.
static void read_list(const struct slot *slot, struct copy *copy) {
	const struct poop_clipboard *clipboard = slot->clipboard;
	xcb_get_property_cookie_t cookie = xcb_get_property(clipboard->x11, 1,
		slot->window, atom(clipboard, POOP_ATOM_POOPWM_SELECTION),
		XCB_GET_PROPERTY_TYPE_ANY, 0, MAX_FORMATS);
	xcb_get_property_reply_t *reply =
		xcb_get_property_reply(clipboard->x11, cookie, NULL);
	if (reply != NULL && reply->format == ALL_BITS)
		read_names(clipboard, copy, xcb_get_property_value(reply),
			(size_t)xcb_get_property_value_length(reply) / sizeof(xcb_atom_t));
	free(reply);
}

static void tell_poopwm(struct slot *slot, const struct copy *copy) {
	struct poop_clipboard *clipboard = slot->clipboard;
	ext_data_control_source_v1_add_listener(
		copy->proxy, &source_listener, slot);
	for (size_t i = 0; i < copy->format_count; i++)
		ext_data_control_source_v1_offer(copy->proxy, copy->formats[i].type);
	if (slot == &clipboard->slots[COPIED])
		ext_data_control_device_v1_set_selection(
			clipboard->device, copy->proxy);
	else
		ext_data_control_device_v1_set_primary_selection(
			clipboard->device, copy->proxy);
}

static void handle_list(
	struct slot *slot, const xcb_selection_notify_event_t *event) {
	if (slot->is_ours)
		return; // a Wayland app was faster
	struct copy *copy = calloc(1, sizeof(*copy));
	if (copy == NULL)
		return;
	copy->proxy = ext_data_control_manager_v1_create_data_source(
		slot->clipboard->manager);
	if (copy->proxy == NULL) {
		free_copy(copy);
		return;
	}
	if (event->property != XCB_ATOM_NONE)
		read_list(slot, copy);
	tell_poopwm(slot, copy);
	free_copy(slot->copy); // only now, so that there is always something
	slot->copy = copy;
}

static void handle_owner(struct slot *slot,
	const xcb_xfixes_selection_notify_event_t *event, uint32_t sequence) {
	if ((int32_t)(sequence - slot->claim) < 0)
		return; // we have taken it since
	if (event->owner == slot->window) {
		slot->since = event->selection_timestamp;
		if (slot->offer == NULL)
			release(slot);
		return;
	}
	slot->is_ours = false;
	if (event->owner == XCB_WINDOW_NONE) {
		free_copy(slot->copy);
		slot->copy = NULL;
		return;
	}
	const struct poop_clipboard *clipboard = slot->clipboard;
	xcb_convert_selection(clipboard->x11, slot->window, slot->selection,
		atom(clipboard, POOP_ATOM_TARGETS),
		atom(clipboard, POOP_ATOM_POOPWM_SELECTION),
		event->selection_timestamp);
}

// What X11 apps ask us for.

static void write_numbers(const struct poop_clipboard *clipboard,
	const xcb_selection_request_event_t *request, xcb_atom_t type,
	const uint32_t *numbers, size_t count) {
	xcb_change_property(clipboard->x11, XCB_PROP_MODE_REPLACE,
		request->requestor, request->property, type, ALL_BITS, (uint32_t)count,
		numbers);
	poop_to_x11_answer(clipboard->x11, request, true);
}

static void send_list(const struct poop_clipboard *clipboard,
	const struct offer *offer, const xcb_selection_request_event_t *request) {
	const char *names[MAX_FORMATS + 1];
	xcb_intern_atom_cookie_t cookies[MAX_FORMATS + 1];
	size_t count = poop_x11_format_names(
		view(&offer->types), offer->types.count, names, MAX_FORMATS + 1);
	for (size_t i = 0; i < count; i++)
		cookies[i] = xcb_intern_atom(
			clipboard->x11, 0, (uint16_t)strlen(names[i]), names[i]);
	uint32_t atoms[MAX_FORMATS + 3] = {atom(clipboard, POOP_ATOM_TARGETS),
		atom(clipboard, POOP_ATOM_TIMESTAMP)};
	size_t used = 2;
	for (size_t i = 0; i < count; i++) {
		xcb_intern_atom_reply_t *reply =
			xcb_intern_atom_reply(clipboard->x11, cookies[i], NULL);
		if (reply != NULL)
			atoms[used++] = reply->atom;
		free(reply);
	}
	write_numbers(clipboard, request, XCB_ATOM_ATOM, atoms, used);
}

// The MIME type that the Wayland app knows, or NULL.
static const char *find_type(const struct poop_clipboard *clipboard,
	const struct offer *offer, xcb_atom_t format) {
	xcb_get_atom_name_reply_t *reply = xcb_get_atom_name_reply(
		clipboard->x11, xcb_get_atom_name(clipboard->x11, format), NULL);
	if (reply == NULL)
		return NULL;
	char *name = strndup(xcb_get_atom_name_name(reply),
		(size_t)xcb_get_atom_name_name_length(reply));
	free(reply);
	size_t pick = 0;
	bool fits = name != NULL &&
		poop_x11_format_pick(
			name, view(&offer->types), offer->types.count, &pick);
	free(name);
	return fits ? offer->types.all[pick] : NULL;
}

static void send_data(const struct poop_clipboard *clipboard,
	const struct offer *offer, const xcb_selection_request_event_t *request) {
	const char *type = find_type(clipboard, offer, request->target);
	int ends[2] = {-1, -1};
	if (type == NULL || pipe(ends) != 0) {
		poop_to_x11_answer(clipboard->x11, request, false);
		return;
	}
	(void)fcntl(ends[0], F_SETFD, FD_CLOEXEC);
	(void)fcntl(ends[1], F_SETFD, FD_CLOEXEC);
	ext_data_control_offer_v1_receive(offer->proxy, type, ends[1]);
	close(ends[1]);
	poop_to_x11_hand_over(clipboard->to, request, ends[0]);
}

static void handle_request(
	const struct slot *slot, const xcb_selection_request_event_t *event) {
	const struct poop_clipboard *clipboard = slot->clipboard;
	xcb_selection_request_event_t request = *event;
	if (request.property == XCB_ATOM_NONE)
		request.property = request.target; // as very old apps expect
	if (slot->offer == NULL)
		poop_to_x11_answer(clipboard->x11, &request, false);
	else if (request.target == atom(clipboard, POOP_ATOM_TARGETS))
		send_list(clipboard, slot->offer, &request);
	else if (request.target == atom(clipboard, POOP_ATOM_TIMESTAMP))
		write_numbers(clipboard, &request, XCB_ATOM_INTEGER, &slot->since, 1);
	else
		send_data(clipboard, slot->offer, &request);
}

static struct slot *find_slot(
	struct poop_clipboard *clipboard, xcb_atom_t selection) {
	for (size_t i = 0; i < SLOTS; i++)
		if (clipboard->slots[i].selection == selection)
			return &clipboard->slots[i];
	return NULL;
}

void poop_clipboard_handle(
	struct poop_clipboard *clipboard, const xcb_generic_event_t *event) {
	const void *any = event;
	poop_from_x11_handle(clipboard->from, event);
	poop_to_x11_handle(clipboard->to, event);
	unsigned type = event->response_type & 0x7fU; // also if an app sent it
	if (type == clipboard->owner_event) {
		const xcb_xfixes_selection_notify_event_t *change = any;
		struct slot *slot = find_slot(clipboard, change->selection);
		if (slot != NULL)
			handle_owner(slot, change, event->full_sequence);
	} else if (type == XCB_SELECTION_NOTIFY) {
		const xcb_selection_notify_event_t *answer = any;
		struct slot *slot = find_slot(clipboard, answer->selection);
		if (slot != NULL && answer->requestor == slot->window)
			handle_list(slot, answer);
	} else if (type == XCB_SELECTION_REQUEST) {
		const xcb_selection_request_event_t *request = any;
		const struct slot *slot = find_slot(clipboard, request->selection);
		if (slot != NULL)
			handle_request(slot, request);
	}
}

static void open_slot(
	struct poop_clipboard *clipboard, struct slot *slot, xcb_atom_t selection) {
	xcb_connection_t *x11 = clipboard->x11;
	slot->clipboard = clipboard;
	slot->selection = selection;
	slot->window = xcb_generate_id(x11);
	xcb_create_window(x11, XCB_COPY_FROM_PARENT, slot->window,
		xcb_setup_roots_iterator(xcb_get_setup(x11)).data->root, 0, 0, 1, 1, 0,
		XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, 0, NULL);
	const uint32_t changes =
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
		(uint32_t)XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE;
	xcb_xfixes_select_selection_input(x11, slot->window, selection, changes);
}

struct poop_clipboard *poop_clipboard_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms,
	const struct poop_clipboard_access *access) {
	const xcb_query_extension_reply_t *xfixes =
		xcb_get_extension_data(x11, &xcb_xfixes_id);
	if (access->manager == NULL || access->seat == NULL || xfixes == NULL)
		return NULL;
	struct poop_clipboard *clipboard = calloc(1, sizeof(*clipboard));
	if (clipboard == NULL)
		return NULL;
	clipboard->x11 = x11;
	clipboard->atoms = atoms;
	clipboard->owner_event =
		(unsigned)xfixes->first_event + XCB_XFIXES_SELECTION_NOTIFY;
	clipboard->manager = access->manager;
	clipboard->from = poop_from_x11_create(x11, atoms, access->loop);
	clipboard->to = poop_to_x11_create(x11, atoms, access->loop);
	open_slot(clipboard, &clipboard->slots[COPIED],
		atom(clipboard, POOP_ATOM_CLIPBOARD));
	open_slot(clipboard, &clipboard->slots[SELECTED], XCB_ATOM_PRIMARY);
	clipboard->device = ext_data_control_manager_v1_get_data_device(
		access->manager, access->seat);
	if (clipboard->from == NULL || clipboard->to == NULL ||
		clipboard->device == NULL) {
		poop_clipboard_destroy(clipboard);
		return NULL;
	}
	ext_data_control_device_v1_add_listener(
		clipboard->device, &device_listener, clipboard);
	(void)wl_display_roundtrip(access->poopwm); // the loop asks for errors
	return clipboard;
}

void poop_clipboard_destroy(struct poop_clipboard *clipboard) {
	if (clipboard == NULL)
		return;
	poop_from_x11_destroy(clipboard->from);
	poop_to_x11_destroy(clipboard->to);
	for (size_t i = 0; i < SLOTS; i++) {
		free_offer(clipboard->slots[i].offer);
		free_copy(clipboard->slots[i].copy);
	}
	free_offer(clipboard->newest);
	if (clipboard->device != NULL)
		ext_data_control_device_v1_destroy(clipboard->device);
	free(clipboard);
}
