#include "desktop.h"

#include "bus.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"

#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct poop_desktop poop_desktop_start(void) {
	poop_process_stop_all();
	struct sockaddr_un neighbor = poop_socket_address(POOP_NEIGHBOR);
	(void)unlink(neighbor.sun_path);
	struct poop_desktop desktop = {.bus = poop_test_bus_start("bus")};
	setenv("DBUS_SESSION_BUS_ADDRESS", desktop.bus.address, 1);
	desktop.systemd = poop_services_start(POOP_SYSTEMD);
	return desktop;
}

void poop_desktop_stop(const struct poop_desktop *desktop) {
	poop_services_stop(&desktop->systemd);
	poop_test_bus_stop(&desktop->bus);
}

int poop_neighbor_start(const struct sockaddr_un *address) {
	int listener = socket(AF_UNIX, SOCK_STREAM, 0);
	if (listener < 0)
		fail_msg("no socket");
	assert_int_equal(
		bind(listener, (const struct sockaddr *)address, sizeof(*address)), 0);
	assert_int_equal(listen(listener, 1), 0);
	return listener;
}
