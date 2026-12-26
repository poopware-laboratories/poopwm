#include "poopwm/core/ticket.h"

#include <stddef.h>
#include <stdint.h>

struct poop_ticket *poop_tickets_add(struct poop_tickets *tickets,
	const struct poop_ticket *ticket, const char *program) {
	(void)ticket;
	(void)program;
	return &tickets->all[0];
}

struct poop_ticket *poop_tickets_find(
	struct poop_tickets *tickets, const char *text) {
	(void)tickets;
	(void)text;
	return NULL;
}

struct poop_ticket *poop_tickets_find_program(
	struct poop_tickets *tickets, const char *program, int64_t now_ms) {
	(void)tickets;
	(void)program;
	(void)now_ms;
	return NULL;
}
