#include "poopwm/core/protocol.h"

#include "poop_test.h"

#include <stddef.h>

POOP_TEST(protocol_harmless, normal, what_apps_need_is) {
	static const char *const needed[] = {
		"wl_compositor",
		"wl_shm",
		"wl_seat",
		"wl_output",
		"wl_data_device_manager",
		"xdg_wm_base",
		// Only with a GPU, so no test with a compositor sees them.
		"zwp_linux_dmabuf_v1",
		"wp_linux_drm_syncobj_manager_v1",
	};
	for (size_t i = 0; i < sizeof(needed) / sizeof(needed[0]); i++)
		assert_true(poop_protocol_is_harmless(needed[i]));
	assert_false(poop_protocol_is_harmless("wp_security_context_manager_v1"));
}

// They only say how the app's own pictures are meant.
POOP_TEST(protocol_harmless, normal, colors_are) {
	assert_true(poop_protocol_is_harmless("wp_color_manager_v1"));
	assert_true(
		poop_protocol_is_harmless("wp_color_representation_manager_v1"));
}

// It only makes the game's own window tear, while that covers the monitor.
POOP_TEST(protocol_harmless, normal, tearing_is) {
	assert_true(poop_protocol_is_harmless("wp_tearing_control_manager_v1"));
}

POOP_TEST(protocol_harmless, edge, only_the_exact_name_counts) {
	assert_true(poop_protocol_is_harmless("wl_seat"));
	assert_false(poop_protocol_is_harmless("wl_sea"));
	assert_false(poop_protocol_is_harmless("wl_seat_v2"));
	assert_false(poop_protocol_is_harmless("WL_SEAT"));
	assert_false(poop_protocol_is_harmless(""));
}

// Somebody who adds one has to decide. Until then, it is hidden.
POOP_TEST(protocol_harmless, failure, one_that_nobody_has_judged_is_not) {
	assert_true(poop_protocol_is_harmless("xdg_activation_v1"));
	assert_false(poop_protocol_is_harmless("poop_unheard_of_v1"));
	assert_false(poop_protocol_is_harmless("zwlr_screencopy_manager_v1"));
	assert_false(poop_protocol_is_harmless("zwp_virtual_keyboard_manager_v1"));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(protocol_harmless, normal, what_apps_need_is),
		POOP_CASE(protocol_harmless, normal, colors_are),
		POOP_CASE(protocol_harmless, normal, tearing_is),
		POOP_CASE(protocol_harmless, edge, only_the_exact_name_counts),
		POOP_CASE(
			protocol_harmless, failure, one_that_nobody_has_judged_is_not),
	};
	return POOP_RUN(cases);
}
