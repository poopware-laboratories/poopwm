#include "poopwm/platform/clock.h"

#include <limits.h>
#include <stdint.h>
#include <time.h>

int64_t poop_now_ms(void) {
	struct timespec now = {0};
	(void)clock_gettime(CLOCK_MONOTONIC, &now); // cannot fail for this clock
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int poop_ms_until(int64_t deadline_ms) {
	if (deadline_ms == POOP_NEVER)
		return -1;
	int64_t left = deadline_ms - poop_now_ms();
	if (left < 0)
		return 0;
	return left > INT_MAX ? INT_MAX : (int)left;
}
