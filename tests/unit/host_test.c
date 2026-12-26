#include "poopwm/core/host.h"

#include "poop_test.h"

// Each test asserts both outcomes, so that no constant answer can pass.

static const struct poop_host_env from_afar = {.session_id = "7"};

POOP_TEST(host_start, normal, a_tty_has_a_screen) {
	struct poop_host_env env = {.session_id = "2", .seat = "seat0"};
	assert_true(poop_host_allows_start(&env));
	assert_false(poop_host_allows_start(&from_afar));
}

// Such as with seatd, which sets no variables.
POOP_TEST(host_start, edge, without_logind_it_has_to_try) {
	assert_true(poop_host_allows_start(&(struct poop_host_env){0}));
	const struct poop_host_env empty = {
		.wayland_display = "",
		.wayland_socket = "",
		.x11_display = "",
		.wlr_backends = "",
		.session_id = "",
		.seat = "",
	};
	assert_true(poop_host_allows_start(&empty));
	struct poop_host_env no_seat = empty;
	no_seat.session_id = "7";
	assert_false(poop_host_allows_start(&no_seat));
}

// A login over SSH can still open a window somewhere, or draw nothing.
POOP_TEST(host_start, failure, a_login_from_afar_needs_more) {
	assert_false(poop_host_allows_start(&from_afar));
	struct poop_host_env env = from_afar;
	env.wayland_display = "wayland-1";
	assert_true(poop_host_allows_start(&env));
	env = from_afar;
	env.wayland_socket = "5";
	assert_true(poop_host_allows_start(&env));
	env = from_afar;
	env.x11_display = ":0";
	assert_true(poop_host_allows_start(&env));
	env = from_afar;
	env.wlr_backends = "headless";
	assert_true(poop_host_allows_start(&env));
	env = from_afar;
	env.seat = "seat0";
	assert_true(poop_host_allows_start(&env));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(host_start, normal, a_tty_has_a_screen),
		POOP_CASE(host_start, edge, without_logind_it_has_to_try),
		POOP_CASE(host_start, failure, a_login_from_afar_needs_more),
	};
	return POOP_RUN(cases);
}
