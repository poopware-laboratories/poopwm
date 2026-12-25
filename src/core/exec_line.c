#include "poopwm/core/exec_line.h"

#include "poopwm/core/error.h"

#include <stddef.h>

enum poop_error poop_exec_line_split(
	const struct poop_desktop_entry *entry, const char *file, char ***argv) {
	(void)entry;
	(void)file;
	*argv = NULL;
	return POOP_ERR_MEMORY;
}
