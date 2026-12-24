#include "poopwm/core/host.h"

#include <stdbool.h>
#include <stddef.h>

static bool is_set(const char *value)
{
	return value != NULL && value[0] != '\0';
}

bool poop_host_allows_start(const struct poop_host_env *env)
{
	return is_set(env->wayland_display) || is_set(env->wayland_socket) ||
	       is_set(env->x11_display) || is_set(env->wlr_backends);
}
