#include "poopwm/core/session_env.h"

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum { PRIVATE_MODE = 0700 };

static bool is_set(const char *value) {
	return value != NULL && value[0] != '\0';
}

bool poop_session_env_is_nested(const struct poop_session_env *env) {
	return is_set(env->wayland_display) || is_set(env->x11_display);
}

size_t poop_session_env_plan(const struct poop_session_env *env,
	struct poop_assignment out[static POOP_SESSION_ENV_MAX]) {
	bool nested = poop_session_env_is_nested(env);
	size_t count = 0;
	// The second name tells portals and tools what we are built on.
	if (nested || !is_set(env->current_desktop))
		out[count++] =
			(struct poop_assignment){"XDG_CURRENT_DESKTOP", "poopwm:wlroots"};
	if (nested || !is_set(env->session_desktop))
		out[count++] =
			(struct poop_assignment){"XDG_SESSION_DESKTOP", "poopwm"};
	// A login on a TTY sets "tty", and apps would then try X11.
	if (!is_set(env->session_type) || strcmp(env->session_type, "wayland") != 0)
		out[count++] = (struct poop_assignment){"XDG_SESSION_TYPE", "wayland"};
	return count;
}

enum poop_error poop_runtime_dir_check(
	const char *path, const struct poop_dir_info *info) {
	if (path == NULL || path[0] != '/')
		return POOP_ERR_RUNTIME_DIR_UNSET;
	if (!info->is_directory)
		return POOP_ERR_RUNTIME_DIR_MISSING;
	if (!info->is_ours)
		return POOP_ERR_RUNTIME_DIR_OWNER;
	if (info->mode != PRIVATE_MODE)
		return POOP_ERR_RUNTIME_DIR_MODE;
	return POOP_OK;
}
