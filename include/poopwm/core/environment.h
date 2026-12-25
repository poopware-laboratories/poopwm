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

// Reduces such a list to what a unit of systemd can get: without what is only
// true for our own process, and without what systemd refuses, because then it
// would refuse the whole unit. That is a strange name, a value that is not
// UTF-8 or the second one of a name.
void poop_environment_reduce_for_unit(char **environment);

#endif
