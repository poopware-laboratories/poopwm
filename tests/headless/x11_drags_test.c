// What the user drags from X11 apps to others, with the real Xwayland and our
// helper. What PoopWM does for that is in drag_agent_test.c.
#include "app.h"
#include "devices.h"
#include "exchange.h"
#include "helper.h"
#include "poop_test.h"
#include "process.h"
#include "stage.h"
#include "x11_app.h"
#include "x11_source.h"
#include "x11_target.h"

#include <wayland-client-protocol.h>

#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	WIDTH = 400, // of the monitor
	HEIGHT = 300,
	COPY = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
	MOVE = WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE,
	ASK = WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK,
};

static struct poop_stage stage;
static struct poop_helper helper;
static struct poop_app wayland; // has the left half of the monitor
static struct poop_app_window red;
static struct poop_exchange *target; // of that app
static struct poop_x11_app app; // has the right half
static struct poop_x11_app_window green;
static struct poop_x11_source source;
static int mouse_x;
static int mouse_y;

static void log_in(void) {
	poop_stage_open(&stage);
	(void)poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0);
	mouse_x = 0;
	mouse_y = 0;
	poop_app_start(&wayland, stage.display);
	target = &wayland.exchange;
	poop_app_open(&wayland, &red, RED);
	poop_helper_start(&helper, stage.display, true);
	poop_x11_app_start(&app, &helper);
	poop_x11_app_create(&app, &green, GREEN, 100, 100);
	poop_x11_source_start(&source, &app, green.id, "Grüße");
	poop_x11_app_show(&green);
	poop_app_sync(&wayland);
	assert_int_equal(green.x, 202);
}

// With a helper that loses patience much faster.
static void log_in_hastily(void) {
	char *usual = strdup(poop_require_env("POOPWM_X11_BINARY"));
	assert_non_null(usual);
	const char *hasty = poop_require_env("POOPWM_X11_HASTY_BINARY");
	assert_int_equal(setenv("POOPWM_X11_BINARY", hasty, 1), 0);
	log_in();
	assert_int_equal(setenv("POOPWM_X11_BINARY", usual, 1), 0);
	free(usual);
}

static void log_out(void) {
	if (app.x11 != NULL)
		poop_x11_app_stop(&app);
	poop_helper_stop(&helper);
	poop_app_stop(&wayland);
	poop_stage_close(&stage);
}

// Lets everybody work for a moment.
static void turn(int count) {
	poop_helper_turn(&helper, count);
	poop_app_sync(&wayland);
	if (app.x11 != NULL)
		poop_x11_app_read(&app);
}

#define UNTIL(condition) \
	do \
		for (int turn_ = 0; !(condition); turn_++) \
			turn(turn_); \
	while (false)

// Until everybody has heard of everything so far.
static void settle(void) {
	for (int i = 0; i < 2; i++) {
		poop_app_sync(&wayland);
		poop_x11_app_sync(&app);
	}
	poop_app_sync(&wayland);
}

static void move_to(int x, int y) {
	poop_move_mouse(0, x - mouse_x, y - mouse_y);
	mouse_x = x;
	mouse_y = y;
	poop_end_frame(0);
	poop_app_sync(&wayland);
}

static void press(void) {
	poop_press_button(0);
	poop_end_frame(0);
	poop_app_sync(&wayland);
}

static void let_go(void) {
	poop_release_button(0);
	poop_end_frame(0);
	poop_app_sync(&wayland);
}

// The app sees the mouse at this place of the layout.
static bool knows_mouse(int x, int y) {
	xcb_query_pointer_reply_t *reply = poop_x11_app_wait(
		&app, xcb_query_pointer(app.x11, app.screen->root).sequence);
	assert_non_null(reply);
	bool is_there = reply->root_x == x && reply->root_y == y;
	free(reply);
	return is_there;
}

// The user drags to there, and the app has noticed.
static void drag_to(int x, int y) {
	move_to(x, y);
	UNTIL(knows_mouse(x, y));
	settle();
}

static void start(void) {
	move_to(302, 52);
	press();
	UNTIL(knows_mouse(302, 52));
	poop_x11_source_take(&source);
}

// Out of the X11 window, onto the Wayland one.
static void drag_over_red(void) {
	start();
	drag_to(52, 52);
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_ptr_equal(target->below, red.surface);
}

// What the Wayland app gets if it asks for this format.
static const char *receive(const char *type) {
	static char text[64];
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	assert_int_equal(fcntl(ends[0], F_SETFL, O_NONBLOCK), 0);
	assert_non_null(target->incoming);
	wl_data_offer_receive(target->incoming, type, ends[1]);
	poop_app_sync(&wayland);
	assert_int_equal(close(ends[1]), 0);
	size_t length = 0;
	ssize_t part = -1;
	for (int i = 0; part != 0; i++) {
		part = read(ends[0], text + length, sizeof(text) - 1 - length);
		if (part > 0)
			length += (size_t)part;
		if (part < 0)
			turn(i);
	}
	assert_int_equal(close(ends[0]), 0);
	text[length] = '\0';
	return text;
}

static void finish(void) {
	wl_data_offer_finish(target->incoming);
	poop_app_sync(&wayland);
}

static bool is_action(const char *name) {
	return source.action_there == poop_x11_app_atom(&app, name);
}

POOP_TEST(x11_drag_out, normal, a_wayland_app_gets_it) {
	log_in();
	drag_over_red();
	assert_int_equal(target->x, 50);
	assert_int_equal(target->y, 50);
	UNTIL(source.is_welcome);
	assert_true(is_action("XdndActionCopy"));
	assert_int_equal(source.ends, 0);
	let_go();
	settle();
	assert_false(target->is_dropped); // the app decides when
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/plain;charset=utf-8"), "Grüße");
	settle();
	assert_int_equal(source.ends, 0);
	finish();
	UNTIL(source.ends == 1);
	assert_true(source.has_worked);
	assert_true(is_action("XdndActionCopy"));
	log_out();
}

POOP_TEST(x11_drag_out, normal, the_app_hears_whether_it_is_welcome) {
	log_in();
	drag_over_red();
	UNTIL(source.is_welcome);
	drag_to(52, 0); // the background
	assert_true(poop_x11_source_move(&source));
	UNTIL(!source.is_welcome);
	assert_int_equal(source.action_there, XCB_ATOM_NONE);
	target->refuses = true;
	drag_to(52, 52);
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_ptr_equal(target->below, red.surface);
	assert_false(source.is_welcome);
	let_go();
	log_out();
}

// The X server knows its own windows.
POOP_TEST(x11_drag_out, edge, x11_apps_need_no_help) {
	log_in();
	struct poop_x11_app other;
	struct poop_x11_app_window blue;
	struct poop_x11_target below;
	poop_x11_app_start(&other, &helper);
	poop_x11_app_create_menu(&other, &blue, BLUE, 210, 150, 100, 100);
	poop_x11_target_start(&below, &other, blue.id, 5);
	poop_x11_app_show(&blue);
	drag_over_red();
	xcb_window_t ours = source.target;
	drag_to(250, 200);
	assert_true(poop_x11_source_move(&source));
	assert_int_equal(source.target, blue.id);
	settle();
	assert_null(target->below);
	poop_x11_app_sync(&other);
	assert_int_equal(below.places, 1);
	drag_to(52, 60);
	assert_true(poop_x11_source_move(&source));
	assert_int_equal(source.target, ours);
	settle();
	assert_ptr_equal(target->below, red.surface);
	let_go();
	poop_x11_app_stop(&other);
	log_out();
}

// Many apps still have what they dragged last. If the user selects some text up
// to the edge or beyond, that is not a drag.
POOP_TEST(x11_drag_out, edge, it_takes_something_to_drag) {
	log_in();
	move_to(302, 52);
	press();
	drag_to(52, 52);
	assert_int_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	poop_x11_source_take(&source);
	assert_int_not_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	poop_x11_source_give_up(&source);
	assert_int_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	poop_x11_source_take(&source);
	let_go();
	settle();
	assert_int_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	log_out();
}

// Messages have only room for three formats.
POOP_TEST(x11_drag_out, edge, there_can_be_many_formats) {
	static const char *const formats[] = {
		"image/png", "TARGETS", "image/jpeg", "image/bmp", "text/html", NULL};
	log_in();
	source.formats = formats;
	drag_over_red();
	assert_string_equal(
		target->types, "image/png image/jpeg image/bmp text/html ");
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/html"), "Grüße");
	assert_string_equal(receive("text/plain"), "");
	assert_int_equal(source.requests, 1);
	finish();
	UNTIL(source.ends == 1);
	log_out();
}

POOP_TEST(x11_drag_out, edge, the_app_can_be_slower_than_the_user) {
	log_in();
	drag_over_red();
	let_go();
	assert_true(poop_x11_source_move(&source));
	move_to(300, 200); // on the way to something else
	settle();
	assert_ptr_equal(target->below, red.surface);
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/plain"), "Grüße");
	finish();
	UNTIL(source.ends == 1);
	assert_true(source.has_worked);
	settle();
	assert_int_equal(poop_x11_source_find(&source), green.id);
	log_out();
}

POOP_TEST(x11_drag_out, edge, the_next_one_works_as_well) {
	log_in();
	for (int i = 1; i <= 3; i++) {
		source.text = i == 2 ? "second" : "other";
		drag_over_red();
		UNTIL(source.is_welcome);
		let_go();
		poop_x11_source_drop(&source);
		UNTIL(target->is_dropped);
		assert_string_equal(receive("text/plain"), source.text);
		finish();
		UNTIL(source.ends == i);
		assert_true(source.has_worked);
	}
	log_out();
}

// The Wayland app never says that it is done, but the user goes on.
POOP_TEST(x11_drag_out, edge, a_new_one_replaces_the_last_one) {
	log_in();
	drag_over_red();
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	source.text = "second";
	drag_over_red();
	UNTIL(source.ends == 1);
	assert_false(source.has_worked);
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/plain"), "second");
	finish();
	UNTIL(source.ends == 2);
	assert_true(source.has_worked);
	log_out();
}

// XdndFinished says it only since version 5.
POOP_TEST(x11_drag_out, edge, old_apps_hear_that_it_is_over) {
	log_in();
	source.version = 4;
	drag_over_red();
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	finish();
	UNTIL(source.ends == 1);
	assert_false(source.has_worked);
	assert_int_equal(source.action_there, XCB_ATOM_NONE);
	log_out();
}

POOP_TEST(x11_drag_out, failure, some_apps_are_too_old) {
	log_in();
	source.version = 2;
	start();
	drag_to(52, 52);
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_null(target->below);
	assert_int_equal(source.answers, 0);
	poop_x11_source_drop(&source);
	settle();
	source.version = 3;
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_ptr_equal(target->below, red.surface);
	let_go();
	log_out();
}

POOP_TEST(x11_drag_out, failure, nobody_may_want_it) {
	log_in();
	drag_over_red();
	drag_to(52, 0); // the background
	assert_true(poop_x11_source_move(&source));
	settle();
	let_go();
	poop_x11_source_drop(&source); // although it knows better
	UNTIL(source.ends == 1);
	assert_false(source.has_worked);
	assert_false(target->is_dropped);
	settle();
	assert_int_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	log_out();
}

POOP_TEST(x11_drag_out, failure, the_app_can_give_up) {
	log_in();
	drag_over_red();
	poop_x11_source_leave(&source); // because of Escape
	settle();
	assert_null(target->below);
	assert_false(target->is_dropped);
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_ptr_equal(target->below, red.surface);
	poop_x11_source_give_up(&source);
	settle();
	assert_null(target->below);
	let_go();
	assert_int_equal(source.ends, 0);
	log_out();
}

POOP_TEST(x11_drag_out, failure, the_app_can_crash) {
	log_in();
	struct poop_x11_app other; // without any, Xwayland ends after a while
	poop_x11_app_start(&other, &helper);
	drag_over_red();
	poop_x11_app_stop(&app);
	UNTIL(target->below == NULL);
	assert_false(target->is_dropped);
	let_go();
	assert_ptr_equal(wayland.pointed, red.surface);
	poop_x11_app_stop(&other);
	log_out();
}

POOP_TEST(x11_drag_out, failure, the_x_server_can_crash) {
	log_in();
	drag_over_red();
	xcb_disconnect(app.x11);
	app.x11 = NULL;
	assert_int_equal(kill(poop_helper_xwayland(&helper), SIGKILL), 0);
	UNTIL(target->below == NULL);
	let_go();
	assert_false(poop_helper_has_ended(&helper));
	assert_ptr_equal(wayland.pointed, red.surface);
	log_out();
}

POOP_TEST(x11_drag_out, failure, the_other_app_can_crash) {
	log_in();
	drag_over_red();
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	poop_app_crash(&wayland);
	for (int i = 0; source.ends == 0; i++) {
		poop_helper_turn(&helper, i);
		poop_x11_app_read(&app);
	}
	assert_false(source.has_worked);
	log_out();
}

// Every X11 app can send messages to all others.
POOP_TEST(x11_drag_out, failure, no_other_app_can_interfere) {
	log_in();
	struct poop_x11_app other;
	struct poop_x11_source stranger;
	poop_x11_app_start(&other, &helper);
	poop_x11_source_start(&stranger, &other, other.screen->root, "text");
	drag_over_red();
	stranger.target = source.target;
	poop_x11_source_drop(&stranger);
	poop_x11_source_leave(&stranger);
	poop_x11_app_sync(&other);
	settle();
	assert_ptr_equal(target->below, red.surface);
	assert_false(target->is_dropped);
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/plain"), "Grüße");
	poop_x11_app_stop(&other);
	log_out();
}

// It has let go, and says nothing more.
POOP_TEST(x11_drag_out, failure, a_silent_app_loses_it) {
	log_in_hastily();
	drag_over_red();
	let_go();
	UNTIL(target->below == NULL);
	settle();
	assert_int_equal(poop_x11_source_find(&source), XCB_WINDOW_NONE);
	poop_x11_source_drop(&source); // too late
	settle();
	assert_false(target->is_dropped);
	log_out();
}

POOP_TEST(x11_drag_action, normal, the_target_decides_among_those_allowed) {
	log_in();
	target->wish = MOVE;
	source.action = "XdndActionMove";
	drag_over_red();
	UNTIL(source.is_welcome);
	assert_true(is_action("XdndActionMove"));
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	finish();
	UNTIL(source.ends == 1);
	assert_true(is_action("XdndActionMove"));
	log_out();
}

// The one that wants to move may also get to know that it is a copy.
POOP_TEST(x11_drag_action, edge, a_copy_is_always_possible) {
	log_in();
	target->wish = COPY;
	source.action = "XdndActionMove";
	drag_over_red();
	UNTIL(source.is_welcome);
	assert_true(is_action("XdndActionCopy"));
	source.action = "XdndActionLink"; // nobody else knows that
	assert_true(poop_x11_source_move(&source));
	settle();
	assert_true(source.is_welcome);
	assert_true(is_action("XdndActionCopy"));
	let_go();
	log_out();
}

// The user has pressed Shift.
POOP_TEST(x11_drag_action, edge, the_app_can_change_its_mind) {
	log_in();
	target->wish = (uint32_t)MOVE;
	drag_over_red();
	settle();
	assert_false(source.is_welcome);
	source.action = "XdndActionMove";
	assert_true(poop_x11_source_move(&source));
	UNTIL(source.is_welcome);
	assert_true(is_action("XdndActionMove"));
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	assert_string_equal(receive("text/plain"), "Grüße");
	log_out();
}

// At the same moment as the drop, so that nobody could answer yet.
POOP_TEST(x11_drag_action, edge, that_can_be_at_the_end) {
	log_in();
	target->wish = (uint32_t)MOVE;
	drag_over_red();
	let_go();
	source.action = "XdndActionMove";
	assert_true(poop_x11_source_move(&source));
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	finish();
	UNTIL(source.ends == 1);
	assert_true(source.has_worked);
	assert_true(is_action("XdndActionMove"));
	log_out();
}

// Then the target asks the user, and it is one of those that the app has
// listed.
POOP_TEST(x11_drag_action, edge, the_user_can_be_asked) {
	log_in();
	target->wish = ASK;
	source.action = "XdndActionAsk";
	poop_x11_app_set_names(
		&green, "XdndActionList", "XdndActionCopy", "XdndActionMove");
	drag_over_red();
	UNTIL(source.is_welcome);
	assert_true(is_action("XdndActionAsk"));
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(target->is_dropped);
	wl_data_offer_set_actions(target->incoming, MOVE, MOVE);
	finish();
	UNTIL(source.ends == 1);
	assert_true(source.has_worked);
	assert_true(is_action("XdndActionMove"));
	log_out();
}

POOP_TEST(x11_drag_action, failure, the_target_may_not_do_what_it_wants) {
	log_in();
	target->wish = MOVE;
	drag_over_red();
	settle();
	assert_false(source.is_welcome);
	assert_int_equal(source.action_there, XCB_ATOM_NONE);
	let_go();
	poop_x11_source_drop(&source);
	UNTIL(source.ends == 1);
	assert_false(source.has_worked);
	assert_false(target->is_dropped);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_drag_out, normal, a_wayland_app_gets_it),
		POOP_CASE(x11_drag_out, normal, the_app_hears_whether_it_is_welcome),
		POOP_CASE(x11_drag_out, edge, x11_apps_need_no_help),
		POOP_CASE(x11_drag_out, edge, it_takes_something_to_drag),
		POOP_CASE(x11_drag_out, edge, there_can_be_many_formats),
		POOP_CASE(x11_drag_out, edge, the_app_can_be_slower_than_the_user),
		POOP_CASE(x11_drag_out, edge, the_next_one_works_as_well),
		POOP_CASE(x11_drag_out, edge, a_new_one_replaces_the_last_one),
		POOP_CASE(x11_drag_out, edge, old_apps_hear_that_it_is_over),
		POOP_CASE(x11_drag_out, failure, some_apps_are_too_old),
		POOP_CASE(x11_drag_out, failure, nobody_may_want_it),
		POOP_CASE(x11_drag_out, failure, the_app_can_give_up),
		POOP_CASE(x11_drag_out, failure, the_app_can_crash),
		POOP_CASE(x11_drag_out, failure, the_x_server_can_crash),
		POOP_CASE(x11_drag_out, failure, the_other_app_can_crash),
		POOP_CASE(x11_drag_out, failure, no_other_app_can_interfere),
		POOP_CASE(x11_drag_out, failure, a_silent_app_loses_it),
		POOP_CASE(
			x11_drag_action, normal, the_target_decides_among_those_allowed),
		POOP_CASE(x11_drag_action, edge, a_copy_is_always_possible),
		POOP_CASE(x11_drag_action, edge, the_app_can_change_its_mind),
		POOP_CASE(x11_drag_action, edge, that_can_be_at_the_end),
		POOP_CASE(x11_drag_action, edge, the_user_can_be_asked),
		POOP_CASE(
			x11_drag_action, failure, the_target_may_not_do_what_it_wants),
	};
	return POOP_RUN(cases);
}
