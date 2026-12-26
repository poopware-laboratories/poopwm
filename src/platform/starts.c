#include "poopwm/platform/starts.h"

#include "poopwm/core/desk.h"
#include "poopwm/core/error.h"
#include "poopwm/core/proc_stat.h"
#include "poopwm/core/ticket.h"
#include "poopwm/platform/clock.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/util/log.h>

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

enum {
	RANDOM_SIZE = (POOP_TICKET_SIZE - 1) / 2, // nobody guesses that many bytes
	MOST_ANCESTORS = 32,
};

struct poop_starts {
	struct poop_tickets tickets;
	poop_starts_find_home *find_home;
	void *data;
	struct wl_list clients; // client.link
};

// An app that had a window already.
struct client {
	struct wl_list link;
	struct wl_client *client;
	pid_t pid;
	struct wl_listener destroy;
};

enum poop_error poop_starts_create(
	struct poop_starts **out, poop_starts_find_home *find_home, void *data) {
	*out = calloc(1, sizeof(**out));
	if (*out == NULL)
		return POOP_ERR_MEMORY;
	(*out)->find_home = find_home;
	(*out)->data = data;
	wl_list_init(&(*out)->clients);
	return POOP_OK;
}

static void forget(struct client *client) {
	wl_list_remove(&client->destroy.link);
	wl_list_remove(&client->link);
	free(client);
}

void poop_starts_destroy(struct poop_starts *starts) {
	if (starts == NULL)
		return;
	struct client *client = NULL;
	struct client *next = NULL;
	wl_list_for_each_safe(client, next, &starts->clients, link) forget(client);
	free(starts);
}

static bool fill_text(char *text) {
	unsigned char bytes[RANDOM_SIZE];
	int file = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (file < 0)
		return false;
	bool has_all = read(file, bytes, sizeof(bytes)) == (ssize_t)sizeof(bytes);
	close(file);
	if (!has_all)
		return false;
	for (size_t i = 0; i < RANDOM_SIZE; i++)
		(void)snprintf(text + 2 * i, 3, "%02x", bytes[i]);
	return true;
}

const char *poop_starts_note(struct poop_starts *starts, const char *program,
	uint64_t press, struct poop_workspace place) {
	struct poop_ticket ticket = {
		.press = press,
		.time_ms = poop_now_ms(),
		.place = place,
	};
	if (!fill_text(ticket.text)) {
		wlr_log(WLR_ERROR,
			"Cannot read /dev/urandom, so no app can pass on the focus");
		return NULL;
	}
	return poop_tickets_add(&starts->tickets, &ticket, program)->text;
}

static pid_t pid_of(struct wl_client *client) {
	pid_t pid = 0;
	wl_client_get_credentials(client, &pid, NULL, NULL);
	return pid;
}

const char *poop_starts_note_from(
	struct poop_starts *starts, struct wl_client *client, uint64_t press) {
	struct poop_workspace place = {0, 0};
	(void)starts->find_home(starts->data, pid_of(client), &place);
	return poop_starts_note(starts, NULL, press, place);
}

struct poop_ticket *poop_starts_find(
	struct poop_starts *starts, const char *text) {
	return poop_tickets_find(&starts->tickets, text);
}

static void handle_client_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct client *client = wl_container_of(listener, client, destroy);
	forget(client);
}

bool poop_starts_is_first(
	struct poop_starts *starts, struct wl_client *wl_client, pid_t pid) {
	struct client *client = NULL;
	wl_list_for_each(client, &starts->clients, link) {
		if (client->client == wl_client && client->pid == pid)
			return false;
	}
	client = calloc(1, sizeof(*client));
	if (client == NULL)
		return false;
	client->client = wl_client;
	client->pid = pid;
	client->destroy.notify = handle_client_destroy;
	wl_client_add_destroy_listener(wl_client, &client->destroy);
	wl_list_insert(&starts->clients, &client->link);
	return true;
}

// Only this file, because the kernel lets us wait for some others, such as
// environ, if the process hangs.
static bool read_stat(pid_t pid, struct poop_proc_stat *stat) {
	char text[256];
	(void)snprintf(text, sizeof(text), "/proc/%ld/stat", (long)pid);
	int file = open(text, O_RDONLY | O_CLOEXEC);
	if (file < 0)
		return false;
	ssize_t length = read(file, text, sizeof(text) - 1);
	close(file);
	if (length <= 0)
		return false;
	text[length] = '\0';
	return poop_proc_stat_parse(text, stat);
}

bool poop_starts_trace(
	struct poop_starts *starts, pid_t pid, struct poop_workspace *place) {
	// It has another connection with windows.
	if (starts->find_home(starts->data, pid, place))
		return false;
	struct poop_proc_stat stats[MOST_ANCESTORS];
	size_t count = 0;
	while (count < MOST_ANCESTORS && read_stat(pid, &stats[count])) {
		pid = (pid_t)stats[count++].parent;
		if (pid <= 1 || pid == getpid())
			break;
		if (starts->find_home(starts->data, pid, place))
			return true;
	}
	for (size_t i = 0; i < count; i++) {
		struct poop_ticket *ticket = poop_tickets_find_program(
			&starts->tickets, stats[i].program, poop_now_ms());
		if (ticket == NULL)
			continue;
		ticket->is_used = true;
		*place = ticket->place;
		return true;
	}
	return false;
}
