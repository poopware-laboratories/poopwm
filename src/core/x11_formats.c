#include "poopwm/core/x11_formats.h"

#include <stdbool.h>
#include <stddef.h>

size_t poop_x11_format_names(
	const char *const *types, size_t count, const char **names, size_t size) {
	(void)types;
	(void)count;
	(void)names;
	return size;
}

bool poop_x11_format_pick(
	const char *name, const char *const *types, size_t count, size_t *pick) {
	(void)name;
	(void)types;
	(void)count;
	*pick = 0;
	return false;
}

size_t poop_x11_format_types(const char *const *names, size_t count,
	struct poop_x11_format *formats, size_t size) {
	(void)names;
	(void)count;
	(void)formats;
	return size;
}
