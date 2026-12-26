// What X11 apps call the formats of something that was copied. Text has names
// of its own there, and everything else has the MIME types that all apps use.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOPWM_CORE_X11_FORMATS_H
#define POOPWM_CORE_X11_FORMATS_H

#include <stdbool.h>
#include <stddef.h>

// The names under which X11 apps find all these MIME types, each only once.
// Returns how many there are, at most size. count + 1 is always enough.
size_t poop_x11_format_names(
	const char *const *types, size_t count, const char **names, size_t size);

// Which of the MIME types to ask for if an X11 app wants the format with this
// name. False if none of them fits.
bool poop_x11_format_pick(
	const char *name, const char *const *types, size_t count, size_t *pick);

// A format of something that an X11 app offers, for other apps.
struct poop_x11_format {
	const char *type; // MIME
	size_t name; // which of the app's names stands for it
};

// The MIME types of what an X11 app offers under these names, each only once.
// Some names are no format, such as TARGETS, which asks for the list of them.
// Text comes from UTF8_STRING if that is there, because some apps write it
// differently for the MIME types.
// Returns how many there are, at most size. count + 2 is always enough.
size_t poop_x11_format_types(const char *const *names, size_t count,
	struct poop_x11_format *formats, size_t size);

#endif
