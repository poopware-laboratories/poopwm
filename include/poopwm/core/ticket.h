#ifndef POOPWM_CORE_TICKET_H
#define POOPWM_CORE_TICKET_H

#include "poopwm/core/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	POOP_TICKET_SIZE = 33, // of its text, with the NUL byte
	POOP_TICKETS = 64, // that count at the same time
	POOP_PROGRAM_SIZE = 16, // of a name, as Linux shortens it
	// How long a program may take to open a window if it ignores its ticket.
	POOP_TICKET_PATIENCE_MS = 60000,
};

// The start of an app. Whoever has the text can prove that the user wanted it.
struct poop_ticket {
	char text[POOP_TICKET_SIZE];
	char program[POOP_PROGRAM_SIZE]; // empty if we don't start it ourselves
	uint64_t press; // the user's press that is the reason
	int64_t time_ms;
	struct poop_workspace place; // where the user was
	bool is_used; // a window has opened there
};

// The newest ones. Begins with all zeros.
struct poop_tickets {
	struct poop_ticket all[POOP_TICKETS];
	size_t count; // of all that there ever were
};

// Adds one, which replaces the oldest, and returns it. program can be a path,
// or NULL.
struct poop_ticket *poop_tickets_add(struct poop_tickets *tickets,
	const struct poop_ticket *ticket, const char *program);

// NULL if there is none with this text.
struct poop_ticket *poop_tickets_find(
	struct poop_tickets *tickets, const char *text);

// The oldest one for this program that is not used yet, but not if that took
// too long. NULL if there is none.
struct poop_ticket *poop_tickets_find_program(
	struct poop_tickets *tickets, const char *program, int64_t now_ms);

#endif
