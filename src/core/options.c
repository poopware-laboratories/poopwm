#include "poopwm/core/options.h"

#include <stddef.h>

bool poop_options_parse(
	int argc, char *const argv[], struct poop_options *out, const char **bad) {
	(void)argc;
	(void)argv;
	*out = (struct poop_options){0};
	*bad = NULL;
	return false;
}
