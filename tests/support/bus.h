// A message bus for tests. It only knows the services whose files a test puts
// in the folder with the name of the socket and ".d".
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_BUS_H
#define POOP_BUS_H

#include "process.h"

struct poop_test_bus {
	struct poop_process process;
	char address[256]; // for DBUS_SESSION_BUS_ADDRESS
};

// Starts one on the socket called name in our runtime directory.
// poop_process_stop_all ends it if the test doesn't.
struct poop_test_bus poop_test_bus_start(const char *name);
void poop_test_bus_stop(const struct poop_test_bus *bus);

#endif
