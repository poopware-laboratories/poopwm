// Two real apps ask for the focus, with and without a reason.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wlr/types/wlr_output.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <xdg-activation-v1-client-protocol.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	WHITE = 0xffffff,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app other;
static struct poop_app_window left; // of app
static struct poop_app_window right; // of other
static char token[POOP_TOKEN_SIZE];
static int calls_until_failure; // of calloc, or 0 for never
static bool has_no_randomness;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}

ssize_t __real_read(int file, void *data, size_t size);
ssize_t __wrap_read(int file, void *data, size_t size);
ssize_t __wrap_read(int file, void *data, size_t size) {
	return __real_read(file, data, has_no_randomness ? 1 : size);
}

// What glibc makes of it in release builds, where it knows the space for data.
ssize_t __wrap___read_chk(int file, void *data, size_t size, size_t space);
ssize_t __wrap___read_chk(int file, void *data, size_t size, size_t space) {
	assert_true(size <= space);
	return __wrap_read(file, data, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void sync_apps(void) {
	poop_app_sync(&app);
	poop_app_sync(&other);
}

// A window of each app. The right one has the focus.
static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0); // on a border
	poop_app_start(&app, stage.display);
	poop_app_start(&other, stage.display);
	assert_non_null(app.extras.activation);
	assert_non_null(other.extras.activation);
	poop_app_open(&app, &left, RED);
	poop_app_open(&other, &right, GREEN);
	sync_apps();
	assert_ptr_equal(other.focused, right.surface);
}

static void log_out(void) {
	poop_app_stop(&other);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void point_at(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_apps();
}

static void click(int x, int y) {
	point_at(x, y);
	poop_press_button(0);
	poop_end_frame(0);
	poop_release_button(0);
	poop_end_frame(0);
	sync_apps();
}

static void type(uint32_t key) {
	poop_tap(0, key);
	sync_apps();
}

static uint32_t left_border(void) {
	return poop_stage_color(&stage, monitor, 0, 50);
}

static uint32_t right_border(void) {
	return poop_stage_color(&stage, monitor, 199, 50);
}

// Whether a border of this color calls for the user.
static bool is_loud(uint32_t color) {
	return color >> 16U > 0xc0 && (color & 0xffU) < 0x40;
}

// The left window asks with the token, and gets the focus.
static void expect_focus(void) {
	poop_app_ask_for_focus(&left, token);
	sync_apps();
	assert_ptr_equal(app.focused, left.surface);
	assert_null(other.focused);
	assert_true(left.is_active);
	assert_false(right.is_active);
	assert_false(is_loud(left_border()));
	assert_false(is_loud(right_border()));
}

// The left window asks with the token, and only gets a mark.
static void expect_mark(void) {
	poop_app_ask_for_focus(&left, token);
	sync_apps();
	assert_null(app.focused);
	assert_ptr_equal(other.focused, right.surface);
	assert_false(left.is_active);
	assert_true(right.is_active);
	assert_true(is_loud(left_border()));
	assert_false(is_loud(right_border()));
}

// How bright a part of a color is to the eye, as in WCAG 2.2.
static double linear(uint32_t color, unsigned shift) {
	double part = (double)(color >> shift & 0xffU) / 255;
	if (part <= 0.04045)
		return part / 12.92;
	return pow((part + 0.055) / 1.055, 2.4);
}

static double brightness(uint32_t color) {
	return 0.2126 * linear(color, 16) + 0.7152 * linear(color, 8) +
		0.0722 * linear(color, 0);
}

// From 1, which is none, to 21.
static double contrast(uint32_t one, uint32_t another) {
	double high = fmax(brightness(one), brightness(another));
	double low = fmin(brightness(one), brightness(another));
	return (high + 0.05) / (low + 0.05);
}

// Such as a click on a link, which another app opens.
POOP_TEST(wanted_focus, normal, a_click_can_pass_it_on) {
	log_in();
	click(150, 50);
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	log_out();
}

POOP_TEST(wanted_focus, normal, so_can_a_key) {
	log_in();
	type(KEY_ENTER);
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	log_out();
}

// Some apps react to the press, and others to the release.
POOP_TEST(wanted_focus, edge, the_key_may_still_be_held) {
	log_in();
	poop_press(0, KEY_ENTER);
	sync_apps();
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	poop_release(0, KEY_ENTER);
	log_out();
}

POOP_TEST(wanted_focus, edge, the_button_may_still_be_held) {
	log_in();
	point_at(150, 50);
	poop_press_button(0);
	poop_end_frame(0);
	sync_apps();
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	poop_release_button(0);
	log_out();
}

// A launcher closes as soon as it has started something.
POOP_TEST(wanted_focus, edge, the_app_that_passed_it_on_may_be_gone) {
	log_in();
	struct poop_app third;
	struct poop_app_window launcher;
	poop_app_start(&third, stage.display);
	poop_app_open(&third, &launcher, WHITE);
	assert_ptr_equal(third.focused, launcher.surface);
	poop_tap(0, KEY_ENTER);
	poop_app_sync(&third);
	poop_app_ask_for_token(&third, third.serial, token);
	poop_app_stop(&third);
	sync_apps();
	assert_ptr_equal(other.focused, right.surface);
	expect_focus();
	log_out();
}

// The browser may have several things to open.
POOP_TEST(wanted_focus, edge, one_press_is_enough_for_several_apps) {
	log_in();
	type(KEY_ENTER);
	char first[POOP_TOKEN_SIZE];
	poop_app_ask_for_token(&other, other.serial, first);
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	poop_app_ask_for_focus(&right, first);
	sync_apps();
	assert_ptr_equal(other.focused, right.surface);
	log_out();
}

// The next press gets a token that nobody can derive from this one.
POOP_TEST(wanted_focus, edge, tokens_are_hard_to_guess) {
	log_in();
	type(KEY_ENTER);
	char first[POOP_TOKEN_SIZE];
	poop_app_ask_for_token(&other, other.serial, first);
	type(KEY_ENTER);
	poop_app_ask_for_token(&other, other.serial, token);
	assert_int_equal(strlen(first), 32);
	assert_int_equal(strlen(token), 32);
	int differences = 0;
	for (size_t i = 0; i < 32; i++)
		differences += first[i] != token[i] ? 1 : 0;
	assert_int_in_range(differences, 16, 32);
	log_out();
}

static uint32_t next_id(void) {
	struct xdg_activation_token_v1 *request =
		xdg_activation_v1_get_activation_token(other.extras.activation);
	uint32_t id = wl_proxy_get_id((struct wl_proxy *)request);
	xdg_activation_token_v1_destroy(request);
	poop_app_sync(&other);
	return id;
}

static int next_file(void) {
	int file = dup(STDERR_FILENO);
	assert_true(file >= 0);
	close(file);
	return file;
}

// The app and the compositor use the same numbers again.
POOP_TEST(wanted_focus, edge, a_request_leaves_nothing_behind) {
	log_in();
	uint32_t id = next_id();
	int file = next_file();
	type(KEY_ENTER);
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	assert_int_equal(next_id(), id);
	assert_int_equal(next_file(), file);
	log_out();
}

// Otherwise, a window could appear below the hands of the user.
POOP_TEST(wanted_focus, failure, it_is_over_once_the_user_goes_on) {
	log_in();
	click(150, 50);
	poop_app_ask_for_token(&other, other.serial, token);
	type(KEY_A);
	expect_mark();
	log_out();
}

POOP_TEST(wanted_focus, failure, an_old_press_is_no_reason) {
	log_in();
	click(150, 50);
	uint32_t serial = other.serial;
	type(KEY_A);
	poop_app_ask_for_token(&other, serial, token);
	expect_mark();
	log_out();
}

// The serial is from this moment, but the cursor is all that moved.
POOP_TEST(wanted_focus, failure, pointing_is_no_reason) {
	log_in();
	type(KEY_A);
	point_at(50, 50);
	assert_ptr_equal(app.pointed, left.surface);
	poop_app_ask_for_token(&app, app.serial, token);
	expect_mark();
	log_out();
}

POOP_TEST(wanted_focus, failure, a_shortcut_is_not_for_the_app) {
	log_in();
	type(KEY_A);
	uint32_t serial = other.serial;
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_L); // there is nothing further to the right
	sync_apps();
	poop_app_ask_for_token(&other, serial, token);
	expect_mark();
	// The app learns that Super is released, but that is no press.
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
	assert_true(other.serial != serial);
	poop_app_ask_for_token(&other, other.serial, token);
	expect_mark();
	log_out();
}

POOP_TEST(wanted_focus, failure, without_an_event_there_is_no_reason) {
	log_in();
	type(KEY_A);
	poop_app_ask_for_token(&other, 0, token);
	expect_mark();
	log_out();
}

// Serials that the app will only get later.
POOP_TEST(wanted_focus, failure, invented_events_are_no_reason) {
	log_in();
	type(KEY_A);
	poop_app_ask_for_token(&other, other.serial + 1000, token);
	expect_mark();
	log_out();
}

POOP_TEST(wanted_focus, failure, a_token_can_be_had_only_once) {
	log_in();
	struct xdg_activation_token_v1 *request =
		xdg_activation_v1_get_activation_token(app.extras.activation);
	xdg_activation_token_v1_commit(request);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	xdg_activation_token_v1_commit(request);
	poop_app_sync(&app);
	assert_true(app.is_broken);
	xdg_activation_token_v1_destroy(request);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	log_out();
}

// Each of these says something about a token that is already there.
POOP_TEST(wanted_focus, failure, a_finished_token_cannot_change) {
	log_in();
	for (int i = 0; i < 3; i++) {
		struct poop_app late;
		poop_app_start(&late, stage.display);
		struct xdg_activation_token_v1 *request =
			xdg_activation_v1_get_activation_token(late.extras.activation);
		xdg_activation_token_v1_commit(request);
		poop_app_sync(&late);
		assert_false(late.is_broken);
		struct wl_surface *surface =
			wl_compositor_create_surface(late.compositor);
		if (i == 0)
			xdg_activation_token_v1_set_serial(request, 1, late.seat);
		else if (i == 1)
			xdg_activation_token_v1_set_app_id(request, "late");
		else
			xdg_activation_token_v1_set_surface(request, surface);
		poop_app_sync(&late);
		assert_true(late.is_broken);
		wl_surface_destroy(surface);
		xdg_activation_token_v1_destroy(request);
		poop_app_stop(&late);
	}
	sync_apps();
	assert_false(app.is_broken);
	assert_false(other.is_broken);
	log_out();
}

// Nobody could tell a token from a lucky guess.
POOP_TEST(wanted_focus, failure, without_randomness_there_is_none) {
	log_in();
	type(KEY_ENTER);
	has_no_randomness = true;
	poop_app_ask_for_token(&other, other.serial, token);
	has_no_randomness = false;
	expect_mark();
	// It works again as soon as there is some.
	poop_app_ask_for_token(&other, other.serial, token);
	expect_focus();
	log_out();
}

POOP_TEST(wanted_focus, failure, without_memory_only_that_app_ends) {
	log_in();
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		struct poop_app unlucky;
		poop_app_start(&unlucky, stage.display);
		calls_until_failure = ++calls;
		poop_app_ask_for_token(&unlucky, 0, token);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		assert_true(unlucky.is_broken != has_worked);
		poop_app_stop(&unlucky);
	}
	assert_int_in_range(calls, 2, 999);
	sync_apps();
	assert_false(app.is_broken);
	assert_false(other.is_broken);
	log_out();
}

POOP_TEST(marked_window, normal, it_calls_for_the_user) {
	log_in();
	poop_app_ask_for_token(&app, 0, token);
	assert_string_not_equal(token, "");
	expect_mark();
	log_out();
}

// Also next to a white or a black window.
POOP_TEST(marked_window, normal, its_border_stands_out) {
	log_in();
	uint32_t usual = left_border();
	poop_app_ask_for_focus(&left, "");
	sync_apps();
	uint32_t marked = left_border();
	assert_true(contrast(marked, usual) >= 3);
	assert_true(contrast(marked, WHITE) >= 3);
	assert_true(contrast(marked, 0) >= 3);
	assert_true(marked != right_border());
	log_out();
}

POOP_TEST(marked_window, edge, the_focus_ends_it) {
	log_in();
	uint32_t usual = left_border();
	poop_app_ask_for_focus(&left, "");
	sync_apps();
	assert_true(is_loud(left_border()));
	click(50, 50);
	assert_ptr_equal(app.focused, left.surface);
	assert_false(is_loud(left_border()));
	click(150, 50);
	assert_int_equal(left_border(), usual);
	log_out();
}

// The user is there already.
POOP_TEST(marked_window, edge, the_one_with_the_focus_needs_no_mark) {
	log_in();
	poop_app_ask_for_focus(&right, "");
	sync_apps();
	assert_false(is_loud(right_border()));
	click(50, 50);
	assert_false(is_loud(right_border()));
	poop_app_ask_for_focus(&right, "");
	sync_apps();
	assert_true(is_loud(right_border()));
	log_out();
}

// A new window has the focus anyway.
POOP_TEST(marked_window, edge, one_can_ask_before_it_is_there) {
	log_in();
	struct poop_app_window early;
	poop_app_prepare(&app, &early);
	poop_app_ask_for_focus(&early, "");
	sync_apps();
	assert_ptr_equal(other.focused, right.surface);
	poop_app_draw(&early, early.width, early.height);
	sync_apps();
	assert_ptr_equal(app.focused, early.surface);
	click(50, 50);
	assert_ptr_equal(app.focused, left.surface);
	assert_false(is_loud(right_border()));
	log_out();
}

POOP_TEST(marked_window, failure, what_is_no_window_gets_nothing) {
	log_in();
	type(KEY_ENTER);
	poop_app_ask_for_token(&other, other.serial, token);
	struct wl_surface *surface = wl_compositor_create_surface(app.compositor);
	xdg_activation_v1_activate(app.extras.activation, token, surface);
	xdg_activation_v1_activate(app.extras.activation, "", surface);
	sync_apps();
	assert_false(app.is_broken);
	assert_ptr_equal(other.focused, right.surface);
	assert_false(is_loud(left_border()));
	assert_false(is_loud(right_border()));
	wl_surface_destroy(surface);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(wanted_focus, normal, a_click_can_pass_it_on),
		POOP_CASE(wanted_focus, normal, so_can_a_key),
		POOP_CASE(wanted_focus, edge, the_key_may_still_be_held),
		POOP_CASE(wanted_focus, edge, the_button_may_still_be_held),
		POOP_CASE(wanted_focus, edge, the_app_that_passed_it_on_may_be_gone),
		POOP_CASE(wanted_focus, edge, one_press_is_enough_for_several_apps),
		POOP_CASE(wanted_focus, edge, tokens_are_hard_to_guess),
		POOP_CASE(wanted_focus, edge, a_request_leaves_nothing_behind),
		POOP_CASE(wanted_focus, failure, it_is_over_once_the_user_goes_on),
		POOP_CASE(wanted_focus, failure, an_old_press_is_no_reason),
		POOP_CASE(wanted_focus, failure, pointing_is_no_reason),
		POOP_CASE(wanted_focus, failure, a_shortcut_is_not_for_the_app),
		POOP_CASE(wanted_focus, failure, without_an_event_there_is_no_reason),
		POOP_CASE(wanted_focus, failure, invented_events_are_no_reason),
		POOP_CASE(wanted_focus, failure, a_token_can_be_had_only_once),
		POOP_CASE(wanted_focus, failure, a_finished_token_cannot_change),
		POOP_CASE(wanted_focus, failure, without_randomness_there_is_none),
		POOP_CASE(wanted_focus, failure, without_memory_only_that_app_ends),
		POOP_CASE(marked_window, normal, it_calls_for_the_user),
		POOP_CASE(marked_window, normal, its_border_stands_out),
		POOP_CASE(marked_window, edge, the_focus_ends_it),
		POOP_CASE(marked_window, edge, the_one_with_the_focus_needs_no_mark),
		POOP_CASE(marked_window, edge, one_can_ask_before_it_is_there),
		POOP_CASE(marked_window, failure, what_is_no_window_gets_nothing),
	};
	return POOP_RUN(cases);
}
