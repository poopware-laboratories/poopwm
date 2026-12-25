#ifndef POOPWM_CORE_OPTIONS_H
#define POOPWM_CORE_OPTIONS_H

#include <stdbool.h>

// The command line of poopwm.
struct poop_options {
	bool version; // print the version and exit
	bool safe; // software rendering and nothing optional
	int socket_fd; // bound Wayland socket to use, or -1
	int ready_fd; // where to announce readiness, or -1
	int parent_fd; // pipe that ends when the session does, or -1
	int launch_fd; // where to ask for apps to be started, or -1
};

// Fills in out. On failure, returns false and points *bad at the argument that
// made no sense. File descriptors 0 to 2 are refused: they are the standard
// streams. No two may be equal.
bool poop_options_parse(
	int argc, char *const argv[], struct poop_options *out, const char **bad);

// The command line of poopwm-session.
struct poop_session_options {
	bool version; // print the version and exit
	bool check; // say what works on this system and exit
	const char *compositor; // path to poopwm, or NULL for the installed one
	int ready_timeout_s; // how long poopwm may take to start
};

// Like poop_options_parse. The path has to contain a slash: nothing is
// searched. "check" may only come first, as the name of a command.
bool poop_session_options_parse(int argc, char *const argv[],
	struct poop_session_options *out, const char **bad);

#endif
