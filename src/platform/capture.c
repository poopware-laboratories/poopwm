#include "poopwm/platform/capture.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_export_dmabuf_v1.h>
#include <wlr/types/wlr_ext_image_capture_source_v1.h>
#include <wlr/types/wlr_ext_image_copy_capture_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

enum { SOURCES_VERSION = 1, COPY_VERSION = 1 };

// Tells programs what they can take pictures of. Lives as long as manager.
struct sources {
	struct wl_listener request;
	struct wl_listener destroy;
};

static void handle_request(struct wl_listener *listener, void *data) {
	(void)listener;
	struct wlr_ext_output_image_capture_source_manager_v1_request_event *event =
		data;
	// Without memory, the program learns that there won't be any pictures.
	struct wlr_ext_image_capture_source_v1 *source =
		wlr_ext_image_capture_source_v1_create_with_raw_output(event->output);
	(void)wlr_ext_output_image_capture_source_manager_v1_request_accept(
		event, source);
}

static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct sources *sources = wl_container_of(listener, sources, destroy);
	wl_list_remove(&sources->request.link);
	wl_list_remove(&sources->destroy.link);
	free(sources);
}

static bool offer_monitors(struct wl_display *display) {
	struct wlr_ext_output_image_capture_source_manager_v1 *manager =
		wlr_ext_output_image_capture_source_manager_v1_create(
			display, SOURCES_VERSION);
	if (manager == NULL)
		return false;
	struct sources *sources = calloc(1, sizeof(*sources));
	if (sources == NULL)
		return false;
	sources->request.notify = handle_request;
	wl_signal_add(&manager->events.capture_request, &sources->request);
	sources->destroy.notify = handle_destroy;
	wl_signal_add(&manager->events.destroy, &sources->destroy);
	return true;
}

bool poop_capture_offer(struct wl_display *display) {
	return offer_monitors(display) &&
		wlr_ext_image_copy_capture_manager_v1_create(display, COPY_VERSION) !=
		NULL &&
		// The same for older programs. The second one leaves the picture in the
		// memory of the GPU.
		wlr_screencopy_manager_v1_create(display) != NULL &&
		wlr_export_dmabuf_manager_v1_create(display) != NULL;
}
