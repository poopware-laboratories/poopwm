#include "poopwm/x11/atoms.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

static const char *const names[POOP_ATOM_COUNT] = {
	[POOP_ATOM_CLIPBOARD] = "CLIPBOARD",
	[POOP_ATOM_INCR] = "INCR",
	[POOP_ATOM_NET_ACTIVE_WINDOW] = "_NET_ACTIVE_WINDOW",
	[POOP_ATOM_NET_CLIENT_LIST] = "_NET_CLIENT_LIST",
	[POOP_ATOM_NET_CLOSE_WINDOW] = "_NET_CLOSE_WINDOW",
	[POOP_ATOM_NET_FRAME_EXTENTS] = "_NET_FRAME_EXTENTS",
	[POOP_ATOM_NET_REQUEST_FRAME_EXTENTS] = "_NET_REQUEST_FRAME_EXTENTS",
	[POOP_ATOM_NET_SUPPORTED] = "_NET_SUPPORTED",
	[POOP_ATOM_NET_SUPPORTING_WM_CHECK] = "_NET_SUPPORTING_WM_CHECK",
	[POOP_ATOM_NET_WM_CM_S0] = "_NET_WM_CM_S0",
	[POOP_ATOM_NET_WM_MOVERESIZE] = "_NET_WM_MOVERESIZE",
	[POOP_ATOM_NET_WM_NAME] = "_NET_WM_NAME",
	[POOP_ATOM_NET_WM_STATE] = "_NET_WM_STATE",
	[POOP_ATOM_NET_WM_STATE_FOCUSED] = "_NET_WM_STATE_FOCUSED",
	[POOP_ATOM_NET_WM_STATE_FULLSCREEN] = "_NET_WM_STATE_FULLSCREEN",
	[POOP_ATOM_NET_WM_STATE_MODAL] = "_NET_WM_STATE_MODAL",
	[POOP_ATOM_NET_WM_WINDOW_TYPE] = "_NET_WM_WINDOW_TYPE",
	[POOP_ATOM_POOPWM_SELECTION] = "_POOPWM_SELECTION",
	[POOP_ATOM_TARGETS] = "TARGETS",
	[POOP_ATOM_TIMESTAMP] = "TIMESTAMP",
	[POOP_ATOM_UTF8_STRING] = "UTF8_STRING",
	[POOP_ATOM_WL_SURFACE_SERIAL] = "WL_SURFACE_SERIAL",
	[POOP_ATOM_WM_DELETE_WINDOW] = "WM_DELETE_WINDOW",
	[POOP_ATOM_WM_PROTOCOLS] = "WM_PROTOCOLS",
	[POOP_ATOM_WM_S0] = "WM_S0",
	[POOP_ATOM_WM_STATE] = "WM_STATE",
	[POOP_ATOM_WM_TAKE_FOCUS] = "WM_TAKE_FOCUS",
	[POOP_ATOM_XDND_ACTION_ASK] = "XdndActionAsk",
	[POOP_ATOM_XDND_ACTION_COPY] = "XdndActionCopy",
	[POOP_ATOM_XDND_ACTION_LIST] = "XdndActionList",
	[POOP_ATOM_XDND_ACTION_MOVE] = "XdndActionMove",
	[POOP_ATOM_XDND_AWARE] = "XdndAware",
	[POOP_ATOM_XDND_DROP] = "XdndDrop",
	[POOP_ATOM_XDND_ENTER] = "XdndEnter",
	[POOP_ATOM_XDND_FINISHED] = "XdndFinished",
	[POOP_ATOM_XDND_LEAVE] = "XdndLeave",
	[POOP_ATOM_XDND_POSITION] = "XdndPosition",
	[POOP_ATOM_XDND_SELECTION] = "XdndSelection",
	[POOP_ATOM_XDND_STATUS] = "XdndStatus",
	[POOP_ATOM_XDND_TYPE_LIST] = "XdndTypeList",
};

bool poop_atoms_learn(xcb_connection_t *x11, struct poop_atoms *atoms) {
	xcb_intern_atom_cookie_t cookies[POOP_ATOM_COUNT];
	for (size_t i = 0; i < POOP_ATOM_COUNT; i++)
		cookies[i] =
			xcb_intern_atom(x11, 0, (uint16_t)strlen(names[i]), names[i]);
	bool is_complete = true;
	for (size_t i = 0; i < POOP_ATOM_COUNT; i++) {
		xcb_intern_atom_reply_t *reply =
			xcb_intern_atom_reply(x11, cookies[i], NULL);
		is_complete = is_complete && reply != NULL;
		atoms->ids[i] = reply != NULL ? reply->atom : XCB_ATOM_NONE;
		free(reply);
	}
	return is_complete;
}
