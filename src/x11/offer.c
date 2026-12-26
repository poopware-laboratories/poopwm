#include "poopwm/x11/offer.h"

#include "poopwm/core/x11_formats.h"
#include "poopwm/x11/atoms.h"
#include "poopwm/x11/names.h"
#include "poopwm/x11/to_x11.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum { ALL_BITS = 32 }; // the numbers in a property have that many

size_t poop_offer_formats(const struct poop_offer *offer, xcb_connection_t *x11,
	uint32_t formats[static POOP_MAX_FORMATS]) {
	const char *names[POOP_MAX_FORMATS];
	xcb_intern_atom_cookie_t cookies[POOP_MAX_FORMATS];
	size_t count = poop_x11_format_names(poop_names_view(&offer->types),
		offer->types.count, names, POOP_MAX_FORMATS);
	for (size_t i = 0; i < count; i++)
		cookies[i] =
			xcb_intern_atom(x11, 0, (uint16_t)strlen(names[i]), names[i]);
	size_t used = 0;
	for (size_t i = 0; i < count; i++) {
		xcb_intern_atom_reply_t *reply =
			xcb_intern_atom_reply(x11, cookies[i], NULL);
		if (reply != NULL)
			formats[used++] = reply->atom;
		free(reply);
	}
	return used;
}

static void write_numbers(xcb_connection_t *x11,
	const xcb_selection_request_event_t *request, xcb_atom_t type,
	const uint32_t *numbers, size_t count) {
	xcb_change_property(x11, XCB_PROP_MODE_REPLACE, request->requestor,
		request->property, type, ALL_BITS, (uint32_t)count, numbers);
	poop_to_x11_answer(x11, request, true);
}

static void send_list(const struct poop_offer *offer, xcb_connection_t *x11,
	const struct poop_atoms *atoms,
	const xcb_selection_request_event_t *request) {
	uint32_t all[POOP_MAX_FORMATS + 2] = {
		atoms->ids[POOP_ATOM_TARGETS], atoms->ids[POOP_ATOM_TIMESTAMP]};
	size_t count = poop_offer_formats(offer, x11, all + 2);
	write_numbers(x11, request, XCB_ATOM_ATOM, all, count + 2);
}

// The MIME type that the Wayland app knows, or NULL.
static const char *find_type(
	const struct poop_offer *offer, xcb_connection_t *x11, xcb_atom_t format) {
	xcb_get_atom_name_reply_t *reply =
		xcb_get_atom_name_reply(x11, xcb_get_atom_name(x11, format), NULL);
	if (reply == NULL)
		return NULL;
	char *name = strndup(xcb_get_atom_name_name(reply),
		(size_t)xcb_get_atom_name_name_length(reply));
	free(reply);
	size_t pick = 0;
	bool fits = name != NULL &&
		poop_x11_format_pick(
			name, poop_names_view(&offer->types), offer->types.count, &pick);
	free(name);
	return fits ? offer->types.all[pick] : NULL;
}

static void send_data(const struct poop_offer *offer, xcb_connection_t *x11,
	struct poop_to_x11 *to, const xcb_selection_request_event_t *request) {
	const char *type = find_type(offer, x11, request->target);
	int ends[2] = {-1, -1};
	if (type == NULL || pipe(ends) != 0) {
		poop_to_x11_answer(x11, request, false);
		return;
	}
	(void)fcntl(ends[0], F_SETFD, FD_CLOEXEC);
	(void)fcntl(ends[1], F_SETFD, FD_CLOEXEC);
	offer->receive(offer->proxy, type, ends[1]);
	close(ends[1]);
	poop_to_x11_hand_over(to, request, ends[0]);
}

void poop_offer_answer(const struct poop_offer *offer, xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct poop_to_x11 *to,
	const xcb_selection_request_event_t *request, xcb_timestamp_t since) {
	xcb_selection_request_event_t own = *request;
	if (own.property == XCB_ATOM_NONE)
		own.property = own.target; // as very old apps expect
	if (offer == NULL)
		poop_to_x11_answer(x11, &own, false);
	else if (own.target == atoms->ids[POOP_ATOM_TARGETS])
		send_list(offer, x11, atoms, &own);
	else if (own.target == atoms->ids[POOP_ATOM_TIMESTAMP])
		write_numbers(x11, &own, XCB_ATOM_INTEGER, &since, 1);
	else
		send_data(offer, x11, to, &own);
}
