#include "poopwm/core/launch.h"

#include <stdbool.h>
#include <stddef.h>

size_t poop_launch_encode(const char *const argv[], char *out, size_t size) {
	(void)argv;
	(void)out;
	(void)size;
	return 0;
}

bool poop_launch_decode(
	char *data, size_t length, char *argv[static POOP_LAUNCH_ARGUMENTS + 1]) {
	(void)data;
	(void)length;
	argv[0] = NULL;
	return false;
}
