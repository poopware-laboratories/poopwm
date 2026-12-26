#include "poopwm/x11/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_LENGTH = 1024 }; // the Wayland connection breaks at 4096

bool poop_names_add(struct poop_names *names, const char *name, size_t length) {
	if (names->count >= POOP_MAX_NAMES || length > MAX_LENGTH)
		return false;
	char *own = strndup(name, length);
	if (own == NULL)
		return false;
	names->all[names->count++] = own;
	return true;
}

void poop_names_clear(struct poop_names *names) {
	for (size_t i = 0; i < names->count; i++)
		free(names->all[i]);
	names->count = 0;
}

const char *const *poop_names_view(const struct poop_names *names) {
	return (const char *const *)names->all;
}
