#ifndef POOPWM_PLATFORM_IDLE_H
#define POOPWM_PLATFORM_IDLE_H

struct wl_display;
struct wlr_input_device;
struct wlr_output_layout;
struct wlr_scene;
struct wlr_seat;

// Whether somebody is there. Programs such as swayidle ask for it, to lock the
// screen or switch it off. Apps can prevent that while they show a video.
struct poop_idle;

// Offers both to apps. A video counts only while it can be seen in scene, on a
// monitor in layout. Programs can also switch these monitors off, see power.h.
// NULL without memory.
struct poop_idle *poop_idle_create(struct wl_display *display,
	struct wlr_seat *seat, struct wlr_output_layout *layout,
	struct wlr_scene *scene);

// From now on, somebody is there whenever this device is used. Others than
// keyboards and pointers are ignored.
void poop_idle_watch(struct poop_idle *idle, struct wlr_input_device *device);

// Call this when a video may have been covered, or can be seen again.
void poop_idle_look_again(struct poop_idle *idle);

// Call this before the seat, the layout and the scene are destroyed. NULL is
// allowed.
void poop_idle_destroy(struct poop_idle *idle);

#endif
