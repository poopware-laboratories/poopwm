#ifndef POOPWM_CORE_OPTIONS_H
#define POOPWM_CORE_OPTIONS_H

#include <stdbool.h>

// The command line of poopwm.
struct poop_options {
	bool version; // print the version and exit
	bool safe; // software rendering and nothing optional
	int socket_fd; // bound Wayland socket to use, or -1
	int ready_fd; // where to announce readiness, or -1
};

// Fills in out. On failure, returns false and points *bad at the argument that
// made no sense. File descriptors 0 to 2 are refused: they are the standard
// streams. The two may not be equal.
bool poop_options_parse(
	int argc, char *const argv[], struct poop_options *out, const char **bad);

#endif
