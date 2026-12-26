#ifndef POOPWM_X11_NAMES_H
#define POOPWM_X11_NAMES_H

#include <stdbool.h>
#include <stddef.h>

enum { POOP_MAX_NAMES = 128 }; // of one thing. Office programs have about 30

// In which formats an app offers something.
struct poop_names {
	char *all[POOP_MAX_NAMES];
	size_t count;
};

// Says whether there was room and memory for it. One that is much too long is
// left out, too.
bool poop_names_add(struct poop_names *names, const char *name, size_t length);

void poop_names_clear(struct poop_names *names);

const char *const *poop_names_view(const struct poop_names *names);

#endif
