// An X11 window, or a part of one, that things can be dropped onto, as XDND
// wants it. That is how all toolkits for X11 do it.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_X11_TARGET_H
#define POOP_X11_TARGET_H

#include "x11_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xcb/xproto.h>

struct poop_x11_target {
	struct poop_x11_app *app;
	struct poop_x11_target *next; // of the same app
	xcb_window_t window;

	// What it does:
	bool is_slow; // it only answers when the test wants it
	bool refuses; // whatever is dragged over it
	const char *wish; // the action that it wants, or NULL for a copy

	// What it has heard:
	int enters;
	int places;
	int leaves;
	int drops;
	xcb_window_t source; // who has told it so
	uint32_t version;
	bool has_list; // the formats did not fit into the message
	char types[512]; // "text/plain UTF8_STRING ", or shorter
	int x; // in the root window
	int y;
	xcb_atom_t action; // that the other one has in mind
	xcb_timestamp_t time;

	// What it has asked for:
	xcb_window_t reader; // gets it. Some apps have one of their own for that
	bool has_answer;
	bool has_data;
	bool has_parts; // it was too much for one answer
	size_t size;
	char data[64]; // how it begins
};

// The app says that this window of it knows the version of XDND.
void poop_x11_target_start(struct poop_x11_target *target,
	struct poop_x11_app *app, xcb_window_t window, uint32_t version);

// Answers to the last place, or once more.
void poop_x11_target_answer(const struct poop_x11_target *target);

// Asks for what is dragged.
void poop_x11_target_ask(struct poop_x11_target *target, const char *format);

// Says that it has everything, and what it has done with it. Or that it could
// not do that, if action is NULL.
void poop_x11_target_finish(
	const struct poop_x11_target *target, const char *action);

#endif
