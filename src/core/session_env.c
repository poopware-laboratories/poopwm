#include "poopwm/core/session_env.h"

#include "poopwm/core/error.h"

#include <stddef.h>

size_t poop_session_env_plan(const struct poop_session_env *env,
	struct poop_assignment out[static POOP_SESSION_ENV_MAX]) {
	(void)env;
	out[0] = (struct poop_assignment){0};
	return 0;
}

enum poop_error poop_runtime_dir_check(
	const char *path, const struct poop_dir_info *info) {
	(void)path;
	(void)info;
	return POOP_ERR_MEMORY;
}
