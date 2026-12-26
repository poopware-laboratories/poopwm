#include "poopwm/x11/manager.h"

#include "poopwm/core/pull.h"
#include "poopwm/core/x11_hints.h"
#include "poopwm/x11/atoms.h"
#include "poopwm/x11/clipboard.h"
#include "poopwm/x11/drags.h"
#include "poopwm/x11/drops.h"
#include "poopwm/x11/send.h"
#include "poopwm/x11/traits.h"

#include <wayland-util.h>

#include <poopwm-x11-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <xcb/composite.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xproto.h>

enum {
	MAX_STEPS = 32, // from a menu to its window
	ALL_BITS = 32, // the numbers in a property have that many
	WITHDRAWN = 0, // for WM_STATE
	NORMAL = 1,
};

// Marks an event that another app has made up.
#define SENT 0x80U

struct place {
	int x;
	int y;
	int width;
	int height;
};

struct poop_manager {
	xcb_connection_t *x11;
	struct poopwm_x11_server_v1 *server; // the same one for poopwm
	struct poop_clipboard *clipboard; // NULL if there is none
	struct poop_drops *drops; // the same
	struct poop_x11_drags *drags; // the same
	struct poop_atoms atoms;
	xcb_window_t root;
	xcb_window_t self; // a window that shows that we are here
	uint32_t client_mask; // the part of an id that says which app it is
	struct wl_list windows; // window.link
	struct window *focused; // has the keys, or NULL
	struct window *informed; // whose app has last been given them, or NULL
};

// Every window in the root window, whether it can be seen or not.
struct window {
	struct wl_list link;
	struct poop_manager *manager;
	xcb_window_t id;
	struct place place;
	struct poop_traits traits; // only while one of these two is there
	struct poopwm_x11_window_v1 *shown; // as poopwm knows it, or NULL
	struct poopwm_x11_popup_v1 *popup; // or as this, or NULL
	struct poop_drop_site *site; // for drops, or NULL
	bool is_stale; // the traits have changed
	bool has_place; // poopwm has answered, so it is mapped
	bool is_fullscreen;
	uint32_t serial[2]; // of the picture, high and low, or 0
	bool has_told_serial;
};

static xcb_atom_t atom(
	const struct poop_manager *manager, enum poop_atom name) {
	return manager->atoms.ids[name];
}

static struct window *find_window(
	const struct poop_manager *manager, xcb_window_t id) {
	struct window *window = NULL;
	wl_list_for_each(window, &manager->windows, link) {
		if (window->id == id)
			return window;
	}
	return NULL;
}

static bool is_same_app(const struct window *window, xcb_window_t other) {
	uint32_t mask = window->manager->client_mask;
	return (window->id & mask) == (other & mask);
}

// What we write on windows, for apps to read.

static void set_property(const struct poop_manager *manager, xcb_window_t id,
	enum poop_atom name, xcb_atom_t type, const uint32_t *values,
	size_t count) {
	xcb_change_property(manager->x11, XCB_PROP_MODE_REPLACE, id,
		atom(manager, name), type, ALL_BITS, (uint32_t)count, values);
}

static void write_active_window(const struct poop_manager *manager) {
	uint32_t id =
		manager->focused != NULL ? manager->focused->id : XCB_WINDOW_NONE;
	set_property(manager, manager->root, POOP_ATOM_NET_ACTIVE_WINDOW,
		XCB_ATOM_WINDOW, &id, 1);
}

static void write_state(const struct window *window) {
	const struct poop_manager *manager = window->manager;
	uint32_t states[3];
	size_t count = 0;
	if (manager->focused == window)
		states[count++] = atom(manager, POOP_ATOM_NET_WM_STATE_FOCUSED);
	if (window->is_fullscreen)
		states[count++] = atom(manager, POOP_ATOM_NET_WM_STATE_FULLSCREEN);
	if (window->traits.is_modal)
		states[count++] = atom(manager, POOP_ATOM_NET_WM_STATE_MODAL);
	set_property(manager, window->id, POOP_ATOM_NET_WM_STATE, XCB_ATOM_ATOM,
		states, count);
}

static void write_visibility(const struct window *window, uint32_t state) {
	const struct poop_manager *manager = window->manager;
	const uint32_t values[] = {state, XCB_WINDOW_NONE};
	set_property(manager, window->id, POOP_ATOM_WM_STATE,
		atom(manager, POOP_ATOM_WM_STATE), values, 2);
}

// Borders are not part of the window here.
static void write_frame(const struct poop_manager *manager, xcb_window_t id) {
	static const uint32_t nothing[4] = {0, 0, 0, 0};
	set_property(manager, id, POOP_ATOM_NET_FRAME_EXTENTS, XCB_ATOM_CARDINAL,
		nothing, 4);
}

static void write_list(const struct poop_manager *manager) {
	size_t count = 0;
	uint32_t *ids =
		calloc((size_t)wl_list_length(&manager->windows) + 1, sizeof(*ids));
	if (ids == NULL)
		return; // it only helps tools
	const struct window *window = NULL;
	wl_list_for_each_reverse(window, &manager->windows, link) {
		if (window->shown != NULL)
			ids[count++] = window->id;
	}
	set_property(manager, manager->root, POOP_ATOM_NET_CLIENT_LIST,
		XCB_ATOM_WINDOW, ids, count);
	free(ids);
}

// Tells poopwm which picture is that of the window, once.
static void tell_serial(struct window *window) {
	uint32_t high = window->serial[0];
	uint32_t low = window->serial[1];
	if (window->has_told_serial || (high == 0 && low == 0))
		return;
	if (window->shown != NULL)
		poopwm_x11_window_v1_set_serial(window->shown, high, low);
	else if (window->popup != NULL)
		poopwm_x11_popup_v1_set_serial(window->popup, high, low);
	else
		return;
	window->has_told_serial = true;
}

// Where poopwm wants the window.

// An app that has asked for a place wants to hear of it, even if nothing has
// changed.
static void repeat_place(const struct window *window) {
	const xcb_configure_notify_event_t event = {
		.response_type = XCB_CONFIGURE_NOTIFY,
		.event = window->id,
		.window = window->id,
		.x = (int16_t)window->place.x,
		.y = (int16_t)window->place.y,
		.width = (uint16_t)window->place.width,
		.height = (uint16_t)window->place.height,
	};
	poop_x11_send(window->manager->x11, window->id,
		XCB_EVENT_MASK_STRUCTURE_NOTIFY, &event, sizeof(event));
}

static void put(struct window *window, struct place place) {
	const uint32_t values[] = {(uint32_t)place.x, (uint32_t)place.y,
		(uint32_t)place.width, (uint32_t)place.height, 0};
	const uint32_t mask = (uint32_t)XCB_CONFIG_WINDOW_X |
		(uint32_t)XCB_CONFIG_WINDOW_Y | (uint32_t)XCB_CONFIG_WINDOW_WIDTH |
		(uint32_t)XCB_CONFIG_WINDOW_HEIGHT |
		(uint32_t)XCB_CONFIG_WINDOW_BORDER_WIDTH;
	xcb_configure_window(
		window->manager->x11, window->id, (uint16_t)mask, values);
	window->place = place;
}

static void handle_place(void *data, struct poopwm_x11_window_v1 *shown,
	int32_t x, int32_t y, int32_t width, int32_t height,
	uint32_t is_fullscreen) {
	(void)shown;
	struct window *window = data;
	const struct place *now = &window->place;
	bool has_changed = now->x != x || now->y != y || now->width != width ||
		now->height != height;
	if (has_changed || !window->has_place)
		put(window, (struct place){x, y, width, height});
	else
		repeat_place(window);
	window->is_fullscreen = is_fullscreen != 0;
	write_state(window);
	if (window->has_place)
		return;
	window->has_place = true;
	write_visibility(window, NORMAL);
	xcb_map_window(window->manager->x11, window->id);
}

static void send_message(const struct window *window, enum poop_atom message) {
	const struct poop_manager *manager = window->manager;
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = ALL_BITS,
		.window = window->id,
		.type = atom(manager, POOP_ATOM_WM_PROTOCOLS),
		.data = {.data32 = {atom(manager, message), XCB_CURRENT_TIME}},
	};
	poop_x11_send(manager->x11, window->id, XCB_EVENT_MASK_NO_EVENT, &event,
		sizeof(event));
}

static void close_window(const struct window *window) {
	if (window->traits.can_close)
		send_message(window, POOP_ATOM_WM_DELETE_WINDOW);
	else
		xcb_kill_client(window->manager->x11, window->id);
}

static void handle_close(void *data, struct poopwm_x11_window_v1 *shown) {
	(void)shown;
	close_window(data);
}

static const struct poopwm_x11_window_v1_listener window_listener = {
	.place = handle_place, .close = handle_close};

// The keys.

static void set_input(const struct poop_manager *manager, xcb_window_t id) {
	xcb_set_input_focus(
		manager->x11, XCB_INPUT_FOCUS_NONE, id, XCB_CURRENT_TIME);
}

static void lift(const struct window *window) {
	const uint32_t above = XCB_STACK_MODE_ABOVE;
	xcb_configure_window(
		window->manager->x11, window->id, XCB_CONFIG_WINDOW_STACK_MODE, &above);
}

// Whoever has them loses them, unless the window belongs to the same app. That
// app may think that it has them already.
static void give_keys(struct window *window) {
	const struct poop_manager *manager = window->manager;
	enum poop_x11_focus way = window->traits.focus;
	if (way == POOP_X11_FOCUS_GIVEN || way == POOP_X11_FOCUS_TOLD)
		set_input(manager, window->id);
	else if (way == POOP_X11_FOCUS_NEVER || manager->informed == NULL ||
		!is_same_app(window, manager->informed->id))
		set_input(manager, XCB_WINDOW_NONE);
	if (way == POOP_X11_FOCUS_TOLD || way == POOP_X11_FOCUS_TAKEN)
		send_message(window, POOP_ATOM_WM_TAKE_FOCUS);
}

static void lift_with_menus(struct window *focused) {
	lift(focused);
	const struct window *window = NULL;
	wl_list_for_each_reverse(window, &focused->manager->windows, link) {
		if (window->popup != NULL)
			lift(window);
	}
}

static void handle_focus(void *data, struct poopwm_x11_server_v1 *server,
	struct poopwm_x11_window_v1 *shown) {
	(void)server;
	struct poop_manager *manager = data;
	if (manager == NULL)
		return; // Xwayland is about to end
	struct window *before = manager->focused;
	manager->focused =
		shown != NULL ? poopwm_x11_window_v1_get_user_data(shown) : NULL;
	if (before != NULL && before != manager->focused)
		write_state(before);
	write_active_window(manager);
	if (manager->focused == NULL) {
		set_input(manager, XCB_WINDOW_NONE);
		manager->informed = NULL;
		return;
	}
	write_state(manager->focused);
	lift_with_menus(manager->focused);
	give_keys(manager->focused);
	manager->informed = manager->focused;
}

static void handle_held(
	void *data, struct poopwm_x11_server_v1 *server, uint32_t below) {
	(void)server;
	const struct poop_manager *manager = data;
	if (manager != NULL)
		poop_x11_drags_look(manager->drags, below);
}

static const struct poopwm_x11_server_v1_listener server_listener = {
	.focus = handle_focus,
	.held = handle_held,
};

// An app can give the keys to any window. We only allow it within the app that
// has them.
static void handle_focus_in(
	const struct poop_manager *manager, const xcb_focus_in_event_t *event) {
	if (manager->focused != NULL &&
		!is_same_app(manager->focused, event->event))
		give_keys(manager->focused);
}

// What poopwm gets to know.

// The window that an app names as the owner, or the next one that is no menu.
static struct window *find_owner(const struct window *window) {
	xcb_window_t id = window->traits.owner;
	for (int step = 0; step < MAX_STEPS; step++) {
		struct window *owner = find_window(window->manager, id);
		if (owner == NULL || owner->shown != NULL)
			return owner;
		id = owner->traits.owner;
	}
	return NULL;
}

// Nobody can own itself, but an app may say so.
static bool is_above(const struct window *window, const struct window *other) {
	for (int step = 0; other != NULL && step < MAX_STEPS; step++) {
		if (other == window)
			return true;
		other = find_owner(other);
	}
	return other != NULL;
}

static void tell_owner(const struct window *window) {
	const struct window *owner = find_owner(window);
	if (owner != NULL && is_above(window, owner))
		owner = NULL;
	poopwm_x11_window_v1_set_owner(window->shown,
		owner != NULL ? owner->shown : NULL, window->traits.is_modal ? 1 : 0);
}

static void tell_traits(const struct window *window) {
	const struct poop_limits *limits = &window->traits.limits;
	poopwm_x11_window_v1_set_limits(window->shown, limits->min_width,
		limits->min_height, limits->max_width, limits->max_height);
	poopwm_x11_window_v1_set_floating(
		window->shown, window->traits.floats ? 1 : 0);
	tell_owner(window);
}

static void show_window(struct window *window) {
	const struct poop_traits *traits = &window->traits;
	window->shown = poopwm_x11_server_v1_create_window(window->manager->server);
	if (window->shown == NULL)
		return;
	poopwm_x11_window_v1_add_listener(window->shown, &window_listener, window);
	poopwm_x11_window_v1_set_process(window->shown, traits->process);
	window->site = poop_drops_add(window->manager->drops, window->id);
	if (window->site != NULL)
		poopwm_x11_window_v1_set_drop_surface(
			window->shown, poop_drop_site_surface(window->site));
	tell_traits(window);
	poopwm_x11_window_v1_set_fullscreen(
		window->shown, traits->is_fullscreen ? 1 : 0);
	write_frame(window->manager, window->id);
	poopwm_x11_window_v1_open(window->shown, traits->width, traits->height);
	write_list(window->manager);
}

static void show_popup(struct window *window) {
	const struct poop_manager *manager = window->manager;
	window->popup = poopwm_x11_server_v1_create_popup(manager->server);
	if (window->popup == NULL)
		return;
	// Few menus say where they belong.
	const struct window *owner = find_owner(window);
	if (owner == NULL && manager->focused != NULL &&
		is_same_app(manager->focused, window->id))
		owner = manager->focused;
	poopwm_x11_popup_v1_set_owner(
		window->popup, owner != NULL ? owner->shown : NULL);
	poopwm_x11_popup_v1_place(window->popup, window->place.x, window->place.y);
	window->site = poop_drops_add(manager->drops, window->id);
	if (window->site != NULL)
		poopwm_x11_popup_v1_set_drop_surface(
			window->popup, poop_drop_site_surface(window->site));
}

static void hide(struct window *window) {
	struct poop_manager *manager = window->manager;
	if (window->popup != NULL)
		poopwm_x11_popup_v1_destroy(window->popup);
	if (window->shown != NULL)
		poopwm_x11_window_v1_destroy(window->shown);
	poop_drops_remove(window->site);
	window->site = NULL;
	bool was_shown = window->shown != NULL;
	window->popup = NULL;
	window->shown = NULL;
	window->has_place = false;
	window->is_fullscreen = false;
	window->is_stale = false;
	window->serial[0] = 0;
	window->serial[1] = 0;
	window->has_told_serial = false;
	if (manager->informed == window)
		manager->informed = NULL;
	if (manager->focused == window) {
		manager->focused = NULL;
		write_active_window(manager);
	}
	if (was_shown)
		write_list(manager);
}

static void read_again(struct window *window) {
	window->is_stale = false;
	struct poop_traits traits;
	if (!poop_traits_read(
			window->manager->x11, &window->manager->atoms, window->id, &traits))
		return; // it is about to disappear
	window->traits = traits;
	if (window->shown != NULL)
		tell_traits(window);
}

// Windows that appear and disappear.

static struct window *add_window(
	struct poop_manager *manager, xcb_window_t id, struct place place) {
	struct window *window = find_window(manager, id);
	if (window != NULL || id == manager->self)
		return window;
	window = calloc(1, sizeof(*window));
	if (window == NULL)
		return NULL;
	window->manager = manager;
	window->id = id;
	window->place = place;
	wl_list_insert(&manager->windows, &window->link);
	const uint32_t events = (uint32_t)XCB_EVENT_MASK_PROPERTY_CHANGE |
		(uint32_t)XCB_EVENT_MASK_FOCUS_CHANGE;
	xcb_change_window_attributes(manager->x11, id, XCB_CW_EVENT_MASK, &events);
	return window;
}

static void remove_window(struct window *window) {
	hide(window);
	wl_list_remove(&window->link);
	free(window);
}

static void handle_reparent(
	struct poop_manager *manager, const xcb_reparent_notify_event_t *event) {
	const struct place place = {.x = event->x, .y = event->y};
	if (event->parent == manager->root)
		(void)add_window(manager, event->window, place);
	else if (find_window(manager, event->window) != NULL)
		remove_window(find_window(manager, event->window));
}

static void handle_map_request(
	struct poop_manager *manager, const xcb_map_request_event_t *event) {
	struct window *window = find_window(manager, event->window);
	if (window == NULL || window->shown != NULL)
		return;
	if (!poop_traits_read(
			manager->x11, &manager->atoms, window->id, &window->traits))
		return;
	if (window->traits.is_visible)
		show_window(window);
	else
		xcb_map_window(manager->x11, window->id);
}

static void handle_map(
	struct poop_manager *manager, const xcb_map_notify_event_t *event) {
	struct window *window = find_window(manager, event->window);
	if (window == NULL || event->override_redirect == 0 ||
		window->popup != NULL ||
		!poop_traits_read(
			manager->x11, &manager->atoms, window->id, &window->traits) ||
		!window->traits.is_visible)
		return;
	show_popup(window);
	tell_serial(window);
}

// Some apps only send this event, to say that a window that can't be seen now
// shall not come back.
static void handle_unmap(
	struct poop_manager *manager, const xcb_unmap_notify_event_t *event) {
	struct window *window = find_window(manager, event->window);
	if (window == NULL)
		return;
	if (window->shown != NULL)
		write_visibility(window, WITHDRAWN);
	hide(window);
}

static void handle_configure(
	struct poop_manager *manager, const xcb_configure_notify_event_t *event) {
	struct window *window = find_window(manager, event->window);
	if (window == NULL || window->shown != NULL)
		return; // nobody else can move those
	window->place =
		(struct place){event->x, event->y, event->width, event->height};
	if (window->popup != NULL)
		poopwm_x11_popup_v1_place(window->popup, event->x, event->y);
}

static bool wants(const xcb_configure_request_event_t *event, uint32_t what) {
	return ((uint32_t)event->value_mask & what) != 0;
}

// Windows that can't be seen may do what they want.
static void grant(
	struct poop_manager *manager, const xcb_configure_request_event_t *event) {
	const struct {
		uint16_t bit;
		uint32_t value;
	} all[] = {
		{XCB_CONFIG_WINDOW_X, (uint32_t)event->x},
		{XCB_CONFIG_WINDOW_Y, (uint32_t)event->y},
		{XCB_CONFIG_WINDOW_WIDTH, event->width},
		{XCB_CONFIG_WINDOW_HEIGHT, event->height},
		{XCB_CONFIG_WINDOW_BORDER_WIDTH, event->border_width},
	};
	enum { COUNT = sizeof(all) / sizeof(all[0]) };
	uint32_t values[COUNT];
	uint16_t mask = 0;
	size_t count = 0;
	for (size_t i = 0; i < COUNT; i++) {
		if (!wants(event, all[i].bit))
			continue;
		mask |= all[i].bit;
		values[count++] = all[i].value;
	}
	xcb_configure_window(manager->x11, event->window, mask, values);
}

static void handle_configure_request(
	struct poop_manager *manager, const xcb_configure_request_event_t *event) {
	const struct window *window = find_window(manager, event->window);
	if (window == NULL || window->shown == NULL) {
		grant(manager, event);
		return;
	}
	int width = window->place.width;
	int height = window->place.height;
	if (wants(event, XCB_CONFIG_WINDOW_WIDTH))
		width = event->width;
	if (wants(event, XCB_CONFIG_WINDOW_HEIGHT))
		height = event->height;
	if (width > 0 && height > 0)
		poopwm_x11_window_v1_resize(window->shown, width, height);
}

// What apps ask for with messages.

static bool names(const uint32_t data[static 5], xcb_atom_t state) {
	return data[1] == state || data[2] == state;
}

static void change_state(struct window *window, const uint32_t data[static 5]) {
	const struct poop_manager *manager = window->manager;
	struct poop_traits *traits = &window->traits;
	if (names(data, atom(manager, POOP_ATOM_NET_WM_STATE_FULLSCREEN))) {
		traits->is_fullscreen =
			poop_x11_state_after(data[0], window->is_fullscreen);
		poopwm_x11_window_v1_set_fullscreen(
			window->shown, traits->is_fullscreen ? 1 : 0);
	}
	if (names(data, atom(manager, POOP_ATOM_NET_WM_STATE_MODAL))) {
		traits->is_modal = poop_x11_state_after(data[0], traits->is_modal);
		tell_owner(window);
		write_state(window);
	}
}

static void take(const struct window *window, uint32_t direction) {
	unsigned sides = 0;
	if (poop_x11_sides(direction, &sides))
		poopwm_x11_window_v1_take(window->shown, sides);
}

static void handle_message(
	struct poop_manager *manager, const xcb_client_message_event_t *event) {
	const uint32_t *data = event->data.data32;
	if (event->type == atom(manager, POOP_ATOM_NET_REQUEST_FRAME_EXTENTS))
		write_frame(manager, event->window);
	struct window *window = find_window(manager, event->window);
	if (window == NULL || event->format != ALL_BITS)
		return;
	if (event->type == atom(manager, POOP_ATOM_WL_SURFACE_SERIAL)) {
		window->serial[0] = data[1];
		window->serial[1] = data[0];
		tell_serial(window);
	}
	if (window->shown == NULL)
		return;
	if (event->type == atom(manager, POOP_ATOM_NET_WM_STATE))
		change_state(window, data);
	else if (event->type == atom(manager, POOP_ATOM_NET_WM_MOVERESIZE))
		take(window, data[2]);
	else if (event->type == atom(manager, POOP_ATOM_NET_ACTIVE_WINDOW))
		poopwm_x11_window_v1_ask_for_focus(window->shown);
	else if (event->type == atom(manager, POOP_ATOM_NET_CLOSE_WINDOW))
		close_window(window);
}

static void handle_property(
	struct poop_manager *manager, const xcb_property_notify_event_t *event) {
	struct window *window = find_window(manager, event->window);
	if (window != NULL && window->shown != NULL &&
		poop_traits_depend_on(&manager->atoms, event->atom))
		window->is_stale = true;
}

// An app can paste into any window of its own, also into a part of one. Then we
// have to hear when it wants the rest, and when it is gone.
static void watch_part(const struct poop_manager *manager,
	const xcb_selection_request_event_t *event) {
	if (find_window(manager, event->requestor) != NULL)
		return; // we watch it already
	const uint32_t events = (uint32_t)XCB_EVENT_MASK_PROPERTY_CHANGE |
		(uint32_t)XCB_EVENT_MASK_STRUCTURE_NOTIFY;
	xcb_change_window_attributes(
		manager->x11, event->requestor, XCB_CW_EVENT_MASK, &events);
}

static void handle_event(
	struct poop_manager *manager, const xcb_generic_event_t *event) {
	const void *any = event;
	switch ((unsigned)event->response_type & ~SENT) {
	case XCB_CREATE_NOTIFY: {
		const xcb_create_notify_event_t *create = any;
		const struct place place = {
			create->x, create->y, create->width, create->height};
		(void)add_window(manager, create->window, place);
		break;
	}
	case XCB_DESTROY_NOTIFY: {
		const xcb_destroy_notify_event_t *destroy = any;
		struct window *window = find_window(manager, destroy->window);
		if (window != NULL)
			remove_window(window);
		break;
	}
	case XCB_REPARENT_NOTIFY:
		handle_reparent(manager, any);
		break;
	case XCB_MAP_REQUEST:
		handle_map_request(manager, any);
		break;
	case XCB_MAP_NOTIFY:
		handle_map(manager, any);
		break;
	case XCB_UNMAP_NOTIFY:
		handle_unmap(manager, any);
		break;
	case XCB_CONFIGURE_REQUEST:
		handle_configure_request(manager, any);
		break;
	case XCB_CONFIGURE_NOTIFY:
		handle_configure(manager, any);
		break;
	case XCB_CLIENT_MESSAGE:
		handle_message(manager, any);
		break;
	case XCB_PROPERTY_NOTIFY:
		handle_property(manager, any);
		break;
	case XCB_FOCUS_IN:
		handle_focus_in(manager, any);
		break;
	case XCB_SELECTION_REQUEST:
		watch_part(manager, any);
		break;
	default: // such as an error, because a window is gone already
		break;
	}
	if (manager->clipboard != NULL)
		poop_clipboard_handle(manager->clipboard, event);
	poop_drops_handle(manager->drops, event);
	poop_x11_drags_handle(manager->drags, event);
}

// How we become the window manager.

// Without this, Xwayland would count us as an app, and never end.
static void do_not_count(const struct poop_manager *manager) {
	free(xcb_xfixes_query_version_reply(
		manager->x11, xcb_xfixes_query_version(manager->x11, 6, 0), NULL));
	xcb_xfixes_set_client_disconnect_mode(
		manager->x11, XCB_XFIXES_CLIENT_DISCONNECT_FLAGS_TERMINATE);
}

static void take_windows(const struct poop_manager *manager) {
	const uint32_t events = (uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
		(uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT;
	xcb_change_window_attributes(
		manager->x11, manager->root, XCB_CW_EVENT_MASK, &events);
	xcb_composite_redirect_subwindows(
		manager->x11, manager->root, XCB_COMPOSITE_REDIRECT_MANUAL);
}

static void write_abilities(const struct poop_manager *manager) {
	static const enum poop_atom abilities[] = {
		POOP_ATOM_NET_ACTIVE_WINDOW,
		POOP_ATOM_NET_CLIENT_LIST,
		POOP_ATOM_NET_CLOSE_WINDOW,
		POOP_ATOM_NET_FRAME_EXTENTS,
		POOP_ATOM_NET_REQUEST_FRAME_EXTENTS,
		POOP_ATOM_NET_SUPPORTING_WM_CHECK,
		POOP_ATOM_NET_WM_MOVERESIZE,
		POOP_ATOM_NET_WM_STATE,
		POOP_ATOM_NET_WM_STATE_FOCUSED,
		POOP_ATOM_NET_WM_STATE_FULLSCREEN,
		POOP_ATOM_NET_WM_STATE_MODAL,
		POOP_ATOM_NET_WM_WINDOW_TYPE,
	};
	enum { COUNT = sizeof(abilities) / sizeof(abilities[0]) };
	uint32_t ids[COUNT];
	for (size_t i = 0; i < COUNT; i++)
		ids[i] = atom(manager, abilities[i]);
	set_property(manager, manager->root, POOP_ATOM_NET_SUPPORTED, XCB_ATOM_ATOM,
		ids, COUNT);
}

static void introduce(struct poop_manager *manager) {
	static const char name[] = "PoopWM";
	manager->self = xcb_generate_id(manager->x11);
	xcb_create_window(manager->x11, XCB_COPY_FROM_PARENT, manager->self,
		manager->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, 0, NULL);
	xcb_change_property(manager->x11, XCB_PROP_MODE_REPLACE, manager->self,
		atom(manager, POOP_ATOM_NET_WM_NAME),
		atom(manager, POOP_ATOM_UTF8_STRING), 8, sizeof(name) - 1, name);
	const xcb_window_t places[] = {manager->root, manager->self};
	for (size_t i = 0; i < 2; i++)
		set_property(manager, places[i], POOP_ATOM_NET_SUPPORTING_WM_CHECK,
			XCB_ATOM_WINDOW, &manager->self, 1);
	write_abilities(manager);
	write_active_window(manager);
	write_list(manager);
	set_input(manager, XCB_WINDOW_NONE); // it would follow the mouse
	xcb_set_selection_owner(manager->x11, manager->self,
		atom(manager, POOP_ATOM_NET_WM_CM_S0), XCB_CURRENT_TIME);
	// Comes last: Xwayland lets apps in as soon as somebody has this one.
	xcb_set_selection_owner(manager->x11, manager->self,
		atom(manager, POOP_ATOM_WM_S0), XCB_CURRENT_TIME);
}

struct poop_manager *poop_manager_create(int fd,
	struct poopwm_x11_server_v1 *server, const struct poop_access *access) {
	xcb_connection_t *x11 = xcb_connect_to_fd(fd, NULL);
	struct poop_manager *manager = calloc(1, sizeof(*manager));
	if (manager == NULL || xcb_connection_has_error(x11) != 0) {
		xcb_disconnect(x11);
		free(manager);
		return NULL;
	}
	const xcb_setup_t *setup = xcb_get_setup(x11);
	manager->x11 = x11;
	manager->server = server;
	manager->root = xcb_setup_roots_iterator(setup).data->root;
	manager->client_mask = ~setup->resource_id_mask;
	wl_list_init(&manager->windows);
	if (!poop_atoms_learn(x11, &manager->atoms)) {
		poop_manager_destroy(manager);
		return NULL;
	}
	poopwm_x11_server_v1_add_listener(server, &server_listener, manager);
	do_not_count(manager);
	take_windows(manager);
	manager->clipboard = poop_clipboard_create(x11, &manager->atoms, access);
	manager->drops = poop_drops_create(x11, &manager->atoms, access);
	manager->drags = poop_x11_drags_create(
		x11, &manager->atoms, access, server, manager->drops);
	introduce(manager);
	(void)xcb_flush(x11);
	return manager;
}

void poop_manager_destroy(struct poop_manager *manager) {
	if (manager == NULL)
		return;
	struct window *window = NULL;
	struct window *next = NULL;
	wl_list_for_each_safe(window, next, &manager->windows, link)
		remove_window(window);
	poop_clipboard_destroy(manager->clipboard);
	poop_x11_drags_destroy(manager->drags);
	poop_drops_destroy(manager->drops);
	poopwm_x11_server_v1_set_user_data(manager->server, NULL);
	xcb_disconnect(manager->x11);
	free(manager);
}

int poop_manager_fd(const struct poop_manager *manager) {
	return xcb_get_file_descriptor(manager->x11);
}

// Apps often change many properties at once.
static bool read_stale(struct poop_manager *manager) {
	bool has_read = false;
	struct window *window = NULL;
	wl_list_for_each(window, &manager->windows, link) {
		if (!window->is_stale)
			continue;
		read_again(window);
		has_read = true;
	}
	return has_read;
}

// Whether there were any.
static bool handle_events(struct poop_manager *manager) {
	bool has_any = false;
	for (;;) {
		xcb_generic_event_t *event = xcb_poll_for_event(manager->x11);
		if (event == NULL)
			return has_any;
		handle_event(manager, event);
		free(event);
		has_any = true;
	}
}

// Whenever xcb waits for an answer or writes, it also takes events from the
// socket. The loop would never hear of those, so none may be left at the end.
bool poop_manager_work(struct poop_manager *manager) {
	do {
		do
			(void)handle_events(manager);
		while (read_stale(manager));
		if (xcb_flush(manager->x11) <= 0)
			return false;
	} while (handle_events(manager));
	return xcb_connection_has_error(manager->x11) == 0;
}
