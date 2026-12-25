#include "poopwm/core/number.h"

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>

bool poop_number_parse(const char *text, int min, int max, int *number) {
	// strtol would accept leading spaces and signs.
	if (text[0] < '0' || text[0] > '9')
		return false;
	char *end = NULL;
	errno = 0;
	long value = strtol(text, &end, 10);
	if (errno != 0 || *end != '\0' || value < min || value > max)
		return false;
	*number = (int)value;
	return true;
}
