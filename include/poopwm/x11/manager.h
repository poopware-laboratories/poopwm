#ifndef POOPWM_X11_MANAGER_H
#define POOPWM_X11_MANAGER_H

#include <stdbool.h>

struct poop_manager;

// Becomes the window manager of the X server at the other end of fd, and takes
// that. Waits until the server is ready, which lets apps in only then. NULL if
// it isn't, or if there is no memory.
struct poop_manager *poop_manager_create(int fd);

void poop_manager_destroy(struct poop_manager *manager);

// Readable when there is something to do.
int poop_manager_fd(const struct poop_manager *manager);

// Handles whatever has arrived, and sends whatever is waiting. False if the
// server is gone.
bool poop_manager_work(struct poop_manager *manager);

#endif
