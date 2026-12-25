#include "poopwm/core/desktop_entry.h"

#include "poopwm/core/error.h"

#include <stddef.h>
#include <stdlib.h>

enum poop_error poop_desktop_entry_parse(
	const char *text, size_t length, struct poop_desktop_entry **out) {
	(void)text;
	(void)length;
	*out = NULL;
	return POOP_ERR_MEMORY;
}

void poop_desktop_entry_destroy(struct poop_desktop_entry *entry) {
	free(entry);
}
