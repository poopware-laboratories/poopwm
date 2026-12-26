#include "poopwm/core/ticket.h"

#include <stdint.h>
#include <string.h>

struct poop_ticket *poop_tickets_add(struct poop_tickets *tickets,
	const struct poop_ticket *ticket, const char *program) {
	struct poop_ticket *added = &tickets->all[tickets->count % POOP_TICKETS];
	tickets->count++;
	*added = *ticket;
	memset(added->program, 0, sizeof(added->program));
	if (program == NULL)
		return added;
	const char *slash = strrchr(program, '/');
	const char *name = slash != NULL ? slash + 1 : program;
	for (size_t i = 0; i < POOP_PROGRAM_SIZE - 1 && name[i] != '\0'; i++)
		added->program[i] = name[i];
	return added;
}

struct poop_ticket *poop_tickets_find(
	struct poop_tickets *tickets, const char *text) {
	if (text[0] == '\0')
		return NULL;
	for (size_t i = 0; i < POOP_TICKETS; i++)
		if (strcmp(tickets->all[i].text, text) == 0)
			return &tickets->all[i];
	return NULL;
}

struct poop_ticket *poop_tickets_find_program(
	struct poop_tickets *tickets, const char *program, int64_t now_ms) {
	if (program[0] == '\0')
		return NULL;
	size_t kept = tickets->count < POOP_TICKETS ? tickets->count : POOP_TICKETS;
	for (size_t i = tickets->count - kept; i < tickets->count; i++) {
		struct poop_ticket *ticket = &tickets->all[i % POOP_TICKETS];
		if (!ticket->is_used && strcmp(ticket->program, program) == 0 &&
			now_ms - ticket->time_ms <= POOP_TICKET_PATIENCE_MS)
			return ticket;
	}
	return NULL;
}
