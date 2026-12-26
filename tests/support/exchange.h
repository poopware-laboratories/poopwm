// Copy, paste, and drag and drop for the apps in tests.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_EXCHANGE_H
#define POOP_EXCHANGE_H

#include <stdbool.h>
#include <stdint.h>

struct poop_app;
struct poop_app_window;
struct wl_buffer;
struct wl_data_device;
struct wl_data_device_manager;
struct wl_data_offer;
struct wl_data_source;
struct wl_registry;
struct wl_surface;
struct zwp_primary_selection_device_manager_v1;
struct zwp_primary_selection_device_v1;
struct zwp_primary_selection_offer_v1;
struct zwp_primary_selection_source_v1;

// What an app offers to others, and what it knows about their offers.
struct poop_exchange {
	struct poop_app *app;
	struct wl_data_device_manager *manager;
	struct wl_data_device *device;
	struct zwp_primary_selection_device_manager_v1 *primary_manager;
	struct zwp_primary_selection_device_v1 *primary_device;

	// Its own. All are NULL if it offers nothing.
	const char *copied;
	const char *selected;
	const char *dragged;
	struct wl_data_source *copy;
	struct zwp_primary_selection_source_v1 *selection;
	struct wl_data_source *drag;
	uint32_t allowed; // what others may do with that. 0 is a copy
	bool is_old; // it doesn't know that it can say so
	int more_types; // so many useless ones come behind the text
	bool is_wanted; // by whoever is below the cursor
	uint32_t action; // what that one would do
	bool is_performed; // the user has let go
	int finishes; // how often somebody has got it
	struct wl_surface *picture;
	struct wl_buffer *picture_buffer;
	int refusals; // how often the compositor took no interest any more

	// Those of others, or NULL.
	struct wl_data_offer *newest; // it does not know yet what for
	char newest_types[256];
	struct wl_data_offer *clipboard;
	struct zwp_primary_selection_offer_v1 *newest_primary;
	struct zwp_primary_selection_offer_v1 *primary;
	bool refuses; // whatever is dragged over it
	uint32_t wish; // what it wants to do with that. 0 is a copy
	struct wl_data_offer *incoming; // what is dragged over it
	char types[256]; // of that, such as "text/plain image/png "
	struct wl_surface *below; // the window that this is over
	int motions; // how often it has moved there
	int x;
	int y;
	bool is_dropped;
};

// Connects it to a protocol, if it is one of these.
void poop_exchange_bind(struct poop_exchange *exchange,
	struct wl_registry *registry, uint32_t name, const char *interface);

void poop_exchange_finish(struct poop_exchange *exchange);

// Offers a text to whoever pastes, because of the click or key with serial.
void poop_app_copy(struct poop_app *app, const char *text, uint32_t serial);

// The same for the middle button.
void poop_app_select(struct poop_app *app, const char *text, uint32_t serial);

// What a pasted text is, until the next call. "" if there is nothing. from is
// the app that offers it, or NULL if nobody does.
const char *poop_app_paste(struct poop_app *app, struct poop_app *from);
const char *poop_app_paste_selected(
	struct poop_app *app, struct poop_app *from);

// For other ways to paste, after app has asked for the text through the second
// end of a pipe. Closes both ends.
const char *poop_app_receive(
	struct poop_app *app, struct poop_app *from, const int ends[2]);

// Starts to drag a text out of a window, because of the click with serial. NULL
// is something that only the app itself understands. The picture is a square of
// this size and color, or nothing if size is 0.
void poop_app_drag(struct poop_app_window *window, const char *text,
	uint32_t serial, int size, uint32_t color);

// Takes what was dropped on it.
const char *poop_app_take(struct poop_app *app, struct poop_app *from);

#endif
