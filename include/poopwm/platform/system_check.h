#ifndef POOPWM_PLATFORM_SYSTEM_CHECK_H
#define POOPWM_PLATFORM_SYSTEM_CHECK_H

#include <stdbool.h>

// Prints what a session would find on this system, with this program as its
// compositor, and what each gap means. Starts nothing and changes nothing
// outside of this process. Returns whether a session can start.
bool poop_system_check(const char *compositor);

#endif
