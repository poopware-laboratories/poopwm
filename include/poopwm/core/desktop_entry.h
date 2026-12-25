#ifndef POOPWM_CORE_DESKTOP_ENTRY_H
#define POOPWM_CORE_DESKTOP_ENTRY_H

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>

// What a .desktop file says about starting its program. Strings that it doesn't
// have are NULL. Their escapes are resolved, but exec still has its quotes and
// field codes.
struct poop_desktop_entry {
	char *name; // not the translated ones
	char *icon;
	char *exec;
	char *try_exec;
	char *path; // to run it in
	char *only_show_in;
	char *not_show_in;
	bool hidden; // the user has deleted it
	bool terminal;
	bool has_type;
	bool is_application;
};

// Reads the contents of a file. Fails with POOP_ERR_DESKTOP_ENTRY if it is no
// desktop entry, or larger than any real one.
enum poop_error poop_desktop_entry_parse(
	const char *text, size_t length, struct poop_desktop_entry **out);
void poop_desktop_entry_destroy(struct poop_desktop_entry *entry);

#endif
