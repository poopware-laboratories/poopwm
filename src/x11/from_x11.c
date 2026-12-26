#include "poopwm/x11/from_x11.h"

#include "poopwm/x11/atoms.h"

#include <wayland-server-core.h>
#include <wayland-util.h>

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	PATIENCE_MS = 5000, // with an app that doesn't answer
	WHOLE = 0x1fffffff, // longer than any property
};

struct poop_from_x11 {
	xcb_connection_t *x11;
	const struct poop_atoms *atoms;
	struct wl_event_loop *loop;
	struct wl_list transfers; // transfer.link
};

// The app writes a property on a window of ours. If there is much, it writes
// one part after the other, whenever we have deleted the last one.
struct transfer {
	struct wl_list link;
	struct poop_from_x11 *from;
	xcb_window_t window;
	int fd; // -1 if the reader is gone
	struct wl_event_source *writable; // while the reader has enough to do
	struct wl_event_source *deadline; // while the app has
	bool has_parts;
	xcb_get_property_reply_t *part; // what is written now, or NULL
	size_t written; // of it
};

static void stop_waiting(struct transfer *transfer) {
	if (transfer->writable != NULL)
		wl_event_source_remove(transfer->writable);
	transfer->writable = NULL;
}

static void dismiss_reader(struct transfer *transfer) {
	stop_waiting(transfer);
	if (transfer->fd >= 0)
		close(transfer->fd);
	transfer->fd = -1;
}

static void finish(struct transfer *transfer) {
	dismiss_reader(transfer);
	if (transfer->deadline != NULL)
		wl_event_source_remove(transfer->deadline);
	if (transfer->window != XCB_WINDOW_NONE)
		xcb_destroy_window(transfer->from->x11, transfer->window);
	free(transfer->part);
	wl_list_remove(&transfer->link);
	free(transfer);
}

static int handle_deadline(void *data) {
	finish(data);
	return 0;
}

static int handle_writable(int fd, uint32_t mask, void *data);

static bool wait_for_reader(struct transfer *transfer) {
	wl_event_source_timer_update(transfer->deadline, 0);
	if (transfer->writable == NULL)
		transfer->writable = wl_event_loop_add_fd(transfer->from->loop,
			transfer->fd, WL_EVENT_WRITABLE, handle_writable, transfer);
	return transfer->writable != NULL;
}

static void ask_for_next_part(struct transfer *transfer) {
	const struct poop_from_x11 *from = transfer->from;
	xcb_delete_property(from->x11, transfer->window,
		from->atoms->ids[POOP_ATOM_POOPWM_SELECTION]);
	wl_event_source_timer_update(transfer->deadline, PATIENCE_MS);
}

// If the reader is gone, the app still gets rid of all parts. Some don't expect
// that anybody stops halfway.
static void write_part(struct transfer *transfer) {
	const char *data = xcb_get_property_value(transfer->part);
	size_t length = (size_t)xcb_get_property_value_length(transfer->part);
	while (transfer->fd >= 0 && transfer->written < length) {
		ssize_t count = write(
			transfer->fd, data + transfer->written, length - transfer->written);
		if (count >= 0)
			transfer->written += (size_t)count;
		else if (errno == EAGAIN && wait_for_reader(transfer))
			return;
		else if (errno != EINTR)
			dismiss_reader(transfer);
	}
	stop_waiting(transfer);
	free(transfer->part);
	transfer->part = NULL;
	if (transfer->has_parts)
		ask_for_next_part(transfer);
	else
		finish(transfer);
}

static int handle_writable(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	write_part(data);
	return 0;
}

static void read_part(struct transfer *transfer) {
	const struct poop_from_x11 *from = transfer->from;
	xcb_get_property_cookie_t cookie = xcb_get_property(from->x11, 0,
		transfer->window, from->atoms->ids[POOP_ATOM_POOPWM_SELECTION],
		XCB_GET_PROPERTY_TYPE_ANY, 0, WHOLE);
	xcb_get_property_reply_t *part =
		xcb_get_property_reply(from->x11, cookie, NULL);
	if (part != NULL && transfer->has_parts && part->type == XCB_ATOM_NONE) {
		free(part);
		return; // this is still about the last one
	}
	if (part != NULL && !transfer->has_parts &&
		part->type == from->atoms->ids[POOP_ATOM_INCR]) {
		free(part);
		transfer->has_parts = true;
		ask_for_next_part(transfer);
		return;
	}
	if (part == NULL || xcb_get_property_value_length(part) == 0) {
		free(part);
		finish(transfer); // the last part is empty
		return;
	}
	transfer->part = part;
	transfer->written = 0;
	write_part(transfer);
}

void poop_from_x11_fetch(struct poop_from_x11 *from, xcb_atom_t selection,
	xcb_atom_t format, int fd) {
	struct transfer *transfer = calloc(1, sizeof(*transfer));
	if (transfer == NULL) {
		close(fd);
		return;
	}
	transfer->from = from;
	transfer->fd = fd;
	wl_list_insert(&from->transfers, &transfer->link);
	transfer->deadline =
		wl_event_loop_add_timer(from->loop, handle_deadline, transfer);
	int flags = fcntl(fd, F_GETFL);
	if (transfer->deadline == NULL || flags < 0 ||
		fcntl(fd, F_SETFL, (unsigned)flags | (unsigned)O_NONBLOCK) != 0) {
		finish(transfer);
		return;
	}
	const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
	transfer->window = xcb_generate_id(from->x11);
	xcb_create_window(from->x11, XCB_COPY_FROM_PARENT, transfer->window,
		xcb_setup_roots_iterator(xcb_get_setup(from->x11)).data->root, 0, 0, 1,
		1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT,
		XCB_CW_EVENT_MASK, &events);
	xcb_convert_selection(from->x11, transfer->window, selection, format,
		from->atoms->ids[POOP_ATOM_POOPWM_SELECTION], XCB_CURRENT_TIME);
	wl_event_source_timer_update(transfer->deadline, PATIENCE_MS);
}

static struct transfer *find_transfer(
	const struct poop_from_x11 *from, xcb_window_t window) {
	struct transfer *transfer = NULL;
	wl_list_for_each(transfer, &from->transfers, link) {
		if (transfer->window == window)
			return transfer;
	}
	return NULL;
}

static void handle_answer(const struct poop_from_x11 *from,
	const xcb_selection_notify_event_t *event) {
	struct transfer *transfer = find_transfer(from, event->requestor);
	if (transfer == NULL || transfer->has_parts || transfer->part != NULL)
		return;
	if (event->property == XCB_ATOM_NONE)
		finish(transfer);
	else
		read_part(transfer);
}

static void handle_property(const struct poop_from_x11 *from,
	const xcb_property_notify_event_t *event) {
	struct transfer *transfer = find_transfer(from, event->window);
	if (transfer != NULL && transfer->has_parts && transfer->part == NULL &&
		event->state == XCB_PROPERTY_NEW_VALUE)
		read_part(transfer);
}

void poop_from_x11_handle(
	struct poop_from_x11 *from, const xcb_generic_event_t *event) {
	const void *any = event;
	unsigned type = event->response_type & 0x7fU; // also if an app sent it
	if (type == XCB_SELECTION_NOTIFY)
		handle_answer(from, any);
	else if (type == XCB_PROPERTY_NOTIFY)
		handle_property(from, any);
}

struct poop_from_x11 *poop_from_x11_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct wl_event_loop *loop) {
	struct poop_from_x11 *from = calloc(1, sizeof(*from));
	if (from == NULL)
		return NULL;
	*from = (struct poop_from_x11){.x11 = x11, .atoms = atoms, .loop = loop};
	wl_list_init(&from->transfers);
	return from;
}

void poop_from_x11_destroy(struct poop_from_x11 *from) {
	if (from == NULL)
		return;
	struct transfer *transfer = NULL;
	struct transfer *next = NULL;
	wl_list_for_each_safe(transfer, next, &from->transfers, link)
		finish(transfer);
	free(from);
}
