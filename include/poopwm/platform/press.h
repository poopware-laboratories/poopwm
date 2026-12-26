#ifndef POOPWM_PLATFORM_PRESS_H
#define POOPWM_PLATFORM_PRESS_H

#include <stdbool.h>
#include <stdint.h>

struct wl_client;
struct wl_display;
struct wlr_seat_client;

// The last key or mouse button that the user pressed, and which app got it.
// With that, an app can prove that it does what the user wants.
struct poop_press;

// Nothing was pressed so far. NULL without memory.
struct poop_press *poop_press_create(struct wl_display *display);

// Call this at each press, before anybody learns about it.
void poop_press_begin(struct poop_press *press);

// This app got the one that has just begun. NULL if none did.
void poop_press_give(struct poop_press *press, struct wlr_seat_client *client);

// How many there were.
uint64_t poop_press_count(const struct poop_press *press);

// Whether the last one went to this app.
bool poop_press_was_in(
	const struct poop_press *press, const struct wl_client *client);

// Whether the last one went to this app, and the event with this serial came
// from it or later.
bool poop_press_reached(const struct poop_press *press,
	const struct wl_client *client, uint32_t serial);

// Call this before the display is destroyed. NULL is allowed.
void poop_press_destroy(struct poop_press *press);

#endif
