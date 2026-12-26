#include "exchange.h"

#include "app.h"
#include "poop_test.h"

#include <wayland-client-protocol.h>
#include <wayland-util.h>

#include <primary-selection-unstable-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char TEXT[] = "text/plain";

static void write_text(const char *text, int32_t fd) {
	assert_non_null(text);
	assert_int_equal(write(fd, text, strlen(text)), strlen(text));
	close(fd);
}

static void handle_target(
	void *data, struct wl_data_source *source, const char *type) {
	(void)source;
	struct poop_exchange *exchange = data;
	exchange->is_wanted = type != NULL;
}

static void handle_send(
	void *data, struct wl_data_source *source, const char *type, int32_t fd) {
	struct poop_exchange *exchange = data;
	assert_string_equal(type, TEXT);
	write_text(
		source == exchange->drag ? exchange->dragged : exchange->copied, fd);
}

static void handle_cancelled(void *data, struct wl_data_source *source) {
	struct poop_exchange *exchange = data;
	exchange->refusals++;
	if (source == exchange->drag)
		exchange->drag = NULL;
	if (source == exchange->copy)
		exchange->copy = NULL;
	wl_data_source_destroy(source);
}

static void handle_performed(void *data, struct wl_data_source *source) {
	(void)source;
	struct poop_exchange *exchange = data;
	exchange->is_performed = true;
}

static void handle_finished(void *data, struct wl_data_source *source) {
	struct poop_exchange *exchange = data;
	exchange->finishes++;
	if (source == exchange->drag)
		exchange->drag = NULL;
	wl_data_source_destroy(source);
}

static void handle_action(
	void *data, struct wl_data_source *source, uint32_t action) {
	(void)source;
	struct poop_exchange *exchange = data;
	exchange->action = action;
}

static const struct wl_data_source_listener source_listener = {
	.target = handle_target,
	.send = handle_send,
	.cancelled = handle_cancelled,
	.dnd_drop_performed = handle_performed,
	.dnd_finished = handle_finished,
	.action = handle_action,
};

static void drop_offer(struct wl_data_offer **offer) {
	if (*offer != NULL)
		wl_data_offer_destroy(*offer);
	*offer = NULL;
}

static void handle_type(
	void *data, struct wl_data_offer *offer, const char *type) {
	struct poop_exchange *exchange = data;
	if (offer != exchange->newest)
		return;
	size_t used = strlen(exchange->newest_types);
	(void)snprintf(exchange->newest_types + used,
		sizeof(exchange->newest_types) - used, "%s ", type);
}

// What the source allows, and what will be done with it.
static void ignore_actions(
	void *data, struct wl_data_offer *offer, uint32_t actions) {
	(void)data;
	(void)offer;
	(void)actions;
}

static const struct wl_data_offer_listener offer_listener = {
	.offer = handle_type,
	.source_actions = ignore_actions,
	.action = ignore_actions,
};

static void handle_offer(
	void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
	(void)device;
	struct poop_exchange *exchange = data;
	exchange->newest = offer;
	exchange->newest_types[0] = '\0';
	wl_data_offer_add_listener(offer, &offer_listener, exchange);
}

static void handle_drag_enter(void *data, struct wl_data_device *device,
	uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
	struct wl_data_offer *offer) {
	(void)device;
	struct poop_exchange *exchange = data;
	exchange->below = surface;
	exchange->x = wl_fixed_to_int(x);
	exchange->y = wl_fixed_to_int(y);
	exchange->is_dropped = false;
	drop_offer(&exchange->incoming);
	exchange->incoming = offer;
	exchange->newest = NULL;
	if (offer == NULL)
		return;
	memcpy(exchange->types, exchange->newest_types, sizeof(exchange->types));
	if (exchange->refuses)
		return;
	wl_data_offer_accept(offer, serial, TEXT);
	uint32_t wish = exchange->wish;
	if (wish == 0)
		wish = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
	wl_data_offer_set_actions(offer, wish, wish);
}

static void handle_drag_leave(void *data, struct wl_data_device *device) {
	(void)device;
	struct poop_exchange *exchange = data;
	exchange->below = NULL;
	if (!exchange->is_dropped)
		drop_offer(&exchange->incoming);
}

static void handle_drag_motion(void *data, struct wl_data_device *device,
	uint32_t time, wl_fixed_t x, wl_fixed_t y) {
	(void)device;
	(void)time;
	struct poop_exchange *exchange = data;
	exchange->motions++;
	exchange->x = wl_fixed_to_int(x);
	exchange->y = wl_fixed_to_int(y);
}

static void handle_drop(void *data, struct wl_data_device *device) {
	(void)device;
	struct poop_exchange *exchange = data;
	exchange->is_dropped = true;
}

static void handle_clipboard(
	void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
	(void)device;
	struct poop_exchange *exchange = data;
	drop_offer(&exchange->clipboard);
	exchange->clipboard = offer;
	exchange->newest = NULL;
}

static const struct wl_data_device_listener device_listener = {
	.data_offer = handle_offer,
	.enter = handle_drag_enter,
	.leave = handle_drag_leave,
	.motion = handle_drag_motion,
	.drop = handle_drop,
	.selection = handle_clipboard,
};

static void handle_primary_send(void *data,
	struct zwp_primary_selection_source_v1 *source, const char *type,
	int32_t fd) {
	(void)source;
	const struct poop_exchange *exchange = data;
	assert_string_equal(type, TEXT);
	write_text(exchange->selected, fd);
}

static void handle_primary_cancelled(
	void *data, struct zwp_primary_selection_source_v1 *source) {
	struct poop_exchange *exchange = data;
	exchange->refusals++;
	if (source == exchange->selection)
		exchange->selection = NULL;
	zwp_primary_selection_source_v1_destroy(source);
}

static const struct zwp_primary_selection_source_v1_listener
	primary_source_listener = {
		.send = handle_primary_send,
		.cancelled = handle_primary_cancelled,
};

static void handle_primary_offer(void *data,
	struct zwp_primary_selection_device_v1 *device,
	struct zwp_primary_selection_offer_v1 *offer) {
	(void)device;
	struct poop_exchange *exchange = data;
	exchange->newest_primary = offer;
}

static void handle_primary(void *data,
	struct zwp_primary_selection_device_v1 *device,
	struct zwp_primary_selection_offer_v1 *offer) {
	(void)device;
	struct poop_exchange *exchange = data;
	if (exchange->primary != NULL)
		zwp_primary_selection_offer_v1_destroy(exchange->primary);
	exchange->primary = offer;
	exchange->newest_primary = NULL;
}

static const struct zwp_primary_selection_device_v1_listener
	primary_device_listener = {
		.data_offer = handle_primary_offer,
		.selection = handle_primary,
};

void poop_exchange_bind(struct poop_exchange *exchange,
	struct wl_registry *registry, uint32_t name, const char *interface) {
	if (strcmp(interface, "wl_data_device_manager") == 0)
		exchange->manager = wl_registry_bind(
			registry, name, &wl_data_device_manager_interface, 3);
	if (strcmp(interface, "zwp_primary_selection_device_manager_v1") == 0)
		exchange->primary_manager = wl_registry_bind(registry, name,
			&zwp_primary_selection_device_manager_v1_interface, 1);
	struct wl_seat *seat = exchange->app->seat;
	if (seat == NULL)
		return;
	if (exchange->manager != NULL && exchange->device == NULL) {
		exchange->device =
			wl_data_device_manager_get_data_device(exchange->manager, seat);
		assert_non_null(exchange->device);
		(void)wl_data_device_add_listener(
			exchange->device, &device_listener, exchange);
	}
	if (exchange->primary_manager != NULL && exchange->primary_device == NULL) {
		exchange->primary_device =
			zwp_primary_selection_device_manager_v1_get_device(
				exchange->primary_manager, seat);
		assert_non_null(exchange->primary_device);
		(void)zwp_primary_selection_device_v1_add_listener(
			exchange->primary_device, &primary_device_listener, exchange);
	}
}

static void forget_drag(struct poop_exchange *exchange) {
	if (exchange->drag != NULL)
		wl_data_source_destroy(exchange->drag);
	if (exchange->picture != NULL)
		wl_surface_destroy(exchange->picture);
	if (exchange->picture_buffer != NULL)
		wl_buffer_destroy(exchange->picture_buffer);
	exchange->drag = NULL;
	exchange->picture = NULL;
	exchange->picture_buffer = NULL;
	exchange->is_wanted = false;
	exchange->is_performed = false;
	exchange->action = 0;
}

void poop_exchange_finish(struct poop_exchange *exchange) {
	forget_drag(exchange);
	if (exchange->copy != NULL)
		wl_data_source_destroy(exchange->copy);
	if (exchange->selection != NULL)
		zwp_primary_selection_source_v1_destroy(exchange->selection);
	drop_offer(&exchange->newest);
	drop_offer(&exchange->clipboard);
	drop_offer(&exchange->incoming);
	if (exchange->newest_primary != NULL)
		zwp_primary_selection_offer_v1_destroy(exchange->newest_primary);
	if (exchange->primary != NULL)
		zwp_primary_selection_offer_v1_destroy(exchange->primary);
	if (exchange->device != NULL)
		wl_data_device_destroy(exchange->device);
	if (exchange->primary_device != NULL)
		zwp_primary_selection_device_v1_destroy(exchange->primary_device);
	if (exchange->manager != NULL)
		wl_data_device_manager_destroy(exchange->manager);
	if (exchange->primary_manager != NULL)
		zwp_primary_selection_device_manager_v1_destroy(
			exchange->primary_manager);
	*exchange = (struct poop_exchange){0};
}

static struct wl_data_source *create_source(struct poop_exchange *exchange) {
	assert_non_null(exchange->manager);
	assert_non_null(exchange->device);
	struct wl_data_source *source =
		wl_data_device_manager_create_data_source(exchange->manager);
	assert_non_null(source);
	(void)wl_data_source_add_listener(source, &source_listener, exchange);
	wl_data_source_offer(source, TEXT);
	return source;
}

void poop_app_copy(struct poop_app *app, const char *text, uint32_t serial) {
	struct poop_exchange *exchange = &app->exchange;
	struct wl_data_source *source = create_source(exchange);
	wl_data_device_set_selection(exchange->device, source, serial);
	if (exchange->copy != NULL)
		wl_data_source_destroy(exchange->copy);
	exchange->copy = source;
	exchange->copied = text;
	poop_app_sync(app);
}

void poop_app_select(struct poop_app *app, const char *text, uint32_t serial) {
	struct poop_exchange *exchange = &app->exchange;
	assert_non_null(exchange->primary_manager);
	assert_non_null(exchange->primary_device);
	struct zwp_primary_selection_source_v1 *source =
		zwp_primary_selection_device_manager_v1_create_source(
			exchange->primary_manager);
	assert_non_null(source);
	(void)zwp_primary_selection_source_v1_add_listener(
		source, &primary_source_listener, exchange);
	zwp_primary_selection_source_v1_offer(source, TEXT);
	zwp_primary_selection_device_v1_set_selection(
		exchange->primary_device, source, serial);
	if (exchange->selection != NULL)
		zwp_primary_selection_source_v1_destroy(exchange->selection);
	exchange->selection = source;
	exchange->selected = text;
	poop_app_sync(app);
}

// Closes the end that the other app writes to, and reads what it wrote.
const char *poop_app_receive(
	struct poop_app *app, struct poop_app *from, const int ends[2]) {
	static char text[64];
	poop_app_sync(app);
	close(ends[1]);
	if (from != NULL)
		poop_app_sync(from);
	ssize_t length = read(ends[0], text, sizeof(text) - 1);
	close(ends[0]);
	if (length < 0)
		fail_msg("could not read what was pasted");
	text[length] = '\0';
	return text;
}

const char *poop_app_paste(struct poop_app *app, struct poop_app *from) {
	if (app->exchange.clipboard == NULL)
		return "";
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	wl_data_offer_receive(app->exchange.clipboard, TEXT, ends[1]);
	return poop_app_receive(app, from, ends);
}

const char *poop_app_paste_selected(
	struct poop_app *app, struct poop_app *from) {
	if (app->exchange.primary == NULL)
		return "";
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	zwp_primary_selection_offer_v1_receive(
		app->exchange.primary, TEXT, ends[1]);
	return poop_app_receive(app, from, ends);
}

void poop_app_drag(struct poop_app_window *window, const char *text,
	uint32_t serial, int size, uint32_t color) {
	struct poop_app *app = window->app;
	struct poop_exchange *exchange = &app->exchange;
	assert_non_null(exchange->device);
	forget_drag(exchange);
	exchange->dragged = text;
	if (text != NULL) {
		exchange->drag = create_source(exchange);
		for (int i = 0; i < exchange->more_types; i++) {
			char type[32];
			(void)snprintf(type, sizeof(type), "application/x-%d", i);
			wl_data_source_offer(exchange->drag, type);
		}
		uint32_t allowed = exchange->allowed;
		if (allowed == 0)
			allowed = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
		if (!exchange->is_old)
			wl_data_source_set_actions(exchange->drag, allowed);
	}
	if (size > 0) {
		exchange->picture = wl_compositor_create_surface(app->compositor);
		assert_non_null(exchange->picture);
	}
	wl_data_device_start_drag(exchange->device, exchange->drag, window->surface,
		exchange->picture, serial);
	if (size > 0) {
		exchange->picture_buffer = poop_app_paint(app, size, size, color);
		wl_surface_attach(exchange->picture, exchange->picture_buffer, 0, 0);
		wl_surface_damage_buffer(exchange->picture, 0, 0, size, size);
		wl_surface_commit(exchange->picture);
	}
	poop_app_sync(app);
}

const char *poop_app_take(struct poop_app *app, struct poop_app *from) {
	struct poop_exchange *exchange = &app->exchange;
	assert_true(exchange->is_dropped);
	assert_non_null(exchange->incoming);
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	wl_data_offer_receive(exchange->incoming, TEXT, ends[1]);
	const char *text = poop_app_receive(app, from, ends);
	wl_data_offer_finish(exchange->incoming);
	drop_offer(&exchange->incoming);
	poop_app_sync(app);
	return text;
}
