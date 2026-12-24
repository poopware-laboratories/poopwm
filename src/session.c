#include "poopwm/platform/session.h"

#include "poopwm/core/error.h"

#include <stdlib.h>

int main(void) {
	const struct poop_session_config config = {0};
	return poop_session_run(&config) == POOP_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
