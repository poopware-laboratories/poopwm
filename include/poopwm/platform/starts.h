#ifndef POOPWM_PLATFORM_STARTS_H
#define POOPWM_PLATFORM_STARTS_H

#include "poopwm/core/desk.h"
#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

struct poop_ticket;
struct wl_client;

// Knows where the user was when an app was started, so that its window can open
// there.
struct poop_starts;

// Finds the workspace of a program that has windows, or of the one that had the
// focus last if there are several. False if it has none.
typedef bool poop_starts_find_home(
	void *data, pid_t pid, struct poop_workspace *place);

// find_home gets data. On error, *out is NULL.
enum poop_error poop_starts_create(
	struct poop_starts **out, poop_starts_find_home *find_home, void *data);

// Call this when all apps are disconnected. NULL is allowed.
void poop_starts_destroy(struct poop_starts *starts);

// Makes a ticket for an app that is about to start, for this press of the user.
// program is its name or path if we start it, or NULL. Returns the text, which
// is valid until the next call, or NULL if there is no randomness.
const char *poop_starts_note(struct poop_starts *starts, const char *program,
	uint64_t press, struct poop_workspace place);

// The same for an app that starts another one. It counts where that app is.
const char *poop_starts_note_from(
	struct poop_starts *starts, struct wl_client *client, uint64_t press);

// The ticket with this text, or NULL. It is valid until the next one is made.
struct poop_ticket *poop_starts_find(
	struct poop_starts *starts, const char *text);

// Whether this is the first window of the process that talks through this
// client. Call it once for each.
bool poop_starts_is_first(
	struct poop_starts *starts, struct wl_client *client, pid_t pid);

// Finds out where an app without a ticket was started: on the workspace of the
// terminal, for example. Or else it can be one that we have started. False if
// nothing is known.
bool poop_starts_trace(
	struct poop_starts *starts, pid_t pid, struct poop_workspace *place);

#endif
