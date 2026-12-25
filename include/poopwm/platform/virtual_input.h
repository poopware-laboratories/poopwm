#ifndef POOPWM_PLATFORM_VIRTUAL_INPUT_H
#define POOPWM_PLATFORM_VIRTUAL_INPUT_H

struct poop_idle;
struct poop_keyboards;
struct poop_pointers;
struct wl_display;

// Keyboards and mice that exist only in a program, which types and clicks for
// the user: for example wtype, the keyboard on a touchscreen, or remote
// control.
struct poop_virtual_input;

// Lets programs create them. What they do counts as if the user did it. Returns
// NULL if there is no memory.
struct poop_virtual_input *poop_virtual_input_create(struct wl_display *display,
	struct poop_idle *idle, struct poop_keyboards *keyboards,
	struct poop_pointers *pointers);

// Call this before what it was created with is destroyed. NULL is allowed.
void poop_virtual_input_destroy(struct poop_virtual_input *input);

#endif
