// How many bits for each color a monitor gets when it is plugged in. Only a GPU
// draws more than eight, so these tests use Vulkan, without a GPU.
#include "poop_test.h"
#include "screen.h"
#include "stage.h"

#include "poopwm/platform/monitor.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>

#include <drm_fourcc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

// NOLINTBEGIN(bugprone-signed-bitwise): macros of libdrm
static const uint32_t eight_bits = DRM_FORMAT_XRGB8888;
static const uint32_t ten_bits = DRM_FORMAT_XRGB2101010;
// NOLINTEND(bugprone-signed-bitwise): macros of libdrm

struct result {
	uint32_t format; // of a pixel
	int refresh;
	bool was_asked_for_ten_bits;
};

// Switches a monitor on. All of it is gone again when a test looks at the
// result.
static struct result switch_on(const char *renderer, bool refuses_ten_bits) {
	setenv("WLR_RENDERER", renderer, 1);
	struct poop_stage stage;
	poop_stage_prepare(&stage);
	struct poop_screen screen;
	poop_screen_init(
		&screen, stage.backend, wl_display_get_event_loop(stage.display));
	poop_screen_add_mode(&screen, 640, 360, 60000)->preferred = true;
	poop_screen_add_mode(&screen, 640, 360, 180000);
	screen.refuses_ten_bits = refuses_ten_bits;
	assert_true(wlr_output_init_render(
		&screen.output, stage.allocator, stage.renderer));
	assert_true(poop_monitor_switch_on(&screen.output));
	const struct result result = {
		.format = screen.output.render_format,
		.refresh = screen.output.refresh,
		.was_asked_for_ten_bits = screen.was_asked_for_ten_bits,
	};
	wlr_output_destroy(&screen.output);
	poop_stage_close(&stage);
	return result;
}

POOP_TEST(monitor_depth, normal, it_shows_ten_bits) {
	struct result result = switch_on("vulkan", false);
	assert_int_equal(result.format, ten_bits);
	assert_int_equal(result.refresh, 180000);
}

// Drawing in software takes many times as long with ten bits.
POOP_TEST(monitor_depth, edge, only_a_gpu_draws_ten_bits) {
	struct result software = switch_on("pixman", false);
	assert_int_equal(software.format, eight_bits);
	assert_false(software.was_asked_for_ten_bits);
	assert_int_equal(switch_on("vulkan", false).format, ten_bits);
}

// It stays as fast as it can be, because that is easier to see.
POOP_TEST(monitor_depth, failure, a_refusal_costs_no_speed) {
	struct result result = switch_on("vulkan", true);
	assert_true(result.was_asked_for_ten_bits);
	assert_int_equal(result.format, eight_bits);
	assert_int_equal(result.refresh, 180000);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(monitor_depth, normal, it_shows_ten_bits),
		POOP_CASE(monitor_depth, edge, only_a_gpu_draws_ten_bits),
		POOP_CASE(monitor_depth, failure, a_refusal_costs_no_speed),
	};
	return POOP_RUN(cases);
}
