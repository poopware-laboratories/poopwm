// A folder with everything that a session needs for X11 apps: stand-ins for
// poopwm-x11 and Xwayland, a link to a compositor, and room for the sockets.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_X11_HOME_H
#define POOP_X11_HOME_H

#include <stdbool.h>

struct poop_x11_home {
	char folder[80];
	char compositor[96]; // the path of the link
};

// Makes the folder the only one in PATH, and tells the session about it. The
// helper notes "helper start" with its number and arguments, see services.h,
// and "helper end" if somebody asks it to end, or a moment after the compositor
// has noted "ended". With FAKE_HELPER=stubborn, it doesn't notice the latter,
// and with FAKE_HELPER=crash, it is killed at once.
void poop_x11_home_create(struct poop_x11_home *home, const char *compositor);

// Removes a program from it.
void poop_x11_home_forget(const struct poop_x11_home *home, const char *name);

// Whether an X11 app could connect to this display, such as "X0".
bool poop_x11_home_answers(const struct poop_x11_home *home, const char *name);

void poop_x11_home_destroy(const struct poop_x11_home *home);

#endif
