#include "poopwm/core/announce.h"

#include "poop_test.h"

#include "poopwm/core/session_env.h"

#include <stddef.h>
#include <string.h>

static const struct poop_session_env usual = {
	.current_desktop = "poopwm:wlroots",
	.session_desktop = "poopwm",
	.session_type = "wayland",
};

static void expect_set(const struct poop_announcement *plan, const char *name,
	const char *expected) {
	size_t found = 0;
	for (size_t i = 0; i < plan->set_count; i++) {
		if (strcmp(plan->set[i].name, name) != 0)
			continue;
		found++;
		assert_string_equal(plan->set[i].value, expected);
	}
	assert_int_equal(found, 1);
}

POOP_TEST(announcement, normal, describes_the_session) {
	struct poop_announcement plan = poop_announce_plan(&usual, "wayland-1");
	assert_int_equal(plan.set_count, 4);
	expect_set(&plan, "WAYLAND_DISPLAY", "wayland-1");
	expect_set(&plan, "XDG_CURRENT_DESKTOP", "poopwm:wlroots");
	expect_set(&plan, "XDG_SESSION_DESKTOP", "poopwm");
	expect_set(&plan, "XDG_SESSION_TYPE", "wayland");
}

// One that an earlier session left would send apps to a dead X server.
POOP_TEST(announcement, edge, removes_the_x11_display) {
	struct poop_announcement plan = poop_announce_plan(&usual, "wayland-0");
	assert_int_equal(plan.unset_count, 1);
	assert_string_equal(plan.unset[0], "DISPLAY");
}

POOP_TEST(announcement, failure, leaves_out_what_is_missing) {
	const struct poop_session_env partial = {
		.current_desktop = "",
		.session_type = "wayland",
	};
	struct poop_announcement plan = poop_announce_plan(&partial, "wayland-0");
	assert_int_equal(plan.set_count, 2);
	expect_set(&plan, "WAYLAND_DISPLAY", "wayland-0");
	expect_set(&plan, "XDG_SESSION_TYPE", "wayland");
}

POOP_TEST(taking_back, normal, removes_all_if_we_were_alone) {
	const struct poop_announcement plan =
		poop_announce_plan(&usual, "wayland-1");
	struct poop_announcement back = poop_announce_take_back(&plan, false);
	assert_int_equal(back.set_count, 4);
	expect_set(&back, "WAYLAND_DISPLAY", "wayland-1");
	expect_set(&back, "XDG_CURRENT_DESKTOP", "poopwm:wlroots");
	expect_set(&back, "XDG_SESSION_DESKTOP", "poopwm");
	expect_set(&back, "XDG_SESSION_TYPE", "wayland");
	assert_int_equal(back.unset_count, 0);
}

// Every Wayland session has the same type.
POOP_TEST(taking_back, edge, leaves_others_the_session_type) {
	const struct poop_announcement plan =
		poop_announce_plan(&usual, "wayland-1");
	struct poop_announcement back = poop_announce_take_back(&plan, true);
	assert_int_equal(back.set_count, 3);
	expect_set(&back, "WAYLAND_DISPLAY", "wayland-1");
	expect_set(&back, "XDG_CURRENT_DESKTOP", "poopwm:wlroots");
	expect_set(&back, "XDG_SESSION_DESKTOP", "poopwm");
}

POOP_TEST(taking_back, failure, copes_with_missing_values) {
	const struct poop_session_env nothing = {.session_type = NULL};
	const struct poop_announcement plan =
		poop_announce_plan(&nothing, "wayland-0");
	struct poop_announcement back = poop_announce_take_back(&plan, true);
	assert_int_equal(back.set_count, 1);
	expect_set(&back, "WAYLAND_DISPLAY", "wayland-0");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(announcement, normal, describes_the_session),
		POOP_CASE(announcement, edge, removes_the_x11_display),
		POOP_CASE(announcement, failure, leaves_out_what_is_missing),
		POOP_CASE(taking_back, normal, removes_all_if_we_were_alone),
		POOP_CASE(taking_back, edge, leaves_others_the_session_type),
		POOP_CASE(taking_back, failure, copes_with_missing_values),
	};
	return POOP_RUN(cases);
}
