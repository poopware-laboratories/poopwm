#ifndef POOPWM_PLATFORM_MONITOR_H
#define POOPWM_PLATFORM_MONITOR_H

#include <stdbool.h>

struct wlr_output;
struct wlr_scene_output;

// How a monitor goes from one picture to the next.
enum poop_pace {
	POOP_PACE_STEADY, // at a fixed rate
	POOP_PACE_VARYING, // it waits for each new picture
	POOP_PACE_TEARING, // and doesn't even finish the last one before it
};

// Switches a new monitor on, with the best of its modes that works, and with 10
// bits for each color if that works too. It needs a renderer. False if no mode
// works, or without memory.
bool poop_monitor_switch_on(struct wlr_output *output);

// Shows what has changed in the scene, if anything has. What the monitor can't
// do, or refuses, it leaves out of pace. False if the picture can't be shown.
bool poop_monitor_draw(
	struct wlr_scene_output *scene_output, enum poop_pace pace);

#endif
