#include "poopwm/core/autostart.h"

#include "poopwm/core/desktop_entry.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// Whether a list such as "GNOME;KDE;" has this name. NULL is an empty list.
static bool has_name(const char *list, const char *name, size_t length) {
	const char *at = list != NULL ? list : "";
	while (*at != '\0') {
		size_t next = strcspn(at, ";");
		if (next == length && memcmp(at, name, length) == 0)
			return true;
		at += next;
		if (*at == ';')
			at++;
	}
	return false;
}

// As the specification says: the first of our names that is in a list decides.
static bool is_for_desktop(
	const struct poop_desktop_entry *entry, const char *desktop) {
	const char *at = desktop != NULL ? desktop : "";
	while (*at != '\0') {
		size_t length = strcspn(at, ":");
		if (length > 0 && has_name(entry->only_show_in, at, length))
			return true;
		if (length > 0 && has_name(entry->not_show_in, at, length))
			return false;
		at += length;
		if (*at == ':')
			at++;
	}
	return entry->only_show_in == NULL;
}

enum poop_autostart poop_autostart_decide(
	const struct poop_desktop_entry *entry, const char *current_desktop,
	bool try_exec_found) {
	bool needs_other = entry->try_exec != NULL && entry->try_exec[0] != '\0';
	if (entry->hidden || !is_for_desktop(entry, current_desktop) ||
		(needs_other && !try_exec_found))
		return POOP_AUTOSTART_SKIP;
	if (!entry->has_type)
		return POOP_AUTOSTART_LACKS_TYPE;
	if (!entry->is_application)
		return POOP_AUTOSTART_SKIP;
	if (entry->exec == NULL || entry->exec[0] == '\0')
		return POOP_AUTOSTART_LACKS_EXEC;
	return entry->terminal ? POOP_AUTOSTART_NEEDS_TERMINAL : POOP_AUTOSTART_RUN;
}
