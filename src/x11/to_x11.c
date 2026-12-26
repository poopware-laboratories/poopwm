#include "poopwm/x11/to_x11.h"

#include "poopwm/x11/atoms.h"
#include "poopwm/x11/send.h"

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
	PATIENCE_MS = 5000, // with an app that doesn't take the next part
	PART_SIZE = 64 * 1024, // as much as a pipe holds
	BYTES = 8, // a property can also have larger numbers
	NUMBERS = 32,
};

struct poop_to_x11 {
	xcb_connection_t *x11;
	const struct poop_atoms *atoms;
	struct wl_event_loop *loop;
	struct wl_list transfers; // transfer.link
};

// We write a property on the window of the app. If there is more than one part,
// it deletes each one when it wants the next.
struct transfer {
	struct wl_list link;
	struct poop_to_x11 *to;
	xcb_selection_request_event_t request;
	int fd; // -1 after the end
	struct wl_event_source *readable; // while there is room for more
	struct wl_event_source *deadline; // while the app has something to do
	bool has_parts;
	bool is_untouched; // the app has not taken the last part yet
	size_t length; // of the next part
	char data[PART_SIZE];
};

void poop_to_x11_answer(xcb_connection_t *x11,
	const xcb_selection_request_event_t *request, bool is_there) {
	const xcb_selection_notify_event_t event = {
		.response_type = XCB_SELECTION_NOTIFY,
		.time = request->time,
		.requestor = request->requestor,
		.selection = request->selection,
		.target = request->target,
		.property = is_there ? request->property : XCB_ATOM_NONE,
	};
	poop_x11_send(x11, request->requestor, XCB_EVENT_MASK_NO_EVENT, &event,
		sizeof(event));
}

static void stop_reading(struct transfer *transfer) {
	if (transfer->readable != NULL)
		wl_event_source_remove(transfer->readable);
	transfer->readable = NULL;
}

static void close_source(struct transfer *transfer) {
	stop_reading(transfer);
	if (transfer->fd >= 0)
		close(transfer->fd);
	transfer->fd = -1;
}

static void finish(struct transfer *transfer) {
	close_source(transfer);
	if (transfer->deadline != NULL)
		wl_event_source_remove(transfer->deadline);
	wl_list_remove(&transfer->link);
	free(transfer);
}

static int handle_deadline(void *data) {
	finish(data);
	return 0;
}

static void write_data(struct transfer *transfer) {
	const xcb_selection_request_event_t *request = &transfer->request;
	xcb_change_property(transfer->to->x11, XCB_PROP_MODE_REPLACE,
		request->requestor, request->property, request->target, BYTES,
		(uint32_t)transfer->length, transfer->data);
	transfer->length = 0;
}

static void announce_parts(struct transfer *transfer) {
	const struct poop_to_x11 *to = transfer->to;
	const xcb_selection_request_event_t *request = &transfer->request;
	const uint32_t at_least = PART_SIZE;
	xcb_change_property(to->x11, XCB_PROP_MODE_REPLACE, request->requestor,
		request->property, to->atoms->ids[POOP_ATOM_INCR], NUMBERS, 1,
		&at_least);
	poop_to_x11_answer(to->x11, request, true);
	transfer->has_parts = true;
}

static void wait_for_app(struct transfer *transfer) {
	transfer->is_untouched = true;
	wl_event_source_timer_update(transfer->deadline, PATIENCE_MS);
}

static int handle_readable(int fd, uint32_t mask, void *data);

// Without that, the app would wait forever.
static void read_more(struct transfer *transfer) {
	if (transfer->fd < 0 || transfer->readable != NULL)
		return;
	transfer->readable = wl_event_loop_add_fd(transfer->to->loop, transfer->fd,
		WL_EVENT_READABLE, handle_readable, transfer);
	if (transfer->readable == NULL)
		close_source(transfer);
}

// Does what is possible after the app or the pipe has changed something.
static void advance(struct transfer *transfer) {
	bool is_at_end = transfer->fd < 0;
	bool is_ready = is_at_end || transfer->length == PART_SIZE;
	if (is_ready)
		stop_reading(transfer);
	if (!is_ready || transfer->is_untouched)
		return;
	if (!transfer->has_parts && is_at_end) {
		write_data(transfer);
		poop_to_x11_answer(transfer->to->x11, &transfer->request, true);
		finish(transfer);
		return;
	}
	if (!transfer->has_parts) {
		announce_parts(transfer);
		wait_for_app(transfer);
		return;
	}
	bool is_last = transfer->length == 0; // that is how the app knows
	write_data(transfer);
	if (is_last) {
		finish(transfer);
		return;
	}
	wait_for_app(transfer);
	read_more(transfer);
}

static int handle_readable(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct transfer *transfer = data;
	ssize_t count = read(
		fd, transfer->data + transfer->length, PART_SIZE - transfer->length);
	if (count < 0 && (errno == EAGAIN || errno == EINTR))
		return 0;
	if (count > 0)
		transfer->length += (size_t)count;
	else
		close_source(transfer);
	advance(transfer);
	return 0;
}

// An app that asks again has given up on the first answer.
static void forget_older(
	struct poop_to_x11 *to, const xcb_selection_request_event_t *request) {
	struct transfer *transfer = NULL;
	struct transfer *next = NULL;
	wl_list_for_each_safe(transfer, next, &to->transfers, link) {
		if (transfer->request.requestor == request->requestor &&
			transfer->request.property == request->property)
			finish(transfer);
	}
}

void poop_to_x11_hand_over(struct poop_to_x11 *to,
	const xcb_selection_request_event_t *request, int fd) {
	forget_older(to, request);
	struct transfer *transfer = calloc(1, sizeof(*transfer));
	if (transfer == NULL) {
		close(fd);
		poop_to_x11_answer(to->x11, request, false);
		return;
	}
	transfer->to = to;
	transfer->request = *request;
	transfer->fd = fd;
	wl_list_insert(&to->transfers, &transfer->link);
	transfer->deadline =
		wl_event_loop_add_timer(to->loop, handle_deadline, transfer);
	if (transfer->deadline != NULL && fcntl(fd, F_SETFL, O_NONBLOCK) == 0)
		read_more(transfer);
	if (transfer->readable != NULL)
		return;
	finish(transfer);
	poop_to_x11_answer(to->x11, request, false);
}

static void handle_property(
	struct poop_to_x11 *to, const xcb_property_notify_event_t *event) {
	struct transfer *transfer = NULL;
	struct transfer *next = NULL;
	if (event->state != XCB_PROPERTY_DELETE)
		return;
	wl_list_for_each_safe(transfer, next, &to->transfers, link) {
		if (transfer->request.requestor != event->window ||
			transfer->request.property != event->atom ||
			!transfer->is_untouched)
			continue;
		transfer->is_untouched = false;
		wl_event_source_timer_update(transfer->deadline, 0);
		advance(transfer);
	}
}

static void handle_end(
	struct poop_to_x11 *to, const xcb_destroy_notify_event_t *event) {
	struct transfer *transfer = NULL;
	struct transfer *next = NULL;
	wl_list_for_each_safe(transfer, next, &to->transfers, link) {
		if (transfer->request.requestor == event->window)
			finish(transfer);
	}
}

void poop_to_x11_handle(
	struct poop_to_x11 *to, const xcb_generic_event_t *event) {
	const void *any = event;
	if (event->response_type == XCB_PROPERTY_NOTIFY)
		handle_property(to, any);
	else if (event->response_type == XCB_DESTROY_NOTIFY)
		handle_end(to, any);
}

struct poop_to_x11 *poop_to_x11_create(xcb_connection_t *x11,
	const struct poop_atoms *atoms, struct wl_event_loop *loop) {
	struct poop_to_x11 *to = calloc(1, sizeof(*to));
	if (to == NULL)
		return NULL;
	*to = (struct poop_to_x11){.x11 = x11, .atoms = atoms, .loop = loop};
	wl_list_init(&to->transfers);
	return to;
}

void poop_to_x11_destroy(struct poop_to_x11 *to) {
	if (to == NULL)
		return;
	struct transfer *transfer = NULL;
	struct transfer *next = NULL;
	wl_list_for_each_safe(transfer, next, &to->transfers, link)
		finish(transfer);
	free(to);
}
