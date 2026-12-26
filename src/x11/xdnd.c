#include "poopwm/x11/xdnd.h"

#include "poopwm/x11/atoms.h"
#include "poopwm/x11/send.h"

#include <wayland-client-protocol.h>

#include <stdint.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum { OLDEST_VERSION = 3 }; // that anybody uses

uint32_t poop_xdnd_agree(uint32_t version) {
	if (version < OLDEST_VERSION)
		return 0;
	return version < POOP_XDND_VERSION ? version : POOP_XDND_VERSION;
}

void poop_xdnd_tell(xcb_connection_t *x11, const struct poop_atoms *atoms,
	xcb_window_t from, xcb_window_t to, enum poop_atom message,
	const uint32_t rest[static 4]) {
	const xcb_client_message_event_t event = {
		.response_type = XCB_CLIENT_MESSAGE,
		.format = 32,
		.window = to,
		.type = atoms->ids[message],
		.data = {.data32 = {from, rest[0], rest[1], rest[2], rest[3]}},
	};
	poop_x11_send(x11, to, XCB_EVENT_MASK_NO_EVENT, &event, sizeof(event));
}

xcb_atom_t poop_xdnd_name_action(
	const struct poop_atoms *atoms, uint32_t action) {
	if (action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE)
		return atoms->ids[POOP_ATOM_XDND_ACTION_MOVE];
	if (action == WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)
		return atoms->ids[POOP_ATOM_XDND_ACTION_ASK];
	return atoms->ids[POOP_ATOM_XDND_ACTION_COPY];
}

uint32_t poop_xdnd_read_action(
	const struct poop_atoms *atoms, xcb_atom_t name) {
	if (name == atoms->ids[POOP_ATOM_XDND_ACTION_MOVE])
		return WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE;
	if (name == atoms->ids[POOP_ATOM_XDND_ACTION_ASK])
		return WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK;
	return WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
}
