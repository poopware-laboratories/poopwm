#ifndef POOPWM_CORE_CHECK_H
#define POOPWM_CORE_CHECK_H

#include "poopwm/core/error.h"

#include <stdbool.h>

// What poopwm-session check has found out about this system.
struct poop_check_facts {
	enum poop_error runtime_dir; // what is wrong with it, or POOP_OK
	bool has_compositor; // the poopwm program
	bool has_screen; // poopwm would start here, see host.h
	bool inside_another; // session, in a window of it
	bool has_neighbor; // another session that shares the bus and systemd
	enum {
		POOP_CHECK_NO_BUS,
		POOP_CHECK_DEAD_BUS, // its address leads nowhere
		POOP_CHECK_CAN_START_BUS,
		POOP_CHECK_HAS_BUS,
	} bus;
	enum {
		POOP_CHECK_NO_SYSTEMD,
		POOP_CHECK_SILENT_SYSTEMD,
		POOP_CHECK_NO_UNITS, // it doesn't know ours
		POOP_CHECK_HAS_UNITS,
	} systemd;
	enum {
		POOP_CHECK_NO_PRIORITY,
		POOP_CHECK_RTKIT,
		POOP_CHECK_OWN_LIMIT,
	} priority;
	bool has_terminal;
	enum {
		POOP_CHECK_NO_X11_HELPER, // the poopwm-x11 program
		POOP_CHECK_NO_XWAYLAND,
		POOP_CHECK_HAS_X11,
	} x11;
};

enum poop_check_level {
	POOP_CHECK_GOOD,
	POOP_CHECK_GAP, // something will not work
	POOP_CHECK_FATAL, // no session can start
};

struct poop_check_line {
	enum poop_check_level level;
	const char *subject;
	const char *text; // what was found, and for a gap what it means
};

enum { POOP_CHECK_LINES = 9 };

// Fills in all lines, always in the same order. Returns whether a session can
// start.
bool poop_check_describe(const struct poop_check_facts *facts,
	struct poop_check_line lines[POOP_CHECK_LINES]);

// The word for a level. It has to say everything: not everybody sees colors.
const char *poop_check_level_name(enum poop_check_level level);

#endif
