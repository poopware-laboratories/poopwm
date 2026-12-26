// When our helper starts Xwayland, and how both end.
#include "helper.h"
#include "poop_test.h"
#include "process.h"
#include "stage.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

static struct poop_stage stage;
static struct poop_helper helper;

static void log_in(void) {
	poop_stage_open(&stage);
	(void)poop_stage_add_monitor(&stage, 400, 300);
	poop_helper_start(&helper, stage.display, true);
}

static void log_out(void) {
	poop_helper_stop(&helper);
	poop_stage_close(&stage);
}

static xcb_connection_t *connect_app(void) {
	xcb_connection_t *app = poop_helper_connect(&helper);
	assert_non_null(app);
	return app;
}

static bool is_running(pid_t process) { return kill(process, 0) == 0; }

POOP_TEST(x11_start, normal, an_app_can_connect) {
	log_in();
	xcb_connection_t *app = connect_app();
	const xcb_screen_t *screen =
		xcb_setup_roots_iterator(xcb_get_setup(app)).data;
	assert_int_equal(screen->width_in_pixels, 400);
	assert_int_equal(screen->height_in_pixels, 300);
	xcb_disconnect(app);
	log_out();
}

// Most sessions never need it.
POOP_TEST(x11_start, edge, xwayland_waits_until_an_app_needs_it) {
	log_in();
	for (int turn = 0; turn < 20; turn++)
		poop_helper_turn(&helper, turn);
	assert_int_equal(poop_helper_starts(&helper), 0);
	xcb_connection_t *first = connect_app();
	xcb_connection_t *second = connect_app();
	assert_int_equal(poop_helper_starts(&helper), 1);
	xcb_disconnect(first);
	xcb_disconnect(second);
	log_out();
}

POOP_TEST(x11_start, edge, xwayland_ends_and_starts_again) {
	log_in();
	xcb_connection_t *app = connect_app();
	pid_t first = poop_helper_xwayland(&helper);
	assert_true(is_running(first));
	xcb_disconnect(app);
	POOP_HELPER_UNTIL(&helper, !is_running(first));
	app = connect_app();
	assert_int_equal(poop_helper_starts(&helper), 2);
	xcb_disconnect(app);
	log_out();
}

POOP_TEST(x11_start, failure, says_that_xwayland_is_missing) {
	poop_stage_open(&stage);
	poop_helper_start(&helper, stage.display, false);
	assert_null(poop_helper_connect(&helper));
	poop_helper_expect_failure(&helper, "could not start Xwayland");
	poop_stage_close(&stage);
}

// The session starts it again.
POOP_TEST(x11_start, failure, ends_if_xwayland_crashes) {
	log_in();
	xcb_connection_t *app = connect_app();
	assert_int_equal(kill(poop_helper_xwayland(&helper), SIGKILL), 0);
	POOP_HELPER_UNTIL(&helper, poop_helper_has_ended(&helper));
	xcb_disconnect(app);
	poop_helper_expect_failure(&helper, "Xwayland was ended by signal 9");
	poop_stage_close(&stage);
}

POOP_TEST(x11_start, failure, xwayland_ends_with_poopwm) {
	log_in();
	xcb_connection_t *app = connect_app();
	log_out();
	struct pollfd end = {.fd = xcb_get_file_descriptor(app), .events = POLLIN};
	assert_int_equal(poll(&end, 1, POOP_TIMEOUT_MS), 1);
	assert_null(xcb_wait_for_event(app));
	assert_int_not_equal(xcb_connection_has_error(app), 0);
	xcb_disconnect(app);
}

static void expect_refusal(const char *const *arguments, const char *text) {
	const char *const none[] = {NULL};
	struct poop_process process =
		poop_process_start("POOPWM_X11_BINARY", arguments, none);
	char said[256];
	poop_read_text(process.err, said, sizeof(said), false);
	assert_non_null(strstr(said, text));
	assert_int_equal(poop_process_finish(&process), 2);
}

POOP_TEST(x11_program, normal, says_its_version) {
	poop_expect_semantic_version("POOPWM_X11_BINARY");
}

// Everything comes from the session.
POOP_TEST(x11_program, edge, does_nothing_when_started_by_hand) {
	const char *const none[] = {NULL};
	expect_refusal(none, "only poopwm-session can start this program");
	const char *const closed[] = {
		"--display", ":0", "--listen-fd", "1000", NULL};
	expect_refusal(closed, "only poopwm-session can start this program");
}

POOP_TEST(x11_program, failure, names_a_bad_argument) {
	const char *const arguments[] = {"--display", "0", NULL};
	expect_refusal(arguments, "cannot make sense of '0'");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_start, normal, an_app_can_connect),
		POOP_CASE(x11_start, edge, xwayland_waits_until_an_app_needs_it),
		POOP_CASE(x11_start, edge, xwayland_ends_and_starts_again),
		POOP_CASE(x11_start, failure, says_that_xwayland_is_missing),
		POOP_CASE(x11_start, failure, ends_if_xwayland_crashes),
		POOP_CASE(x11_start, failure, xwayland_ends_with_poopwm),
		POOP_CASE(x11_program, normal, says_its_version),
		POOP_CASE(x11_program, edge, does_nothing_when_started_by_hand),
		POOP_CASE(x11_program, failure, names_a_bad_argument),
	};
	return POOP_RUN(cases);
}
