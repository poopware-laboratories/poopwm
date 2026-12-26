#ifndef POOPWM_X11_MANAGER_H
#define POOPWM_X11_MANAGER_H

#include <stdbool.h>

struct poop_clipboard_access;
struct poop_manager;
struct poopwm_x11_server_v1;

// Becomes the window manager of the X server at the other end of fd, and takes
// that. Waits until the server is ready, which lets apps in only then. Tells
// poopwm about its windows, and connects the two clipboards. NULL if the server
// isn't there, or if there is no memory.
struct poop_manager *poop_manager_create(int fd,
	struct poopwm_x11_server_v1 *server,
	const struct poop_clipboard_access *access);

// Before the server for poopwm is destroyed.
void poop_manager_destroy(struct poop_manager *manager);

// Readable when there is something to do.
int poop_manager_fd(const struct poop_manager *manager);

// Handles whatever has arrived, and sends whatever is waiting. False if the X
// server is gone.
bool poop_manager_work(struct poop_manager *manager);

#endif
