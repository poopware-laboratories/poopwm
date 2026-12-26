#ifndef POOPWM_X11_ATOMS_H
#define POOPWM_X11_ATOMS_H

#include <stdbool.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

// The names of properties, messages and selections. The X server has a number
// for each, which is different every time it starts.
enum poop_atom {
	POOP_ATOM_NET_ACTIVE_WINDOW,
	POOP_ATOM_NET_CLIENT_LIST,
	POOP_ATOM_NET_CLOSE_WINDOW,
	POOP_ATOM_NET_FRAME_EXTENTS,
	POOP_ATOM_NET_REQUEST_FRAME_EXTENTS,
	POOP_ATOM_NET_SUPPORTED,
	POOP_ATOM_NET_SUPPORTING_WM_CHECK,
	POOP_ATOM_NET_WM_CM_S0,
	POOP_ATOM_NET_WM_MOVERESIZE,
	POOP_ATOM_NET_WM_NAME,
	POOP_ATOM_NET_WM_STATE,
	POOP_ATOM_NET_WM_STATE_FOCUSED,
	POOP_ATOM_NET_WM_STATE_FULLSCREEN,
	POOP_ATOM_NET_WM_STATE_MODAL,
	POOP_ATOM_NET_WM_WINDOW_TYPE,
	POOP_ATOM_UTF8_STRING,
	POOP_ATOM_WL_SURFACE_SERIAL,
	POOP_ATOM_WM_DELETE_WINDOW,
	POOP_ATOM_WM_PROTOCOLS,
	POOP_ATOM_WM_S0,
	POOP_ATOM_WM_STATE,
	POOP_ATOM_WM_TAKE_FOCUS,
	POOP_ATOM_COUNT,
};

struct poop_atoms {
	xcb_atom_t ids[POOP_ATOM_COUNT];
};

// Asks the X server for all of them. False if it doesn't answer.
bool poop_atoms_learn(xcb_connection_t *x11, struct poop_atoms *atoms);

#endif
