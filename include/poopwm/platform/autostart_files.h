#ifndef POOPWM_PLATFORM_AUTOSTART_FILES_H
#define POOPWM_PLATFORM_AUTOSTART_FILES_H

#include "poopwm/core/error.h"

#include <stddef.h>

struct poop_autostart_app {
	char *file; // the name of its entry
	char **argv;
	char *directory; // to run it in, or NULL
};

// Finds the autostart entries of the user and the system that fit this session,
// in the order of their names. Of files with the same name, the user's counts.
// Prints a line for each entry that can't be used.
enum poop_error poop_autostart_files_read(
	struct poop_autostart_app **apps, size_t *count);
void poop_autostart_files_destroy(
	struct poop_autostart_app *apps, size_t count);

#endif
