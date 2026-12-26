#ifndef POOPWM_PLATFORM_X11_SERVICE_H
#define POOPWM_PLATFORM_X11_SERVICE_H

#include "poopwm/core/announce.h"
#include "poopwm/core/service_restart.h"
#include "poopwm/platform/x11_socket.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

enum { POOP_X11_HELPER_SIZE = 4096 };

// The display for X11 apps, and our helper program behind it. The display stays
// the same for the whole session. The helper needs poopwm, so it ends with that
// and starts again.
struct poop_x11_service {
	struct poop_x11_socket socket;
	char helper[POOP_X11_HELPER_SIZE]; // the path of the program
	struct poop_announcement changes; // to our environment, for the helper
	struct poop_service_restart failures;
	int64_t due_ms; // when to start it, or POOP_NEVER
	pid_t pid; // or 0
	bool is_active; // poopwm runs
	bool is_outdated; // it belongs to a poopwm that has ended
};

// Finds the helper, which is next to the compositor. False if it is missing.
bool poop_x11_helper_find(const char *compositor, char *path, size_t size);

// Opens the display. If something is missing for that, it says so in one line,
// and everything below does nothing.
void poop_x11_service_open(
	struct poop_x11_service *service, const char *compositor);

// For DISPLAY, such as ":0", or NULL if there is none.
const char *poop_x11_service_display(const struct poop_x11_service *service);

// Call when poopwm is ready. The strings in changes have to stay valid.
void poop_x11_service_start(
	struct poop_x11_service *service, const struct poop_announcement *changes);

// Call when poopwm has ended, or nobody needs X11 apps any more.
void poop_x11_service_pause(struct poop_x11_service *service);

// When to call the second one, to start what has crashed.
int64_t poop_x11_service_deadline_ms(const struct poop_x11_service *service);
void poop_x11_service_process(struct poop_x11_service *service);

// Call for every child that has ended, with its status from waitpid().
void poop_x11_service_note_end(
	struct poop_x11_service *service, pid_t child, int status);

// Removes the display.
void poop_x11_service_close(struct poop_x11_service *service);

#endif
