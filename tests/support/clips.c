#include "clips.h"

#include "app.h"
#include "helper.h"
#include "poop_test.h"
#include "x11_app.h"

#include <wayland-client-protocol.h>

#include <errno.h>
#include <ext-data-control-v1-client-protocol.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	PART_SIZE = 60000, // if there is more, the X11 program sends it in parts
	BYTES = 8,
	NUMBERS = 32,
	EVENT_SIZE = 32,
	MS_PER_S = 1000,
	NS_PER_MS = 1000000,
	WHOLE = 0x1fffffff,
};

static const char PROPERTY[] = "PASTED";

// What was pasted last.
static struct {
	char *data;
	size_t length;
} pasted;

static void clear_pasted(void) {
	free(pasted.data);
	pasted.data = NULL;
	pasted.length = 0;
}

static void add_pasted(const void *data, size_t length) {
	char *longer = realloc(pasted.data, pasted.length + length + 1);
	assert_non_null(longer);
	if (length > 0)
		memcpy(longer + pasted.length, data, length);
	pasted.data = longer;
	pasted.length += length;
	pasted.data[pasted.length] = '\0';
}

static struct poop_clip view_pasted(const char *format) {
	return (struct poop_clip){format, pasted.data, pasted.length};
}

// The X11 program.

static xcb_atom_t atom(struct poop_clip_x11 *x11, const char *name) {
	return poop_x11_app_atom(&x11->app, name);
}

static xcb_atom_t selection(
	struct poop_clip_x11 *x11, enum poop_clip_slot slot) {
	return slot == POOP_CLIP_COPIED ? atom(x11, "CLIPBOARD") : XCB_ATOM_PRIMARY;
}

static void write_property(const struct poop_clip_x11 *x11, xcb_window_t window,
	xcb_atom_t property, xcb_atom_t type, uint8_t bits, const void *data,
	size_t count) {
	xcb_change_property(x11->app.x11, XCB_PROP_MODE_REPLACE, window, property,
		type, bits, (uint32_t)count, data);
}

static void answer(const struct poop_clip_x11 *x11,
	const xcb_selection_request_event_t *request, bool is_there) {
	const xcb_selection_notify_event_t event = {
		.response_type = XCB_SELECTION_NOTIFY,
		.time = request->time,
		.requestor = request->requestor,
		.selection = request->selection,
		.target = request->target,
		.property = is_there ? request->property : XCB_ATOM_NONE,
	};
	char bytes[EVENT_SIZE] = {0};
	memcpy(bytes, &event, sizeof(event));
	xcb_send_event(x11->app.x11, 0, request->requestor, 0, bytes);
}

static void answer_with_list(
	struct poop_clip_x11 *x11, const xcb_selection_request_event_t *request) {
	bool is_copied = request->selection == atom(x11, "CLIPBOARD");
	int slot = is_copied ? POOP_CLIP_COPIED : POOP_CLIP_SELECTED;
	const xcb_atom_t usual[] = {
		atom(x11, "TARGETS"), atom(x11, x11->slots[slot].clip.format)};
	write_property(x11, request->requestor, request->property, XCB_ATOM_ATOM,
		NUMBERS, x11->list != NULL ? x11->list : usual,
		x11->list != NULL ? x11->list_length : 2);
	answer(x11, request, true);
}

static void answer_with_data(struct poop_clip_x11 *x11, int slot,
	const xcb_selection_request_event_t *request) {
	const struct poop_clip *clip = &x11->slots[slot].clip;
	if (clip->length <= PART_SIZE) {
		write_property(x11, request->requestor, request->property,
			request->target, BYTES, clip->data, clip->length);
		answer(x11, request, true);
		return;
	}
	const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
	const uint32_t at_least = 1;
	xcb_change_window_attributes(
		x11->app.x11, request->requestor, XCB_CW_EVENT_MASK, &events);
	write_property(x11, request->requestor, request->property,
		atom(x11, "INCR"), NUMBERS, &at_least, 1);
	x11->slots[slot].reader = request->requestor;
	x11->slots[slot].property = request->property;
	x11->slots[slot].sent = 0;
	answer(x11, request, true);
}

static void handle_request(
	struct poop_clip_x11 *x11, const xcb_selection_request_event_t *request) {
	x11->requests++;
	if (request->target == atom(x11, "TARGETS")) {
		x11->waiting = *request;
		if (!x11->hesitates)
			answer_with_list(x11, request);
		return;
	}
	bool is_copied = request->selection == atom(x11, "CLIPBOARD");
	int slot = is_copied ? POOP_CLIP_COPIED : POOP_CLIP_SELECTED;
	assert_int_equal(request->target, atom(x11, x11->slots[slot].clip.format));
	if (x11->refuses)
		answer(x11, request, false);
	else if (!x11->is_silent)
		answer_with_data(x11, slot, request);
}

static void send_part(struct poop_clip_x11 *x11, int slot) {
	const struct poop_clip *clip = &x11->slots[slot].clip;
	size_t sent = x11->slots[slot].sent;
	size_t length = clip->length - sent;
	if (length > PART_SIZE)
		length = PART_SIZE;
	write_property(x11, x11->slots[slot].reader, x11->slots[slot].property,
		atom(x11, clip->format), BYTES, clip->data + sent, length);
	x11->slots[slot].sent += length;
	if (length == 0)
		x11->slots[slot].reader = XCB_WINDOW_NONE;
}

static void handle_property(
	struct poop_clip_x11 *x11, const xcb_property_notify_event_t *event) {
	x11->time = event->time;
	if (event->state == XCB_PROPERTY_NEW_VALUE) {
		x11->has_part = x11->has_part || event->atom == atom(x11, PROPERTY);
		return;
	}
	for (int i = 0; i < POOP_CLIP_SLOTS; i++)
		if (x11->slots[i].reader == event->window &&
			x11->slots[i].property == event->atom)
			send_part(x11, i);
}

static void handle_x11(struct poop_clip_x11 *x11) {
	for (;;) {
		xcb_generic_event_t *event = xcb_poll_for_event(x11->app.x11);
		if (event == NULL)
			break;
		const void *any = event;
		unsigned type = event->response_type & 0x7fU;
		if (type == XCB_SELECTION_REQUEST) {
			handle_request(x11, any);
		} else if (type == XCB_PROPERTY_NOTIFY) {
			handle_property(x11, any);
		} else if (type == XCB_SELECTION_NOTIFY) {
			const xcb_selection_notify_event_t *notify = any;
			x11->answer = notify->property;
			x11->has_answer = true;
		}
		free(event);
	}
	assert_true(xcb_flush(x11->app.x11) > 0);
}

// The Wayland program.

static void handle_global(void *data, struct wl_registry *registry, uint32_t id,
	const char *interface, uint32_t version) {
	(void)version;
	struct poop_clip_wayland *wayland = data;
	if (strcmp(interface, ext_data_control_manager_v1_interface.name) == 0)
		wayland->manager = wl_registry_bind(
			registry, id, &ext_data_control_manager_v1_interface, 1);
}

static void ignore_removal(
	void *data, struct wl_registry *registry, uint32_t id) {
	(void)data;
	(void)registry;
	(void)id;
}

static const struct wl_registry_listener registry_listener = {
	.global = handle_global,
	.global_remove = ignore_removal,
};

static void handle_type(
	void *data, struct ext_data_control_offer_v1 *offer, const char *type) {
	(void)offer;
	struct poop_clip_wayland *wayland = data;
	size_t used = strlen(wayland->newest_types);
	if (used + strlen(type) + 2 > sizeof(wayland->newest_types))
		return; // no test looks at so many
	(void)snprintf(wayland->newest_types + used,
		sizeof(wayland->newest_types) - used, "%s ", type);
}

static const struct ext_data_control_offer_v1_listener offer_listener = {
	.offer = handle_type};

static void handle_offer(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)device;
	struct poop_clip_wayland *wayland = data;
	wayland->newest = offer;
	wayland->newest_types[0] = '\0';
	(void)ext_data_control_offer_v1_add_listener(
		offer, &offer_listener, wayland);
}

static void replace_offer(struct poop_clip_wayland *wayland, int slot,
	struct ext_data_control_offer_v1 *offer) {
	if (wayland->slots[slot].offer != NULL)
		ext_data_control_offer_v1_destroy(wayland->slots[slot].offer);
	wayland->slots[slot].offer = offer;
	wayland->slots[slot].changes++;
	memcpy(wayland->slots[slot].types,
		offer != NULL ? wayland->newest_types : "",
		offer != NULL ? sizeof(wayland->newest_types) : 1);
	wayland->newest = NULL;
}

static void handle_copied(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)device;
	replace_offer(data, POOP_CLIP_COPIED, offer);
}

static void handle_selected(void *data,
	struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)device;
	replace_offer(data, POOP_CLIP_SELECTED, offer);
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

static int find_source(const struct poop_clip_wayland *wayland,
	const struct ext_data_control_source_v1 *source) {
	for (int i = 0; i < POOP_CLIP_SLOTS; i++)
		if (wayland->slots[i].source == source)
			return i;
	fail_msg("somebody wants something that is not there any more");
	return 0;
}

static void handle_send(void *data, struct ext_data_control_source_v1 *source,
	const char *type, int32_t fd) {
	struct poop_clip_wayland *wayland = data;
	int slot = find_source(wayland, source);
	assert_string_equal(type, wayland->slots[slot].clip.format);
	assert_int_equal(wayland->slots[slot].reader, -1);
	assert_int_equal(fcntl(fd, F_SETFL, O_NONBLOCK), 0);
	wayland->slots[slot].reader = fd;
	wayland->slots[slot].sent = 0;
}

static void handle_cancelled(
	void *data, struct ext_data_control_source_v1 *source) {
	struct poop_clip_wayland *wayland = data;
	wayland->slots[find_source(wayland, source)].source = NULL;
	ext_data_control_source_v1_destroy(source);
}

static const struct ext_data_control_source_v1_listener source_listener = {
	.send = handle_send, .cancelled = handle_cancelled};

static bool is_pausing(struct poop_clip_wayland *wayland, int slot) {
	if (wayland->pause_ms == 0 ||
		wayland->slots[slot].sent < wayland->slots[slot].clip.length / 2)
		return false;
	struct timespec now;
	assert_int_equal(clock_gettime(CLOCK_MONOTONIC, &now), 0);
	if (wayland->pause_start.tv_sec == 0)
		wayland->pause_start = now;
	const struct timespec *start = &wayland->pause_start;
	if ((now.tv_sec - start->tv_sec) * MS_PER_S +
			(now.tv_nsec - start->tv_nsec) / NS_PER_MS <
		wayland->pause_ms)
		return true;
	wayland->pause_ms = 0;
	return false;
}

// As much as the pipe takes now.
static void write_data(struct poop_clip_wayland *wayland, int slot) {
	const struct poop_clip *clip = &wayland->slots[slot].clip;
	while (wayland->slots[slot].reader >= 0 && !is_pausing(wayland, slot)) {
		size_t sent = wayland->slots[slot].sent;
		ssize_t count = write(wayland->slots[slot].reader, clip->data + sent,
			clip->length - sent);
		if (count < 0 && errno == EAGAIN)
			return;
		if (count > 0)
			wayland->slots[slot].sent += (size_t)count;
		if (count < 0 || wayland->slots[slot].sent == clip->length) {
			close(wayland->slots[slot].reader);
			wayland->slots[slot].reader = -1;
		}
	}
}

// Both of them.

void poop_clips_turn(struct poop_clips *clips, int turn) {
	poop_helper_turn(clips->helper, turn);
	poop_app_sync(&clips->wayland.app);
	for (int i = 0; i < POOP_CLIP_SLOTS; i++)
		write_data(&clips->wayland, i);
	if (clips->x11.app.x11 != NULL)
		handle_x11(&clips->x11);
}

void poop_clips_start(struct poop_clips *clips, struct poop_helper *helper) {
	// A reader can leave at any time.
	(void)signal(SIGPIPE, SIG_IGN);
	*clips = (struct poop_clips){.helper = helper};
	struct poop_clip_wayland *wayland = &clips->wayland;
	for (int i = 0; i < POOP_CLIP_SLOTS; i++)
		wayland->slots[i].reader = -1;
	poop_app_start(&wayland->app, helper->display);
	wayland->registry = wl_display_get_registry(wayland->app.display);
	assert_non_null(wayland->registry);
	(void)wl_registry_add_listener(
		wayland->registry, &registry_listener, wayland);
	poop_app_sync(&wayland->app);
	assert_non_null(wayland->manager);
	wayland->device = ext_data_control_manager_v1_get_data_device(
		wayland->manager, wayland->app.seat);
	assert_non_null(wayland->device);
	(void)ext_data_control_device_v1_add_listener(
		wayland->device, &device_listener, wayland);
	poop_app_sync(&wayland->app);
}

void poop_clips_start_x11(struct poop_clips *clips) {
	struct poop_clip_x11 *x11 = &clips->x11;
	*x11 = (struct poop_clip_x11){.has_answer = false};
	poop_x11_app_start(&x11->app, clips->helper);
	const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
	x11->window = xcb_generate_id(x11->app.x11);
	xcb_create_window(x11->app.x11, XCB_COPY_FROM_PARENT, x11->window,
		x11->app.screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
	poop_x11_app_start(&clips->observer, clips->helper);
}

void poop_clips_stop_x11(struct poop_clips *clips) {
	poop_x11_app_stop(&clips->observer);
	poop_x11_app_stop(&clips->x11.app);
}

void poop_clips_stop(struct poop_clips *clips) {
	struct poop_clip_wayland *wayland = &clips->wayland;
	clear_pasted();
	if (clips->x11.app.x11 != NULL)
		poop_clips_stop_x11(clips);
	for (int i = 0; i < POOP_CLIP_SLOTS; i++) {
		if (wayland->slots[i].reader >= 0)
			close(wayland->slots[i].reader);
		if (wayland->slots[i].source != NULL)
			ext_data_control_source_v1_destroy(wayland->slots[i].source);
		if (wayland->slots[i].offer != NULL)
			ext_data_control_offer_v1_destroy(wayland->slots[i].offer);
	}
	ext_data_control_device_v1_destroy(wayland->device);
	ext_data_control_manager_v1_destroy(wayland->manager);
	wl_registry_destroy(wayland->registry);
	poop_app_stop(&wayland->app);
}

void poop_clips_sync(struct poop_clips *clips) {
	poop_clips_turn(clips, 0);
	if (clips->x11.app.x11 != NULL && !clips->is_frozen)
		poop_x11_app_sync(&clips->observer);
	poop_clips_turn(clips, 0);
}

void poop_clips_freeze(struct poop_clips *clips, bool is_frozen) {
	int signal = is_frozen ? SIGSTOP : SIGCONT;
	assert_int_equal(kill(clips->helper->process.pid, signal), 0);
	clips->is_frozen = is_frozen;
	poop_clips_sync(clips);
	poop_clips_sync(clips);
}

void poop_clips_copy_x11(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, const char *data, size_t length) {
	struct poop_clip_x11 *x11 = &clips->x11;
	int changes = clips->wayland.slots[slot].changes;
	int requests = x11->requests;
	x11->slots[slot].clip = (struct poop_clip){format, data, length};
	xcb_set_selection_owner(x11->app.x11,
		format != NULL ? x11->window : XCB_WINDOW_NONE, selection(x11, slot),
		XCB_CURRENT_TIME);
	poop_clips_sync(clips);
	if (format != NULL && !clips->is_frozen)
		assert_int_equal(x11->requests, requests + 1); // what there is
	if (!x11->hesitates && !clips->is_frozen)
		POOP_CLIPS_UNTIL(clips, clips->wayland.slots[slot].changes > changes);
	poop_clips_sync(clips);
}

void poop_clips_copy_wayland(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, const char *data, size_t length) {
	struct poop_clip_wayland *wayland = &clips->wayland;
	struct ext_data_control_source_v1 *source = NULL;
	if (format != NULL) {
		source =
			ext_data_control_manager_v1_create_data_source(wayland->manager);
		assert_non_null(source);
		(void)ext_data_control_source_v1_add_listener(
			source, &source_listener, wayland);
		ext_data_control_source_v1_offer(source, format);
		for (int i = 0; i < wayland->useless_formats; i++) {
			char useless[32];
			(void)snprintf(useless, sizeof(useless), "test/useless-%d", i);
			ext_data_control_source_v1_offer(source, useless);
		}
	}
	if (slot == POOP_CLIP_COPIED)
		ext_data_control_device_v1_set_selection(wayland->device, source);
	else
		ext_data_control_device_v1_set_primary_selection(
			wayland->device, source);
	if (wayland->slots[slot].source != NULL)
		ext_data_control_source_v1_destroy(wayland->slots[slot].source);
	wayland->slots[slot].source = source;
	wayland->slots[slot].clip = (struct poop_clip){format, data, length};
	poop_clips_sync(clips);
}

void poop_clips_ask_x11(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, xcb_window_t window) {
	struct poop_clip_x11 *x11 = &clips->x11;
	x11->has_answer = false;
	xcb_convert_selection(x11->app.x11, window, selection(x11, slot),
		atom(x11, format), atom(x11, PROPERTY), XCB_CURRENT_TIME);
	assert_true(xcb_flush(x11->app.x11) > 0);
}

// Deletes it, too. Says whether it was the announcement of many parts.
static bool read_property(
	struct poop_clip_x11 *x11, xcb_window_t window, size_t *length) {
	xcb_get_property_cookie_t cookie = xcb_get_property(x11->app.x11, 1, window,
		x11->answer, XCB_GET_PROPERTY_TYPE_ANY, 0, WHOLE);
	x11->has_part = false;
	xcb_get_property_reply_t *reply =
		poop_x11_app_wait(&x11->app, cookie.sequence);
	assert_non_null(reply);
	bool has_parts = reply->type == atom(x11, "INCR");
	*length = (size_t)xcb_get_property_value_length(reply);
	if (!has_parts)
		add_pasted(xcb_get_property_value(reply), *length);
	free(reply);
	return has_parts;
}

struct poop_clip poop_clips_take_x11(
	struct poop_clips *clips, xcb_window_t window) {
	struct poop_clip_x11 *x11 = &clips->x11;
	clear_pasted();
	POOP_CLIPS_UNTIL(clips, x11->has_answer);
	if (x11->answer == XCB_ATOM_NONE)
		return view_pasted(NULL);
	size_t length = 0;
	bool has_parts = read_property(x11, window, &length);
	while (has_parts && length > 0) {
		POOP_CLIPS_UNTIL(clips, x11->has_part);
		(void)read_property(x11, window, &length);
	}
	return view_pasted("pasted");
}

struct poop_clip poop_clips_paste_x11(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format) {
	poop_clips_ask_x11(clips, slot, format, clips->x11.window);
	return poop_clips_take_x11(clips, clips->x11.window);
}

int poop_clips_ask_wayland(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format) {
	struct poop_clip_wayland *wayland = &clips->wayland;
	int ends[2] = {-1, -1};
	assert_non_null(wayland->slots[slot].offer);
	assert_int_equal(pipe(ends), 0);
	assert_int_equal(fcntl(ends[0], F_SETFL, O_NONBLOCK), 0);
	ext_data_control_offer_v1_receive(
		wayland->slots[slot].offer, format, ends[1]);
	close(ends[1]);
	return ends[0];
}

// Whether there can be more.
static bool read_pasted(int fd) {
	char part[4096];
	ssize_t count = 0;
	do {
		count = read(fd, part, sizeof(part));
		if (count > 0)
			add_pasted(part, (size_t)count);
	} while (count > 0);
	return count < 0;
}

struct poop_clip poop_clips_take_wayland(struct poop_clips *clips, int fd) {
	clear_pasted();
	POOP_CLIPS_UNTIL(clips, !read_pasted(fd));
	close(fd);
	return view_pasted(pasted.length > 0 ? "pasted" : NULL);
}

struct poop_clip poop_clips_paste_wayland(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format) {
	if (clips->wayland.slots[slot].offer == NULL)
		return (struct poop_clip){NULL, NULL, 0};
	return poop_clips_take_wayland(
		clips, poop_clips_ask_wayland(clips, slot, format));
}

void poop_clips_stop_hesitating(struct poop_clips *clips) {
	clips->x11.hesitates = false;
	assert_int_not_equal(clips->x11.waiting.requestor, XCB_WINDOW_NONE);
	answer_with_list(&clips->x11, &clips->x11.waiting);
	poop_clips_sync(clips);
	poop_clips_sync(clips);
}

bool poop_clips_lists_x11(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format) {
	struct poop_clip list = poop_clips_paste_x11(clips, slot, "TARGETS");
	xcb_atom_t wanted = atom(&clips->x11, format);
	for (size_t i = 0; i + sizeof(wanted) <= list.length; i += sizeof(wanted))
		if (memcmp(list.data + i, &wanted, sizeof(wanted)) == 0)
			return true;
	return false;
}

xcb_window_t poop_clips_owner(
	struct poop_clips *clips, enum poop_clip_slot slot) {
	struct poop_x11_app *app = &clips->x11.app;
	xcb_get_selection_owner_cookie_t cookie =
		xcb_get_selection_owner(app->x11, selection(&clips->x11, slot));
	xcb_get_selection_owner_reply_t *reply =
		poop_x11_app_wait(app, cookie.sequence);
	assert_non_null(reply);
	xcb_window_t owner = reply->owner;
	free(reply);
	return owner;
}
