// Which mode a monitor gets when it is plugged in, and when its refresh rate
// varies.
#include "poopwm/platform/monitor.h"

#include "poop_test.h"
#include "screen.h"
#include "stage.h"

#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/config.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

#include <drm.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static struct poop_stage stage;
static struct poop_screen screen;
static struct wlr_output_mode *slow;
static struct wlr_output_mode *fast;
static struct wlr_output_mode *small;
static bool has_no_memory;
#if WLR_HAS_DRM_BACKEND
static bool is_real; // as far as poopwm knows
static bool can_driver_tear;
#endif

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	return has_no_memory ? NULL : __real_calloc(count, size);
}

#if WLR_HAS_DRM_BACKEND
bool __wrap_wlr_output_is_drm(const struct wlr_output *output);
bool __wrap_wlr_output_is_drm(const struct wlr_output *output) {
	(void)output;
	return is_real;
}

int __wrap_drmGetCap(int gpu, uint64_t capability, uint64_t *value);
int __wrap_drmGetCap(int gpu, uint64_t capability, uint64_t *value) {
	(void)gpu;
	assert_int_equal(capability, DRM_CAP_ATOMIC_ASYNC_PAGE_FLIP);
	*value = can_driver_tear;
	return 0;
}
#endif
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void plug_in(void) {
	poop_stage_prepare(&stage);
	poop_screen_init(
		&screen, stage.backend, wl_display_get_event_loop(stage.display));
	slow = poop_screen_add_mode(&screen, 640, 360, 60000);
	slow->preferred = true;
	fast = poop_screen_add_mode(&screen, 640, 360, 180000);
	small = poop_screen_add_mode(&screen, 320, 180, 50000);
	assert_true(wlr_output_init_render(
		&screen.output, stage.allocator, stage.renderer));
}

static void unplug(void) {
	wlr_output_destroy(&screen.output);
	poop_stage_close(&stage);
}

POOP_TEST(monitor_switch_on, normal, it_is_as_fast_as_it_can_be) {
	plug_in();
	assert_true(poop_monitor_switch_on(&screen.output));
	assert_true(screen.output.enabled);
	assert_ptr_equal(screen.output.current_mode, fast);
	assert_int_equal(screen.refusals, 0);
	unplug();
}

POOP_TEST(monitor_switch_on, edge, a_poor_cable_makes_it_slower) {
	plug_in();
	screen.limit = 60000;
	assert_true(poop_monitor_switch_on(&screen.output));
	assert_ptr_equal(screen.output.current_mode, slow);
	unplug();
	plug_in();
	screen.limit = 50000;
	assert_true(poop_monitor_switch_on(&screen.output));
	assert_ptr_equal(screen.output.current_mode, small);
	unplug();
}

// A window in another desktop is such a monitor.
POOP_TEST(monitor_switch_on, edge, one_without_modes_keeps_its_size) {
	plug_in();
	struct wlr_output *window =
		wlr_headless_add_output(stage.backend, 300, 200);
	assert_non_null(window);
	assert_true(
		wlr_output_init_render(window, stage.allocator, stage.renderer));
	assert_true(poop_monitor_switch_on(window));
	assert_true(window->enabled);
	assert_int_equal(window->width, 300);
	assert_int_equal(window->height, 200);
	unplug();
}

POOP_TEST(monitor_switch_on, failure, it_stays_off_if_nothing_works) {
	plug_in();
	screen.limit = 0;
	assert_false(poop_monitor_switch_on(&screen.output));
	assert_false(screen.output.enabled);
	assert_int_equal(screen.refusals, 3);
	screen.limit = 180000;
	has_no_memory = true;
	bool is_on = poop_monitor_switch_on(&screen.output);
	has_no_memory = false;
	assert_false(is_on);
	assert_false(screen.output.enabled);
	unplug();
}

// Lets the monitor show the scene. Each call gives it something new to show.
static bool draw(enum poop_pace pace) {
	struct wlr_scene_output *output =
		wlr_scene_get_scene_output(stage.scene, &screen.output);
	if (output == NULL)
		output = wlr_scene_output_create(stage.scene, &screen.output);
	assert_non_null(output);
	const float red[] = {1, 0, 0, 1};
	assert_non_null(wlr_scene_rect_create(&stage.scene->tree, 100, 100, red));
	return poop_monitor_draw(output, pace);
}

static bool does_vary(void) {
	return screen.output.adaptive_sync_status ==
		WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
}

static void plug_in_varying(void) {
	plug_in();
	screen.output.adaptive_sync_supported = true;
	assert_true(poop_monitor_switch_on(&screen.output));
	screen.pictures = 0;
}

POOP_TEST(monitor_draw, normal, the_rate_varies_when_it_may) {
	plug_in_varying();
	assert_true(draw(POOP_PACE_STEADY));
	assert_false(does_vary());
	assert_true(draw(POOP_PACE_VARYING));
	assert_true(does_vary());
	assert_true(draw(POOP_PACE_VARYING));
	assert_true(does_vary());
	assert_true(draw(POOP_PACE_STEADY));
	assert_false(does_vary());
	assert_int_equal(screen.pictures, 4);
	unplug();
}

POOP_TEST(monitor_draw, edge, one_that_can_not_gets_pictures_too) {
	plug_in_varying();
	screen.output.adaptive_sync_supported = false;
	assert_true(draw(POOP_PACE_VARYING));
	assert_false(does_vary());
	assert_int_equal(screen.pictures, 1);
	unplug();
}

// Otherwise it would draw all the time, because each picture asks for the next.
POOP_TEST(monitor_draw, edge, nothing_new_is_no_picture) {
	plug_in_varying();
	assert_true(draw(POOP_PACE_STEADY));
	assert_int_equal(screen.pictures, 1);
	struct wlr_scene_output *output =
		wlr_scene_get_scene_output(stage.scene, &screen.output);
	assert_true(poop_monitor_draw(output, POOP_PACE_VARYING));
	assert_int_equal(screen.pictures, 1);
	unplug();
}

POOP_TEST(monitor_draw, failure, a_refusal_costs_no_picture) {
	plug_in_varying();
	screen.refuses_to_vary = true;
	assert_true(draw(POOP_PACE_VARYING));
	assert_true(draw(POOP_PACE_VARYING));
	assert_false(does_vary());
	assert_int_equal(screen.pictures, 2);
	unplug();
}

POOP_TEST(monitor_tearing, normal, only_when_it_may) {
	plug_in_varying();
	screen.output.adaptive_sync_supported = false;
	assert_true(draw(POOP_PACE_VARYING));
	assert_int_equal(screen.torn, 0);
	assert_true(draw(POOP_PACE_TEARING));
	assert_int_equal(screen.torn, 1);
	assert_true(draw(POOP_PACE_STEADY));
	assert_int_equal(screen.torn, 1);
	assert_int_equal(screen.pictures, 3);
	unplug();
}

// Drivers refuse to tear while something else changes.
POOP_TEST(monitor_tearing, edge, the_rate_varies_first) {
	plug_in_varying();
	assert_true(draw(POOP_PACE_TEARING));
	assert_true(does_vary());
	assert_int_equal(screen.torn, 0);
	assert_true(draw(POOP_PACE_TEARING));
	assert_true(does_vary());
	assert_int_equal(screen.torn, 1);
	unplug();
}

POOP_TEST(monitor_tearing, failure, a_refusal_costs_no_picture) {
	plug_in_varying();
	screen.refuses_to_vary = true;
	screen.refuses_to_tear = true;
	assert_true(draw(POOP_PACE_TEARING));
	assert_true(screen.was_asked_to_tear);
	assert_int_equal(screen.pictures, 1);
	assert_int_equal(screen.torn, 0);
	// What it refused may work the next time.
	screen.refuses_to_tear = false;
	assert_true(draw(POOP_PACE_TEARING));
	assert_int_equal(screen.torn, 1);
	unplug();
}

#if WLR_HAS_DRM_BACKEND
// wlroots would log an error for each picture.
POOP_TEST(monitor_tearing, failure, a_driver_that_can_not_is_not_asked) {
	plug_in();
	assert_true(poop_monitor_switch_on(&screen.output));
	is_real = true;
	can_driver_tear = false;
	bool has_worked = draw(POOP_PACE_TEARING);
	bool was_asked = screen.was_asked_to_tear;
	can_driver_tear = true;
	has_worked = draw(POOP_PACE_TEARING) && has_worked;
	is_real = false;
	assert_true(has_worked);
	assert_false(was_asked);
	assert_true(screen.was_asked_to_tear);
	assert_int_equal(screen.torn, 1);
	unplug();
}
#endif

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(monitor_switch_on, normal, it_is_as_fast_as_it_can_be),
		POOP_CASE(monitor_switch_on, edge, a_poor_cable_makes_it_slower),
		POOP_CASE(monitor_switch_on, edge, one_without_modes_keeps_its_size),
		POOP_CASE(monitor_switch_on, failure, it_stays_off_if_nothing_works),
		POOP_CASE(monitor_draw, normal, the_rate_varies_when_it_may),
		POOP_CASE(monitor_draw, edge, one_that_can_not_gets_pictures_too),
		POOP_CASE(monitor_draw, edge, nothing_new_is_no_picture),
		POOP_CASE(monitor_draw, failure, a_refusal_costs_no_picture),
		POOP_CASE(monitor_tearing, normal, only_when_it_may),
		POOP_CASE(monitor_tearing, edge, the_rate_varies_first),
		POOP_CASE(monitor_tearing, failure, a_refusal_costs_no_picture),
#if WLR_HAS_DRM_BACKEND
		POOP_CASE(monitor_tearing, failure, a_driver_that_can_not_is_not_asked),
#endif
	};
	return POOP_RUN(cases);
}
