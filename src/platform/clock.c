#include "poopwm/platform/clock.h"

#include <stdint.h>
#include <time.h>

int64_t poop_now_ms(void) {
	struct timespec now = {0};
	(void)clock_gettime(CLOCK_MONOTONIC, &now); // cannot fail for this clock
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
