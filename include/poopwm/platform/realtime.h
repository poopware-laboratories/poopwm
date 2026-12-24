#ifndef POOPWM_PLATFORM_REALTIME_H
#define POOPWM_PLATFORM_REALTIME_H

#include <stdbool.h>

// Gives the calling thread realtime priority, so that a busy system doesn't
// delay frames. Child processes don't inherit it. Whoever computes for 100 ms
// without a pause loses it again, so a bug cannot freeze the machine. Returns
// false if it isn't allowed or not supported on this system.
bool poop_realtime_enter(void);

#endif
