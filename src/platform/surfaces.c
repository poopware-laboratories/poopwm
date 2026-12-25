#include "poopwm/platform/surfaces.h"

#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_subcompositor.h>

#include <stdbool.h>
#include <stddef.h>

enum {
	COMPOSITOR_VERSION = 6,
	DMABUF_VERSION = 5,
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

bool poop_surfaces_offer(struct wl_display *display,
	struct wlr_renderer *renderer, struct wlr_scene *scene) {
	return wlr_compositor_create(display, COMPOSITOR_VERSION, renderer) !=
		NULL &&
		wlr_subcompositor_create(display) != NULL &&
		wlr_renderer_init_wl_shm(renderer, display) &&
		offer_gpu(display, renderer, scene);
}
