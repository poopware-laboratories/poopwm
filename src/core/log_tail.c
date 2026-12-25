#include "poopwm/core/log_tail.h"

#include <stddef.h>

void poop_log_tail_add(
	struct poop_log_tail *tail, const char *text, size_t length) {
	(void)tail;
	(void)text;
	(void)length;
}

void poop_log_tail_copy(
	const struct poop_log_tail *tail, char text[POOP_LOG_TAIL_SIZE + 1]) {
	(void)tail;
	text[0] = '-';
	text[1] = '\0';
}
