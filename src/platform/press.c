#include "poopwm/platform/press.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_seat.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

struct poop_press {
	struct wl_display *display;
	uint64_t count;
	uint32_t start; // a serial from before anybody learned about it
	struct wlr_seat_client *client; // or NULL
	struct wl_listener client_destroy;
};

struct poop_press *poop_press_create(struct wl_display *display) {
	struct poop_press *press = calloc(1, sizeof(*press));
	if (press != NULL)
		press->display = display;
	return press;
}

static void forget_client(struct poop_press *press) {
	if (press->client == NULL)
		return;
	wl_list_remove(&press->client_destroy.link);
	press->client = NULL;
}

static void handle_client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_press *press = wl_container_of(listener, press, client_destroy);
	forget_client(press);
}

void poop_press_begin(struct poop_press *press) {
	forget_client(press);
	press->count++;
	press->start = wl_display_next_serial(press->display);
}

void poop_press_give(struct poop_press *press, struct wlr_seat_client *client) {
	if (client == NULL)
		return;
	press->client = client;
	press->client_destroy.notify = handle_client_destroy;
	wl_signal_add(&client->events.destroy, &press->client_destroy);
}

uint64_t poop_press_count(const struct poop_press *press) {
	return press->count;
}

bool poop_press_was_in(
	const struct poop_press *press, const struct wl_client *client) {
	(void)press;
	(void)client;
	return false;
}

bool poop_press_reached(const struct poop_press *press,
	const struct wl_client *client, uint32_t serial) {
	// Serials start again at 0 some day, so there is no simple order.
	return press->client != NULL && press->client->client == client &&
		serial - press->start < UINT32_MAX / 2 &&
		wlr_seat_client_validate_event_serial(press->client, serial);
}

void poop_press_destroy(struct poop_press *press) {
	if (press == NULL)
		return;
	forget_client(press);
	free(press);
}
