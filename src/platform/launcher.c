#include "poopwm/platform/launcher.h"

#include <stdbool.h>
#include <stddef.h>

bool poop_launcher_open(int ends[2]) {
	ends[0] = -1;
	ends[1] = -1;
	return false;
}

bool poop_launcher_send(int fd, const char *const argv[]) {
	(void)fd;
	(void)argv;
	return false;
}

enum poop_launcher_answer poop_launcher_receive(
	int fd, struct poop_launcher_request *request) {
	(void)fd;
	request->argv[0] = NULL;
	return POOP_LAUNCHER_NOTHING;
}
