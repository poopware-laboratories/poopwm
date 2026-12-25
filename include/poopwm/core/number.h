#ifndef POOPWM_CORE_NUMBER_H
#define POOPWM_CORE_NUMBER_H

#include <stdbool.h>

// Reads a whole decimal number that somebody typed. Returns false, and leaves
// *number alone, if text is anything else or not between min and max. min must
// not be negative.
bool poop_number_parse(const char *text, int min, int max, int *number);

#endif
