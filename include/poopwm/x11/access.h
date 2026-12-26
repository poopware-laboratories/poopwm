#ifndef POOPWM_X11_ACCESS_H
#define POOPWM_X11_ACCESS_H

struct ext_data_control_manager_v1;
struct wl_compositor;
struct wl_data_device_manager;
struct wl_display;
struct wl_event_loop;
struct wl_seat;

// What the parts of the helper need besides the X server. Any of what poopwm
// offers can be NULL.
struct poop_access {
	struct wl_event_loop *loop;
	struct wl_display *poopwm;
	struct wl_seat *seat;
	struct wl_compositor *compositor;
	struct wl_data_device_manager *drags;
	struct ext_data_control_manager_v1 *clipboards;
};

#endif
