#include "poopwm/core/announce.h"

#include "poopwm/core/session_env.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

struct poop_announcement poop_announce_plan(
	const struct poop_session_env *env, const char *socket) {
	const struct poop_assignment all[] = {
		{"WAYLAND_DISPLAY", socket},
		{"DISPLAY", env->x11_display},
		{"XDG_CURRENT_DESKTOP", env->current_desktop},
		{"XDG_SESSION_DESKTOP", env->session_desktop},
		{"XDG_SESSION_TYPE", env->session_type},
	};
	struct poop_announcement plan = {.set_count = 0, .unset_count = 0};
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
		if (all[i].value != NULL && all[i].value[0] != '\0')
			plan.set[plan.set_count++] = all[i];
	// One from an earlier session would send apps to a dead X server.
	if (env->x11_display == NULL || env->x11_display[0] == '\0')
		plan.unset[plan.unset_count++] = "DISPLAY";
	return plan;
}

struct poop_announcement poop_announce_take_back(
	const struct poop_announcement *announced, bool others) {
	struct poop_announcement back = {.set_count = 0, .unset_count = 0};
	for (size_t i = 0; i < announced->set_count; i++)
		if (!others || strcmp(announced->set[i].name, "XDG_SESSION_TYPE") != 0)
			back.set[back.set_count++] = announced->set[i];
	return back;
}
