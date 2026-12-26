// Which mode a monitor gets when it is plugged in.
#include "poopwm/platform/monitor.h"

#include "poop_test.h"
#include "screen.h"
#include "stage.h"

#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_output.h>

#include <stdbool.h>
#include <stddef.h>

static struct poop_stage stage;
static struct poop_screen screen;
static struct wlr_output_mode *slow;
static struct wlr_output_mode *fast;
static struct wlr_output_mode *small;
static bool has_no_memory;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	return has_no_memory ? NULL : __real_calloc(count, size);
}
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

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(monitor_switch_on, normal, it_is_as_fast_as_it_can_be),
		POOP_CASE(monitor_switch_on, edge, a_poor_cable_makes_it_slower),
		POOP_CASE(monitor_switch_on, edge, one_without_modes_keeps_its_size),
		POOP_CASE(monitor_switch_on, failure, it_stays_off_if_nothing_works),
	};
	return POOP_RUN(cases);
}
