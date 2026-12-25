#include "poopwm/core/autostart.h"

#include <stdbool.h>

enum poop_autostart poop_autostart_decide(
	const struct poop_desktop_entry *entry, const char *current_desktop,
	bool try_exec_found) {
	(void)entry;
	(void)current_desktop;
	(void)try_exec_found;
	return POOP_AUTOSTART_NEEDS_TERMINAL;
}
