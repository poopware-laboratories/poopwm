#include "poopwm/core/bus_choice.h"

#include <stdbool.h>
#include <stddef.h>

// Stubs.
enum poop_bus_choice poop_bus_choose(const char *address, bool socket_answers) {
	(void)address;
	(void)socket_answers;
	return POOP_BUS_START_OWN;
}

bool poop_bus_format_address(const char *path, char *out, size_t size) {
	(void)path;
	if (size > 0)
		out[0] = '\0';
	return size > 1000;
}
