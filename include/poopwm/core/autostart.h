#ifndef POOPWM_CORE_AUTOSTART_H
#define POOPWM_CORE_AUTOSTART_H

#include <stdbool.h>

struct poop_desktop_entry;

enum poop_autostart {
	POOP_AUTOSTART_RUN,
	POOP_AUTOSTART_SKIP, // as the entry wants it here
	POOP_AUTOSTART_NEEDS_TERMINAL, // which we can't give it
	POOP_AUTOSTART_LACKS_TYPE,
	POOP_AUTOSTART_LACKS_EXEC,
};

// Whether to start an autostart entry in a session. current_desktop is
// XDG_CURRENT_DESKTOP, or NULL. try_exec_found is whether the program that the
// entry names in try_exec exists.
enum poop_autostart poop_autostart_decide(
	const struct poop_desktop_entry *entry, const char *current_desktop,
	bool try_exec_found);

#endif
