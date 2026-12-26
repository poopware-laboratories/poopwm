#include "poopwm/x11/manager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/composite.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xproto.h>

enum atom {
	NET_SUPPORTING_WM_CHECK,
	NET_WM_CM_S0,
	NET_WM_NAME,
	UTF8_STRING,
	WM_S0,
	ATOM_COUNT,
};

static const char *const atom_names[ATOM_COUNT] = {
	[NET_SUPPORTING_WM_CHECK] = "_NET_SUPPORTING_WM_CHECK",
	[NET_WM_CM_S0] = "_NET_WM_CM_S0",
	[NET_WM_NAME] = "_NET_WM_NAME",
	[UTF8_STRING] = "UTF8_STRING",
	[WM_S0] = "WM_S0",
};

struct poop_manager {
	xcb_connection_t *x11;
	xcb_window_t root;
	xcb_window_t self; // a window that shows that we are here
	xcb_atom_t atoms[ATOM_COUNT];
};

static bool learn_atoms(struct poop_manager *manager) {
	xcb_intern_atom_cookie_t cookies[ATOM_COUNT];
	for (size_t i = 0; i < ATOM_COUNT; i++)
		cookies[i] = xcb_intern_atom(
			manager->x11, 0, (uint16_t)strlen(atom_names[i]), atom_names[i]);
	bool is_complete = true;
	for (size_t i = 0; i < ATOM_COUNT; i++) {
		xcb_intern_atom_reply_t *reply =
			xcb_intern_atom_reply(manager->x11, cookies[i], NULL);
		is_complete = is_complete && reply != NULL;
		if (reply != NULL)
			manager->atoms[i] = reply->atom;
		free(reply);
	}
	return is_complete;
}

// Without this, Xwayland would count us as an app, and never end.
static void do_not_count(struct poop_manager *manager) {
	free(xcb_xfixes_query_version_reply(
		manager->x11, xcb_xfixes_query_version(manager->x11, 6, 0), NULL));
	xcb_xfixes_set_client_disconnect_mode(
		manager->x11, XCB_XFIXES_CLIENT_DISCONNECT_FLAGS_TERMINATE);
}

static void take_windows(struct poop_manager *manager) {
	const uint32_t events = (uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
		(uint32_t)XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT;
	xcb_change_window_attributes(
		manager->x11, manager->root, XCB_CW_EVENT_MASK, &events);
	xcb_composite_redirect_subwindows(
		manager->x11, manager->root, XCB_COMPOSITE_REDIRECT_MANUAL);
}

static void introduce(struct poop_manager *manager) {
	static const char name[] = "PoopWM";
	manager->self = xcb_generate_id(manager->x11);
	xcb_create_window(manager->x11, XCB_COPY_FROM_PARENT, manager->self,
		manager->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, 0, NULL);
	const xcb_atom_t *atoms = manager->atoms;
	xcb_change_property(manager->x11, XCB_PROP_MODE_REPLACE, manager->self,
		atoms[NET_WM_NAME], atoms[UTF8_STRING], 8, sizeof(name) - 1, name);
	const xcb_window_t places[] = {manager->root, manager->self};
	for (size_t i = 0; i < 2; i++)
		xcb_change_property(manager->x11, XCB_PROP_MODE_REPLACE, places[i],
			atoms[NET_SUPPORTING_WM_CHECK], XCB_ATOM_WINDOW, 32, 1,
			&manager->self);
	xcb_set_selection_owner(
		manager->x11, manager->self, atoms[NET_WM_CM_S0], XCB_CURRENT_TIME);
	// Comes last: Xwayland lets apps in as soon as somebody has this one.
	xcb_set_selection_owner(
		manager->x11, manager->self, atoms[WM_S0], XCB_CURRENT_TIME);
}

struct poop_manager *poop_manager_create(int fd) {
	xcb_connection_t *x11 = xcb_connect_to_fd(fd, NULL);
	struct poop_manager *manager = calloc(1, sizeof(*manager));
	if (manager == NULL || xcb_connection_has_error(x11) != 0) {
		xcb_disconnect(x11);
		free(manager);
		return NULL;
	}
	manager->x11 = x11;
	manager->root = xcb_setup_roots_iterator(xcb_get_setup(x11)).data->root;
	if (!learn_atoms(manager)) {
		poop_manager_destroy(manager);
		return NULL;
	}
	do_not_count(manager);
	take_windows(manager);
	introduce(manager);
	(void)xcb_flush(x11);
	return manager;
}

void poop_manager_destroy(struct poop_manager *manager) {
	if (manager == NULL)
		return;
	xcb_disconnect(manager->x11);
	free(manager);
}

int poop_manager_fd(const struct poop_manager *manager) {
	return xcb_get_file_descriptor(manager->x11);
}

bool poop_manager_work(struct poop_manager *manager) {
	for (;;) {
		xcb_generic_event_t *event = xcb_poll_for_event(manager->x11);
		if (event == NULL)
			break;
		free(event);
	}
	return xcb_flush(manager->x11) > 0 &&
		xcb_connection_has_error(manager->x11) == 0;
}
