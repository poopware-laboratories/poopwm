#ifndef POOPWM_PLATFORM_CLOCK_H
#define POOPWM_PLATFORM_CLOCK_H

#include <stdint.h>

// No deadline. Later than any time.
#define POOP_NEVER INT64_MAX

// Milliseconds on a clock that never goes back.
int64_t poop_now_ms(void);

#endif
