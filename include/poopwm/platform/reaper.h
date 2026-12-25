#ifndef POOPWM_PLATFORM_REAPER_H
#define POOPWM_PLATFORM_REAPER_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// Makes us the new parent of every descendant that loses its own, so that none
// gets away. Returns whether that works here.
bool poop_reaper_enter(void);

// Our children, up to max of them. Their ids stay valid until we wait for them.
size_t poop_reaper_children(pid_t *children, size_t max);

#endif
