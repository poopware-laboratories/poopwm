#ifndef POOPWM_CORE_SESSION_ENV_H
#define POOPWM_CORE_SESSION_ENV_H

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>

// Values that poopwm-session inherited. NULL and empty both mean unset.
struct poop_session_env {
	const char *wayland_display; // WAYLAND_DISPLAY
	const char *x11_display; // DISPLAY
	const char *current_desktop; // XDG_CURRENT_DESKTOP
	const char *session_desktop; // XDG_SESSION_DESKTOP
	const char *session_type; // XDG_SESSION_TYPE
};

// Whether these come from a session that we run inside of.
bool poop_session_env_is_nested(const struct poop_session_env *env);

struct poop_assignment {
	const char *name;
	const char *value;
};

enum { POOP_SESSION_ENV_MAX = 3 };

// Lists the variables to set, and returns how many. What the login manager
// chose stays. What describes a parent session we run inside is replaced.
size_t poop_session_env_plan(const struct poop_session_env *env,
	struct poop_assignment out[static POOP_SESSION_ENV_MAX]);

// Facts about the directory in XDG_RUNTIME_DIR.
struct poop_dir_info {
	bool is_directory; // and exists
	bool is_ours;
	unsigned mode; // permission bits
};

// Checks what the XDG Base Directory Specification demands of it.
enum poop_error poop_runtime_dir_check(
	const char *path, const struct poop_dir_info *info);

#endif
