#ifndef POOPWM_CORE_EXEC_LINE_H
#define POOPWM_CORE_EXEC_LINE_H

#include "poopwm/core/error.h"

struct poop_desktop_entry;

// Splits the Exec line of an entry into arguments, and fills in its field
// codes. file is where the entry comes from. No shell reads the line, so ";" or
// "$(x)" have no meaning. Fails with POOP_ERR_DESKTOP_ENTRY if it makes no
// sense.
//
// argv ends with NULL. Free it with free(), which includes its strings.
enum poop_error poop_exec_line_split(
	const struct poop_desktop_entry *entry, const char *file, char ***argv);

#endif
