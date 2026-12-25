// A message bus with a stand-in for systemd on it, as a session finds them.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_DESKTOP_H
#define POOP_DESKTOP_H

#include "bus.h"
#include "process.h"

#include <sys/un.h>

struct poop_desktop {
	struct poop_test_bus bus;
	struct poop_process systemd;
};

// Sets DBUS_SESSION_BUS_ADDRESS. Also ends what an earlier test left, because
// it would count as another session.
struct poop_desktop poop_desktop_start(void);
void poop_desktop_stop(const struct poop_desktop *desktop);

#define POOP_NEIGHBOR "wayland-7"

// A compositor that runs next to the session, or at least a socket that
// answers. Close the result to end it.
int poop_neighbor_start(const struct sockaddr_un *address);

#endif
