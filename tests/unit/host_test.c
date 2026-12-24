#include "poopwm/core/host.h"

#include "poop_test.h"

// Each test asserts both outcomes, so that no constant answer can pass.

POOP_TEST(host_check, normal, any_parent_session_is_enough) {
	assert_true(poop_host_allows_start(
		&(struct poop_host_env){.wayland_display = "wayland-1"}));
	assert_true(
		poop_host_allows_start(&(struct poop_host_env){.wayland_socket = "5"}));
	assert_true(
		poop_host_allows_start(&(struct poop_host_env){.x11_display = ":0"}));
	assert_false(poop_host_allows_start(&(struct poop_host_env){0}));
}

POOP_TEST(host_check, edge, empty_values_count_as_unset) {
	struct poop_host_env env = {
		.wayland_display = "",
		.wayland_socket = "",
		.x11_display = "",
		.wlr_backends = "",
	};
	assert_false(poop_host_allows_start(&env));
	env.x11_display = ":0";
	assert_true(poop_host_allows_start(&env));
}

POOP_TEST(host_check, failure, bare_tty_needs_an_explicit_backend) {
	struct poop_host_env env = {0};
	assert_false(poop_host_allows_start(&env));
	env.wlr_backends = "drm";
	assert_true(poop_host_allows_start(&env));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(host_check, normal, any_parent_session_is_enough),
		POOP_CASE(host_check, edge, empty_values_count_as_unset),
		POOP_CASE(host_check, failure, bare_tty_needs_an_explicit_backend),
	};
	return POOP_RUN(cases);
}
