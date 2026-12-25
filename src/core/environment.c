#include "poopwm/core/environment.h"

#include "poopwm/core/error.h"

#include <stddef.h>

enum poop_error poop_environment_create(char *const *base,
	const struct poop_announcement *changes, char ***environment) {
	(void)base;
	(void)changes;
	*environment = NULL;
	return POOP_OK;
}
