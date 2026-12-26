#ifndef POOPWM_PLATFORM_MONITOR_H
#define POOPWM_PLATFORM_MONITOR_H

#include <stdbool.h>

struct wlr_output;

// Switches a new monitor on, with the best of its modes that works. It needs a
// renderer. False if no mode works, or without memory.
bool poop_monitor_switch_on(struct wlr_output *output);

#endif
