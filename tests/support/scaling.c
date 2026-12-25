#include "scaling.h"

#include "app.h"
#include "poop_test.h"

#include <wayland-client-protocol.h>
#include <wayland-util.h>

#include <cursor-shape-v1-client-protocol.h>
#include <fractional-scale-v1-client-protocol.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <viewporter-client-protocol.h>

static void handle_scale(
	void *data, struct wp_fractional_scale_v1 *watch, uint32_t scale) {
	(void)watch;
	struct poop_window_scaling *window = data;
	window->scale = (int)scale;
}

static const struct wp_fractional_scale_v1_listener scale_listener = {
	.preferred_scale = handle_scale,
};

static void ignore_monitor(
	void *data, struct wl_surface *surface, struct wl_output *output) {
	(void)data;
	(void)surface;
	(void)output;
}

static void handle_whole_scale(
	void *data, struct wl_surface *surface, int32_t scale) {
	(void)surface;
	struct poop_window_scaling *window = data;
	window->whole_scale = scale;
}

static void ignore_transform(
	void *data, struct wl_surface *surface, uint32_t transform) {
	(void)data;
	(void)surface;
	(void)transform;
}

static const struct wl_surface_listener surface_listener = {
	.enter = ignore_monitor,
	.leave = ignore_monitor,
	.preferred_buffer_scale = handle_whole_scale,
	.preferred_buffer_transform = ignore_transform,
};

void poop_scaling_bind(struct poop_scaling *scaling,
	struct wl_registry *registry, uint32_t name, const char *interface) {
	if (strcmp(interface, "wp_viewporter") == 0)
		scaling->viewporter =
			wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
	if (strcmp(interface, "wp_fractional_scale_manager_v1") == 0)
		scaling->scales = wl_registry_bind(
			registry, name, &wp_fractional_scale_manager_v1_interface, 1);
	if (strcmp(interface, "wp_cursor_shape_manager_v1") == 0)
		scaling->shapes = wl_registry_bind(
			registry, name, &wp_cursor_shape_manager_v1_interface, 1);
}

void poop_scaling_finish(struct poop_scaling *scaling) {
	if (scaling->shape != NULL)
		wp_cursor_shape_device_v1_destroy(scaling->shape);
	if (scaling->shapes != NULL)
		wp_cursor_shape_manager_v1_destroy(scaling->shapes);
	if (scaling->scales != NULL)
		wp_fractional_scale_manager_v1_destroy(scaling->scales);
	if (scaling->viewporter != NULL)
		wp_viewporter_destroy(scaling->viewporter);
	*scaling = (struct poop_scaling){0};
}

void poop_scaling_watch(struct poop_scaling *scaling,
	struct poop_window_scaling *window, struct wl_surface *surface) {
	(void)wl_surface_add_listener(surface, &surface_listener, window);
	if (scaling->scales == NULL)
		return;
	window->watch = wp_fractional_scale_manager_v1_get_fractional_scale(
		scaling->scales, surface);
	assert_non_null(window->watch);
	(void)wp_fractional_scale_v1_add_listener(
		window->watch, &scale_listener, window);
}

void poop_scaling_forget(struct poop_window_scaling *window) {
	if (window->viewport != NULL)
		wp_viewport_destroy(window->viewport);
	if (window->watch != NULL)
		wp_fractional_scale_v1_destroy(window->watch);
	*window = (struct poop_window_scaling){0};
}

void poop_app_draw_columns(struct poop_app_window *window, int width,
	int height, int picture_width, int picture_height) {
	struct poop_window_scaling *scaling = &window->scaling;
	assert_non_null(window->app->scaling.viewporter);
	if (scaling->viewport == NULL)
		scaling->viewport = wp_viewporter_get_viewport(
			window->app->scaling.viewporter, window->surface);
	assert_non_null(scaling->viewport);
	wp_viewport_set_destination(scaling->viewport, width, height);
	poop_app_show_picture(window,
		poop_app_paint_columns(
			window->app, picture_width, picture_height, window->color));
}

void poop_app_crop(
	struct poop_app_window *window, int x, int y, int width, int height) {
	assert_non_null(window->scaling.viewport);
	wp_viewport_set_source(window->scaling.viewport, wl_fixed_from_int(x),
		wl_fixed_from_int(y), wl_fixed_from_int(width),
		wl_fixed_from_int(height));
	wl_surface_commit(window->surface);
	poop_app_sync(window->app);
}

void poop_app_choose_cursor(struct poop_app *app, uint32_t shape) {
	struct poop_scaling *scaling = &app->scaling;
	assert_non_null(scaling->shapes);
	assert_non_null(app->pointer);
	if (scaling->shape == NULL)
		scaling->shape = wp_cursor_shape_manager_v1_get_pointer(
			scaling->shapes, app->pointer);
	assert_non_null(scaling->shape);
	wp_cursor_shape_device_v1_set_shape(scaling->shape, app->serial, shape);
	poop_app_sync(app);
}
