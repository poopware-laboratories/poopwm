#ifndef POOPWM_CORE_ENVIRONMENT_H
#define POOPWM_CORE_ENVIRONMENT_H

#include "poopwm/core/error.h"

struct poop_announcement;

// The environment for a program of the session: base, which is ours, with these
// changes. Ours can still name the display of a session around it.
//
// Both lists end with NULL. Free the new one with free(). It points to strings
// of base.
enum poop_error poop_environment_create(char *const *base,
	const struct poop_announcement *changes, char ***environment);

#endif
