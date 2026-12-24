#include "poopwm/platform/session.h"

#include "poopwm/core/error.h"

enum poop_error poop_session_run(const struct poop_session_config *config) {
	(void)config;
	return POOP_ERR_SESSION;
}
