#ifndef POOPWM_PLATFORM_MONITOR_H
#define POOPWM_PLATFORM_MONITOR_H

#include <stdbool.h>

struct wlr_output;
struct wlr_scene_output;

// Switches a new monitor on, with the best of its modes that works, and with 10
// bits for each color if that works too. It needs a renderer. False if no mode
// works, or without memory.
bool poop_monitor_switch_on(struct wlr_output *output);

// Shows what has changed in the scene, if anything has. If may_vary, the
// monitor waits for each new picture from then on, instead of taking the last
// one at a fixed rate. If it can't do that, or refuses, the rate stays fixed.
// False if the picture can't be shown.
bool poop_monitor_draw(struct wlr_scene_output *scene_output, bool may_vary);

#endif
