#include "poopwm/core/host.h"

#include <stdbool.h>

bool poop_host_allows_start(const struct poop_host_env *env)
{
	(void)env;
	return false;
}
