#include "stage.h"

#include "devices.h"
#include "poop_test.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/platform/capture.h"
#include "poopwm/platform/decorations.h"
#include "poopwm/platform/gamma.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/surfaces.h"
#include "poopwm/platform/windows.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_damage_ring.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

#include <drm_fourcc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void handle_shortcut(void *data, enum poop_shortcut shortcut) {
	struct poop_stage *stage = data;
	if (!poop_windows_handle(stage->windows, shortcut))
		stage->unhandled = shortcut;
}

static void handle_click(void *data, double x, double y) {
	const struct poop_stage *stage = data;
	poop_windows_click(stage->windows, x, y);
}

static bool handle_grip(void *data, enum poop_grip grip, double x, double y) {
	const struct poop_stage *stage = data;
	return poop_windows_grip(stage->windows, grip, x, y);
}

void poop_stage_prepare(struct poop_stage *stage) {
	*stage = (struct poop_stage){0};
	stage->display = wl_display_create();
	assert_non_null(stage->display);
	stage->backend =
		wlr_headless_backend_create(wl_display_get_event_loop(stage->display));
	assert_non_null(stage->backend);
	stage->renderer = wlr_renderer_autocreate(stage->backend);
	assert_non_null(stage->renderer);
	stage->allocator =
		wlr_allocator_autocreate(stage->backend, stage->renderer);
	assert_non_null(stage->allocator);
	stage->layout = wlr_output_layout_create(stage->display);
	assert_non_null(stage->layout);
	stage->scene = wlr_scene_create();
	assert_non_null(stage->scene);
	stage->scene_layout =
		wlr_scene_attach_output_layout(stage->scene, stage->layout);
	assert_non_null(stage->scene_layout);
	assert_true(poop_surfaces_offer(
		stage->display, stage->backend, stage->renderer, stage->scene));
	assert_true(poop_capture_offer(stage->display));
	assert_true(poop_gamma_offer(stage->display, stage->scene));
	const struct poop_input_handler handler = {.shortcut = handle_shortcut,
		.click = handle_click,
		.grip = handle_grip,
		.data = stage};
	enum poop_error error = poop_input_create(&stage->input, stage->display,
		stage->backend, stage->layout, stage->scene, &handler);
	assert_int_equal(error, POOP_OK);
}

void poop_stage_open(struct poop_stage *stage) {
	poop_stage_prepare(stage);
	assert_true(poop_decorations_offer(stage->display));
	enum poop_error error = poop_windows_create(&stage->windows, stage->display,
		stage->scene, stage->layout, stage->input);
	assert_int_equal(error, POOP_OK);
	assert_non_null(stage->windows);
}

void poop_stage_close(struct poop_stage *stage) {
	poop_windows_destroy(stage->windows);
	poop_input_destroy(stage->input);
	poop_unplug_all();
	wlr_scene_node_destroy(&stage->scene->tree.node);
	wlr_output_layout_destroy(stage->layout);
	wlr_allocator_destroy(stage->allocator);
	wlr_renderer_destroy(stage->renderer);
	wlr_backend_destroy(stage->backend);
	wl_display_destroy(stage->display);
}

struct wlr_output *poop_stage_add_monitor(
	struct poop_stage *stage, int width, int height) {
	struct wlr_output *monitor = wlr_headless_add_output(
		stage->backend, (unsigned)width, (unsigned)height);
	assert_non_null(monitor);
	assert_true(
		wlr_output_init_render(monitor, stage->allocator, stage->renderer));
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
	struct wlr_output_layout_output *place =
		wlr_output_layout_add_auto(stage->layout, monitor);
	assert_non_null(place);
	struct wlr_scene_output *scene_output =
		wlr_scene_output_create(stage->scene, monitor);
	assert_non_null(scene_output);
	wlr_scene_output_layout_add_output(
		stage->scene_layout, place, scene_output);
	return monitor;
}

void poop_stage_resize_monitor(
	struct wlr_output *monitor, int width, int height) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_custom_mode(&state, width, height, 0);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
}

void poop_stage_scale_monitor(struct wlr_output *monitor, float scale) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, scale);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
}

void poop_stage_draw(struct poop_stage *stage) {
	struct timespec now;
	assert_int_equal(clock_gettime(CLOCK_MONOTONIC, &now), 0);
	struct wlr_scene_output *output = NULL;
	wl_list_for_each(output, &stage->scene->outputs, link) {
		if (!output->output->enabled)
			continue;
		assert_true(wlr_scene_output_commit(output, NULL));
		wlr_scene_output_send_frame_done(output, &now);
	}
	poop_input_look_again(stage->input);
}

// The pixels of a buffer, without gaps between the rows. The caller frees them.
static uint32_t *read_pixels(
	const struct poop_stage *stage, struct wlr_buffer *buffer) {
	size_t width = (size_t)buffer->width;
	size_t height = (size_t)buffer->height;
	uint32_t *pixels = calloc(width * height, sizeof(*pixels));
	assert_non_null(pixels);
	void *data = NULL;
	uint32_t format = 0;
	size_t stride = 0;
	if (wlr_buffer_begin_data_ptr_access(
			buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &format, &stride)) {
		for (size_t y = 0; y < height; y++)
			memcpy(pixels + y * width, (const char *)data + y * stride,
				width * sizeof(*pixels));
		wlr_buffer_end_data_ptr_access(buffer);
		return pixels;
	}
	// Vulkan may keep it where only a GPU looks.
	struct wlr_texture *texture =
		wlr_texture_from_buffer(stage->renderer, buffer);
	assert_non_null(texture);
	const struct wlr_texture_read_pixels_options options = {
		.data = pixels,
		// NOLINTNEXTLINE(bugprone-signed-bitwise): a macro of libdrm
		.format = DRM_FORMAT_XRGB8888,
		.stride = (uint32_t)(width * sizeof(*pixels)),
	};
	assert_true(wlr_texture_read_pixels(texture, &options));
	wlr_texture_destroy(texture);
	return pixels;
}

uint32_t *poop_stage_look(
	struct poop_stage *stage, struct wlr_output *monitor) {
	struct wlr_scene_output *output =
		wlr_scene_get_scene_output(stage->scene, monitor);
	assert_non_null(output);
	// Otherwise, there is no picture if nothing has changed.
	wlr_damage_ring_add_whole(&output->damage_ring);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	assert_true(wlr_scene_output_build_state(output, &state, NULL));
	assert_non_null(state.buffer);
	uint32_t *pixels = read_pixels(stage, state.buffer);
	// The monitor may show a part of an app's buffer directly, at this place.
	// Otherwise, both are empty, and mean all of it. The rest is black.
	const struct wlr_buffer *buffer = state.buffer;
	struct wlr_fbox part = state.buffer_src_box;
	if (wlr_fbox_empty(&part))
		part = (struct wlr_fbox){0, 0, buffer->width, buffer->height};
	struct wlr_box box = state.buffer_dst_box;
	if (wlr_box_empty(&box))
		box = (struct wlr_box){0, 0, (int)part.width, (int)part.height};
	uint32_t *copy =
		calloc((size_t)monitor->width * (size_t)monitor->height, sizeof(*copy));
	assert_non_null(copy);
	uint32_t *next = copy;
	for (int y = 0; y < monitor->height; y++) {
		for (int x = 0; x < monitor->width; x++, next++) {
			if (!wlr_box_contains_point(&box, x, y))
				continue;
			double column = part.x + (x - box.x + 0.5) * part.width / box.width;
			double row = part.y + (y - box.y + 0.5) * part.height / box.height;
			*next =
				pixels[(size_t)row * (size_t)buffer->width + (size_t)column];
		}
	}
	free(pixels);
	wlr_output_state_finish(&state);
	return copy;
}

uint32_t poop_stage_color(
	struct poop_stage *stage, struct wlr_output *monitor, int x, int y) {
	assert_int_in_range(x, 0, monitor->width - 1);
	assert_int_in_range(y, 0, monitor->height - 1);
	uint32_t *pixels = poop_stage_look(stage, monitor);
	uint32_t color = pixels[(size_t)y * (size_t)monitor->width + (size_t)x];
	free(pixels);
	return color & 0xffffffU;
}

int poop_stage_cursor_width(const struct wlr_output *monitor) {
	assert_int_equal(wl_list_length(&monitor->cursors), 1);
	const struct wlr_output_cursor *cursor =
		wl_container_of(monitor->cursors.next, cursor, link);
	return cursor->enabled && cursor->visible ? (int)cursor->width : 0;
}
