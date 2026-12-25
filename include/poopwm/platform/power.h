#ifndef POOPWM_PLATFORM_POWER_H
#define POOPWM_PLATFORM_POWER_H

struct wl_display;
struct wlr_output_layout;

// Which monitors are on.
struct poop_power;

// Lets programs such as swayidle switch the monitors in layout off, and on
// again. Apps in a sandbox don't get to see this. Calls changed with data after
// each change. NULL without memory.
struct poop_power *poop_power_create(struct wl_display *display,
	struct wlr_output_layout *layout, void (*changed)(void *data), void *data);

// Call this when somebody wants to see something. If all monitors are off,
// switches them on, because the program that should do it may have crashed.
void poop_power_wake(struct poop_power *power);

// Call this before the display and the layout are destroyed. NULL is allowed.
void poop_power_destroy(struct poop_power *power);

#endif
