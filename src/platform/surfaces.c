#include "poopwm/platform/surfaces.h"

#include <wayland-protocols/color-management-v1-enum.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_color_representation_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum {
	COLOR_CODING_VERSION = 1,
	COLOR_SPACE_VERSION = 2,
	COMPOSITOR_VERSION = 6,
	DMABUF_VERSION = 5,
	FRACTIONAL_SCALE_VERSION = 1,
	PRESENTATION_VERSION = 2,
};

static bool offer_gpu(struct wl_display *display, struct wlr_renderer *renderer,
	struct wlr_scene *scene) {
	if (wlr_renderer_get_drm_fd(renderer) < 0 ||
		wlr_renderer_get_texture_formats(renderer, WLR_BUFFER_CAP_DMABUF) ==
			NULL)
		return true; // there is none
	struct wlr_linux_dmabuf_v1 *dmabuf =
		wlr_linux_dmabuf_v1_create_with_renderer(
			display, DMABUF_VERSION, renderer);
	if (dmabuf == NULL)
		return false;
	// Lets it tell apps how a monitor can show their picture as it is.
	wlr_scene_set_linux_dmabuf_v1(scene, dmabuf);
	return true;
}

// Lets apps say in which color space their pictures are. The scene converts
// them for each monitor, if the renderer can do that.
static bool offer_color_spaces(struct wl_display *display,
	struct wlr_renderer *renderer, struct wlr_scene *scene) {
	if (!renderer->features.input_color_transform)
		return true;
	static const enum wp_color_manager_v1_render_intent intents[] = {
		WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL,
	};
	struct wlr_color_manager_v1_options options = {
		.features = {.parametric = true,
			.set_mastering_display_primaries = true},
		.render_intents = intents,
		.render_intents_len = sizeof(intents) / sizeof(intents[0]),
	};
	enum wp_color_manager_v1_transfer_function *curves =
		wlr_color_manager_v1_transfer_function_list_from_renderer(
			renderer, &options.transfer_functions_len);
	enum wp_color_manager_v1_primaries *primaries =
		wlr_color_manager_v1_primaries_list_from_renderer(
			renderer, &options.primaries_len);
	options.transfer_functions = curves;
	options.primaries = primaries;
	struct wlr_color_manager_v1 *manager = NULL;
	if (curves != NULL && primaries != NULL)
		manager =
			wlr_color_manager_v1_create(display, COLOR_SPACE_VERSION, &options);
	free(curves);
	free(primaries);
	if (manager == NULL)
		return false;
	// Lets it tell apps what suits the monitor that they are on.
	wlr_scene_set_color_manager_v1(scene, manager);
	return true;
}

bool poop_surfaces_offer(struct wl_display *display,
	struct wlr_backend *backend, struct wlr_renderer *renderer,
	struct wlr_scene *scene) {
	return wlr_compositor_create(display, COMPOSITOR_VERSION, renderer) !=
		NULL &&
		wlr_subcompositor_create(display) != NULL &&
		wlr_renderer_init_wl_shm(renderer, display) &&
		offer_gpu(display, renderer, scene) &&
		offer_color_spaces(display, renderer, scene) &&
		wlr_color_representation_manager_v1_create_with_renderer(
			display, COLOR_CODING_VERSION, renderer) != NULL &&
		wlr_viewporter_create(display) != NULL &&
		wlr_fractional_scale_manager_v1_create(
			display, FRACTIONAL_SCALE_VERSION) != NULL &&
		wlr_single_pixel_buffer_manager_v1_create(display) != NULL &&
		wlr_alpha_modifier_v1_create(display) != NULL &&
		wlr_presentation_create(display, backend, PRESENTATION_VERSION) != NULL;
}

void poop_surfaces_tell_scale(struct wlr_surface *surface, double scale) {
	wlr_fractional_scale_v1_notify_scale(surface, scale);
	// For apps that know only whole numbers. They get shrunk.
	wlr_surface_set_preferred_buffer_scale(surface, (int32_t)ceil(scale));
}
