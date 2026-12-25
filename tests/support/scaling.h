// Pictures in any size, and cursors from the theme, for the apps in tests.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_SCALING_H
#define POOP_SCALING_H

#include <stdint.h>

struct poop_app;
struct poop_app_window;
struct wl_registry;
struct wl_surface;
struct wp_cursor_shape_device_v1;
struct wp_cursor_shape_manager_v1;
struct wp_fractional_scale_manager_v1;
struct wp_fractional_scale_v1;
struct wp_viewport;
struct wp_viewporter;

enum { POOP_SCALE_ONE = 120 }; // the protocol counts in such parts

struct poop_scaling {
	struct wp_viewporter *viewporter;
	struct wp_fractional_scale_manager_v1 *scales;
	struct wp_cursor_shape_manager_v1 *shapes;
	struct wp_cursor_shape_device_v1 *shape; // or NULL
};

struct poop_window_scaling {
	struct wp_viewport *viewport; // or NULL
	struct wp_fractional_scale_v1 *watch; // or NULL
	int scale; // how large to draw, in parts of POOP_SCALE_ONE, or 0
	int first_scale; // the same when the first picture was drawn
	int whole_scale; // the same for apps that know only whole numbers, or 0
};

// Connects it to a protocol, if it is one of these.
void poop_scaling_bind(struct poop_scaling *scaling,
	struct wl_registry *registry, uint32_t name, const char *interface);

void poop_scaling_finish(struct poop_scaling *scaling);

// Finds out how large to draw a surface.
void poop_scaling_watch(struct poop_scaling *scaling,
	struct poop_window_scaling *window, struct wl_surface *surface);

void poop_scaling_forget(struct poop_window_scaling *window);

// Draws columns of one pixel, in turn in the color of the window and in black.
// The picture has a size of its own, and is shown in that of the window.
void poop_app_draw_columns(struct poop_app_window *window, int width,
	int height, int picture_width, int picture_height);

// Shows only a part of such a picture, in the size of the window.
void poop_app_crop(
	struct poop_app_window *window, int x, int y, int width, int height);

// Asks for a cursor from the theme.
void poop_app_choose_cursor(struct poop_app *app, uint32_t shape);

#endif
