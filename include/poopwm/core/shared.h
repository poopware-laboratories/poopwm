#ifndef POOPWM_CORE_SHARED_H
#define POOPWM_CORE_SHARED_H

#include <stdbool.h>

// A user has one message bus and one systemd, however many sessions run. Signs
// that another session uses them too:
struct poop_shared_facts {
	bool inside_another; // we run in a window of it
	bool display_answers; // another Wayland socket has a compositor behind it
	bool graphical_session_active; // systemd's graphical-session.target
};

// Whether we may put our variables and services there. Otherwise the apps of
// the other session would open in ours.
bool poop_shared_is_ours(const struct poop_shared_facts *facts);

#endif
