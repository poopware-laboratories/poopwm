// What the user drags from Wayland apps onto X11 windows, with the real
// Xwayland and our helper. How PoopWM finds the helper is in
// x11_windows_test.c.
#include "app.h"
#include "devices.h"
#include "exchange.h"
#include "helper.h"
#include "poop_test.h"
#include "stage.h"
#include "x11_app.h"
#include "x11_target.h"

#include "poopwm/platform/input.h"

#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_seat.h>

#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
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
	NEWEST = 5, // version of XDND
	PATIENCE_MS = 10000,
};

static struct poop_stage stage;
static struct poop_helper helper;
static struct poop_app wayland; // has the left half of the monitor
static struct poop_app_window red;
static struct poop_exchange *source; // of that app
static struct poop_x11_app app; // has the right half
static struct poop_x11_app_window green;
static struct poop_x11_target target;
static int mouse_x;
static int mouse_y;

static void log_in_without_target(void) {
	poop_stage_open(&stage);
	(void)poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0);
	mouse_x = 0;
	mouse_y = 0;
	poop_app_start(&wayland, stage.display);
	source = &wayland.exchange;
	poop_app_open(&wayland, &red, RED);
	poop_helper_start(&helper, stage.display, true);
	poop_x11_app_start(&app, &helper);
	poop_x11_app_create(&app, &green, GREEN, 100, 100);
}

static void log_in_with(uint32_t version) {
	log_in_without_target();
	poop_x11_target_start(&target, &app, green.id, version);
	poop_x11_app_show(&green);
	poop_app_sync(&wayland);
	assert_int_equal(green.x, 202);
}

static void log_in(void) { log_in_with(NEWEST); }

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
	poop_x11_app_read(&app);
}

#define UNTIL(condition) \
	do \
		for (int turn_ = 0; !(condition); turn_++) \
			turn(turn_); \
	while (false)

// Until everybody has heard of everything so far.
static void settle(void) {
	poop_app_sync(&wayland);
	poop_x11_app_sync(&app);
	poop_app_sync(&wayland);
	poop_x11_app_sync(&app);
}

// Goes straight there, and nowhere else on the way.
static void move_to(int x, int y) {
	poop_move_mouse(0, x - mouse_x, y - mouse_y);
	mouse_x = x;
	mouse_y = y;
	poop_end_frame(0);
	poop_app_sync(&wayland);
}

// Moves what is dragged onto an X11 window. Then it is for the helper.
static void move_over_x11(int x, int y) {
	move_to(x, y);
	const struct wlr_drag *drag = poop_input_seat(stage.input)->drag;
	assert_non_null(drag);
	assert_non_null(drag->focus_client);
	assert_ptr_equal(drag->focus_client->client, helper.client);
}

static void let_go(void) {
	poop_release_button(0);
	poop_end_frame(0);
	poop_app_sync(&wayland);
}

static void start_drag(const char *text) {
	move_to(52, 52);
	poop_press_button(0);
	poop_end_frame(0);
	poop_app_sync(&wayland);
	poop_app_drag(&red, text, wayland.serial, 0, 0);
}

// Moves it onto the X11 window, and waits until the app knows.
static void drag_over(const char *text) {
	int places = target.places;
	start_drag(text);
	move_over_x11(302, 52);
	UNTIL(target.places > places);
	settle();
}

static void expect_data(const char *format, const char *text) {
	poop_x11_target_ask(&target, format);
	UNTIL(target.has_answer);
	assert_true(target.has_data);
	assert_string_equal(target.data, text);
}

static void expect_nothing_dragged(void) {
	poop_x11_target_ask(&target, "UTF8_STRING");
	UNTIL(target.has_answer);
	assert_false(target.has_data);
}

POOP_TEST(x11_drop, normal, an_x11_app_gets_it) {
	log_in();
	drag_over("Grüße");
	assert_int_equal(target.version, NEWEST);
	assert_int_equal(target.x, 302);
	assert_int_equal(target.y, 52);
	assert_int_equal(target.action, poop_x11_app_atom(&app, "XdndActionCopy"));
	assert_int_equal(source->action, COPY);
	assert_int_equal(target.drops, 0);
	let_go();
	UNTIL(target.drops == 1);
	assert_true(source->is_performed);
	expect_data("UTF8_STRING", "Grüße");
	settle();
	assert_int_equal(source->finishes, 0);
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	assert_int_equal(source->refusals, 0);
	assert_int_equal(target.enters, 1);
	assert_int_equal(target.leaves, 0);
	log_out();
}

POOP_TEST(x11_drop, normal, a_menu_can_be_a_target) {
	log_in_without_target();
	struct poop_x11_app_window menu;
	poop_x11_app_create_menu(&app, &menu, BLUE, 210, 40, 100, 100);
	poop_x11_target_start(&target, &app, menu.id, NEWEST);
	poop_x11_app_show(&menu);
	drag_over("text");
	assert_int_equal(target.x, 302);
	assert_int_equal(target.y, 52);
	let_go();
	UNTIL(target.drops == 1);
	expect_data("text/plain", "text");
	log_out();
}

// Without a color, Xwayland would have nothing to show.
static xcb_window_t add_part(
	xcb_window_t parent, int16_t place, uint16_t width, uint16_t height) {
	const uint32_t color = BLUE;
	xcb_window_t part = xcb_generate_id(app.x11);
	xcb_create_window(app.x11, XCB_COPY_FROM_PARENT, part, parent, place, place,
		width, height, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
		XCB_CW_BACK_PIXEL, &color);
	xcb_map_window(app.x11, part);
	return part;
}

// So much that no pipe and no answer has room for it.
POOP_TEST(x11_drop, edge, it_can_be_large) {
	static char text[100000];
	memset(text, 'x', sizeof(text) - 1);
	log_in();
	drag_over(text);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_ask(&target, "UTF8_STRING");
	UNTIL(target.has_answer);
	assert_true(target.has_parts);
	assert_int_equal(target.size, strlen(text));
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

// Old toolkits have many windows in each other, and only one of them knows what
// to do.
POOP_TEST(x11_drop, edge, a_part_of_a_window_can_be_the_target) {
	log_in_without_target();
	xcb_window_t outer = add_part(green.id, 20, 60, 60);
	xcb_window_t inner = add_part(outer, 20, 60, 60);
	poop_x11_target_start(&target, &app, inner, NEWEST);
	poop_x11_app_show(&green);
	start_drag("text");
	move_over_x11(230, 30); // on the outer part
	settle();
	assert_int_equal(target.enters, 0);
	assert_false(source->is_wanted);
	move_to(250, 50);
	UNTIL(target.places == 1);
	assert_int_equal(target.x, 250);
	assert_int_equal(target.y, 50);
	assert_true(source->is_wanted);
	move_to(230, 30);
	UNTIL(target.leaves == 1);
	settle();
	assert_false(source->is_wanted);
	move_to(250, 50);
	UNTIL(target.enters == 2);
	let_go();
	UNTIL(target.drops == 1);
	expect_data("UTF8_STRING", "text");
	log_out();
}

// Messages have only room for three formats.
POOP_TEST(x11_drop, edge, there_can_be_many_formats) {
	log_in();
	drag_over("text");
	assert_false(target.has_list);
	assert_string_equal(target.types, "UTF8_STRING text/plain ");
	move_to(52, 52);
	UNTIL(target.leaves == 1);
	let_go();
	source->more_types = 9;
	drag_over("text");
	assert_true(target.has_list);
	assert_non_null(strstr(target.types, "application/x-8 "));
	let_go();
	log_out();
}

// Otherwise, a slow app would run behind the mouse.
POOP_TEST(x11_drop, edge, a_slow_app_only_gets_the_last_place) {
	log_in();
	target.is_slow = true;
	drag_over("text");
	for (int x = 303; x < 320; x++)
		move_to(x, 60);
	settle();
	assert_int_equal(target.places, 1);
	poop_x11_target_answer(&target);
	UNTIL(target.places == 2);
	assert_int_equal(target.x, 319);
	assert_int_equal(target.y, 60);
	poop_x11_target_answer(&target);
	settle();
	assert_int_equal(target.places, 2);
	let_go();
	UNTIL(target.drops == 1);
	log_out();
}

POOP_TEST(x11_drop, edge, the_user_can_be_faster_than_the_app) {
	log_in();
	target.is_slow = true;
	drag_over("text");
	move_to(310, 70);
	let_go();
	settle();
	assert_true(source->is_performed);
	assert_int_equal(target.drops, 0);
	poop_x11_target_answer(&target);
	UNTIL(target.places == 2); // it has to know where
	assert_int_equal(target.x, 310);
	assert_int_equal(target.drops, 0);
	poop_x11_target_answer(&target);
	UNTIL(target.drops == 1);
	expect_data("UTF8_STRING", "text");
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

POOP_TEST(x11_drop, edge, the_next_one_works_as_well) {
	log_in();
	for (int i = 1; i <= 3; i++) {
		drag_over(i == 2 ? "second" : "other");
		let_go();
		UNTIL(target.drops == i);
		expect_data("UTF8_STRING", i == 2 ? "second" : "other");
		poop_x11_target_finish(&target, "XdndActionCopy");
		UNTIL(source->finishes == i);
		expect_nothing_dragged();
	}
	assert_int_equal(target.enters, 3);
	assert_int_equal(source->refusals, 0);
	log_out();
}

// It waits for an app that never says that it is done.
POOP_TEST(x11_drop, edge, a_new_one_replaces_the_last_one) {
	log_in();
	drag_over("first");
	let_go();
	UNTIL(target.drops == 1);
	drag_over("second");
	assert_int_equal(target.enters, 2);
	expect_data("UTF8_STRING", "second");
	let_go();
	UNTIL(target.drops == 2);
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

POOP_TEST(x11_drop, failure, the_app_can_refuse) {
	log_in();
	target.refuses = true;
	drag_over("text");
	UNTIL(!source->is_wanted);
	assert_int_equal(source->action, 0);
	let_go();
	UNTIL(source->refusals == 1);
	settle();
	assert_int_equal(target.leaves, 1);
	assert_int_equal(target.drops, 0);
	assert_int_equal(source->finishes, 0);
	expect_nothing_dragged();
	log_out();
}

POOP_TEST(x11_drop, failure, the_app_can_refuse_too_late) {
	log_in();
	target.is_slow = true;
	target.refuses = true;
	drag_over("text");
	let_go();
	settle();
	assert_int_equal(source->refusals, 0);
	poop_x11_target_answer(&target);
	UNTIL(source->refusals == 1);
	UNTIL(target.leaves == 1);
	assert_int_equal(target.drops, 0);
	log_out();
}

POOP_TEST(x11_drop, failure, the_app_can_fail) {
	log_in();
	drag_over("text");
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&target, NULL);
	UNTIL(source->refusals == 1);
	assert_int_equal(source->finishes, 0);
	log_out();
}

// Nobody has used versions before 3 for more than 20 years.
// The Wayland app has heard from the other one that it is welcome.
POOP_TEST(x11_drop, failure, the_next_window_may_take_nothing) {
	log_in();
	struct poop_x11_app_window menu;
	poop_x11_app_create_menu(&app, &menu, BLUE, 210, 150, 100, 100);
	poop_x11_app_show(&menu);
	drag_over("text");
	assert_true(source->is_wanted);
	move_to(250, 200);
	UNTIL(!source->is_wanted);
	assert_int_equal(target.leaves, 1);
	let_go();
	UNTIL(source->refusals == 1);
	assert_int_equal(target.drops, 0);
	log_out();
}

// Every X11 app can send messages to all others.
POOP_TEST(x11_drop, failure, no_other_app_can_answer) {
	log_in();
	struct poop_x11_target stranger;
	poop_x11_target_start(&stranger, &app, app.screen->root, NEWEST);
	drag_over("text");
	stranger.source = target.source;
	stranger.version = NEWEST;
	stranger.refuses = true;
	poop_x11_target_answer(&stranger);
	settle();
	assert_true(source->is_wanted);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&stranger, "XdndActionCopy");
	settle();
	assert_int_equal(source->finishes, 0);
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

POOP_TEST(x11_drop, failure, some_apps_take_nothing) {
	log_in_with(2);
	start_drag("text");
	move_over_x11(302, 52);
	settle();
	assert_int_equal(target.enters, 0);
	assert_false(source->is_wanted);
	let_go();
	UNTIL(source->refusals == 1);
	log_out();
}

POOP_TEST(x11_drop_action, normal, the_app_decides_among_those_allowed) {
	log_in();
	source->allowed = (uint32_t)COPY | (uint32_t)MOVE;
	target.wish = "XdndActionMove";
	drag_over("text");
	assert_int_equal(target.action, poop_x11_app_atom(&app, "XdndActionCopy"));
	UNTIL(source->action == MOVE);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&target, "XdndActionMove");
	UNTIL(source->finishes == 1);
	assert_int_equal(source->action, MOVE);
	log_out();
}

POOP_TEST(x11_drop_action, edge, a_copy_is_not_always_possible) {
	log_in();
	source->allowed = MOVE;
	target.wish = "XdndActionMove";
	drag_over("text");
	assert_int_equal(target.action, poop_x11_app_atom(&app, "XdndActionMove"));
	move_to(52, 52);
	let_go();
	source->allowed = ASK;
	target.wish = "XdndActionAsk";
	drag_over("text");
	assert_int_equal(target.action, poop_x11_app_atom(&app, "XdndActionAsk"));
	UNTIL(source->action == ASK);
	let_go();
	log_out();
}

// The user is asked, and then it is one of the others.
POOP_TEST(x11_drop_action, edge, it_can_change_at_the_end) {
	log_in();
	source->allowed = (uint32_t)COPY | (uint32_t)MOVE | (uint32_t)ASK;
	target.wish = "XdndActionAsk";
	drag_over("text");
	UNTIL(source->action == ASK);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&target, "XdndActionMove");
	UNTIL(source->finishes == 1);
	assert_int_equal(source->action, MOVE);
	log_out();
}

// Before version 5, they could not say what they have done.
POOP_TEST(x11_drop_action, edge, old_apps_do_what_they_said) {
	log_in_with(4);
	source->allowed = (uint32_t)COPY | (uint32_t)MOVE;
	target.wish = "XdndActionMove";
	drag_over("text");
	assert_int_equal(target.version, 4);
	UNTIL(source->action == MOVE);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&target, NULL);
	UNTIL(source->finishes == 1);
	assert_int_equal(source->action, MOVE);
	assert_int_equal(source->refusals, 0);
	log_out();
}

// They expect that it is a copy, and never hear that it was finished.
POOP_TEST(x11_drop_action, edge, old_wayland_apps_only_give_a_copy) {
	log_in();
	source->is_old = true;
	target.wish = "XdndActionMove";
	drag_over("text");
	assert_int_equal(target.action, poop_x11_app_atom(&app, "XdndActionCopy"));
	let_go();
	UNTIL(target.drops == 1);
	expect_data("UTF8_STRING", "text");
	poop_x11_target_finish(&target, "XdndActionMove");
	UNTIL(source->refusals == 1);
	settle();
	assert_false(poop_helper_has_ended(&helper));
	log_out();
}

// The Wayland app would delete what it wants to keep.
POOP_TEST(x11_drop_action, failure, the_app_cannot_take_what_is_not_allowed) {
	log_in();
	target.wish = "XdndActionMove";
	drag_over("text");
	assert_int_equal(source->action, COPY);
	target.wish = "XdndActionLink";
	move_to(310, 60);
	settle();
	assert_int_equal(source->action, COPY);
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_target_finish(&target, "XdndActionMove");
	UNTIL(source->finishes == 1);
	assert_int_equal(source->action, COPY);
	log_out();
}

POOP_TEST(x11_drop_end, normal, leaving_the_window_ends_it) {
	log_in();
	drag_over("text");
	move_to(52, 60);
	UNTIL(target.leaves == 1);
	expect_nothing_dragged();
	let_go();
	settle();
	assert_int_equal(target.drops, 0);
	assert_int_equal(target.leaves, 1);
	log_out();
}

// It answers to something that is over.
POOP_TEST(x11_drop_end, edge, late_answers_change_nothing) {
	log_in();
	drag_over("text");
	move_to(52, 60);
	UNTIL(target.leaves == 1);
	poop_x11_target_answer(&target);
	poop_x11_target_finish(&target, "XdndActionCopy");
	settle();
	assert_int_equal(source->finishes, 0);
	assert_int_equal(source->refusals, 0);
	move_to(302, 52);
	UNTIL(target.enters == 2);
	poop_x11_target_finish(&target, "XdndActionCopy"); // but nothing dropped
	settle();
	let_go();
	UNTIL(target.drops == 1);
	assert_int_equal(source->finishes, 0);
	target.refuses = true;
	poop_x11_target_answer(&target); // but it has it already
	settle();
	assert_true(source->is_wanted);
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

// The helper has removed its surface when it hears that something is over it.
POOP_TEST(x11_drop_end, edge, a_window_can_go_just_before) {
	log_in();
	drag_over("text");
	move_to(52, 60);
	settle();
	xcb_unmap_window(app.x11, green.id);
	assert_true(xcb_flush(app.x11) > 0);
	struct pollfd news = {
		.fd = wl_client_get_fd(helper.client), .events = POLLIN};
	assert_int_equal(poll(&news, 1, PATIENCE_MS), 1);
	move_to(302, 52);
	settle();
	assert_int_equal(target.enters, 1);
	assert_false(poop_helper_has_ended(&helper));
	let_go();
	log_out();
}

POOP_TEST(x11_drop_end, edge, a_hidden_window_can_still_take_it) {
	log_in();
	drag_over("text");
	let_go();
	UNTIL(target.drops == 1);
	poop_x11_app_hide(&green);
	expect_data("UTF8_STRING", "text");
	poop_x11_target_finish(&target, "XdndActionCopy");
	UNTIL(source->finishes == 1);
	log_out();
}

POOP_TEST(x11_drop_end, failure, the_x11_app_may_be_gone) {
	log_in();
	drag_over("text");
	let_go();
	UNTIL(target.drops == 1);
	assert_int_equal(source->refusals, 0);
	struct poop_x11_app other; // without any, Xwayland ends after a while
	poop_x11_app_start(&other, &helper);
	poop_x11_app_stop(&app);
	for (int i = 0; source->refusals == 0; i++) {
		poop_helper_turn(&helper, i);
		poop_app_sync(&wayland);
	}
	assert_int_equal(source->finishes, 0);
	poop_x11_app_stop(&other);
	log_out();
}

POOP_TEST(x11_drop_end, failure, a_part_of_a_window_may_be_gone) {
	log_in_without_target();
	xcb_window_t part = add_part(green.id, 0, 196, 296);
	poop_x11_target_start(&target, &app, part, NEWEST);
	target.is_slow = true;
	poop_x11_app_show(&green);
	drag_over("text");
	assert_true(source->is_wanted);
	xcb_destroy_window(app.x11, part);
	settle();
	assert_false(source->is_wanted);
	let_go();
	UNTIL(source->refusals == 1);
	log_out();
}

POOP_TEST(x11_drop_end, failure, the_wayland_app_may_be_gone) {
	log_in();
	drag_over("text");
	poop_app_crash(&wayland);
	for (int i = 0; target.leaves == 0; i++) {
		poop_helper_turn(&helper, i);
		poop_x11_app_read(&app);
	}
	assert_int_equal(target.drops, 0);
	poop_x11_target_ask(&target, "UTF8_STRING");
	for (int i = 0; !target.has_answer; i++) {
		poop_helper_turn(&helper, i);
		poop_x11_app_read(&app);
	}
	assert_false(target.has_data);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_drop, normal, an_x11_app_gets_it),
		POOP_CASE(x11_drop, normal, a_menu_can_be_a_target),
		POOP_CASE(x11_drop, edge, a_part_of_a_window_can_be_the_target),
		POOP_CASE(x11_drop, edge, there_can_be_many_formats),
		POOP_CASE(x11_drop, edge, it_can_be_large),
		POOP_CASE(x11_drop, edge, a_slow_app_only_gets_the_last_place),
		POOP_CASE(x11_drop, edge, the_user_can_be_faster_than_the_app),
		POOP_CASE(x11_drop, edge, the_next_one_works_as_well),
		POOP_CASE(x11_drop, edge, a_new_one_replaces_the_last_one),
		POOP_CASE(x11_drop, failure, the_app_can_refuse),
		POOP_CASE(x11_drop, failure, the_app_can_refuse_too_late),
		POOP_CASE(x11_drop, failure, the_app_can_fail),
		POOP_CASE(x11_drop, failure, some_apps_take_nothing),
		POOP_CASE(x11_drop, failure, the_next_window_may_take_nothing),
		POOP_CASE(x11_drop, failure, no_other_app_can_answer),
		POOP_CASE(x11_drop_action, normal, the_app_decides_among_those_allowed),
		POOP_CASE(x11_drop_action, edge, a_copy_is_not_always_possible),
		POOP_CASE(x11_drop_action, edge, it_can_change_at_the_end),
		POOP_CASE(x11_drop_action, edge, old_apps_do_what_they_said),
		POOP_CASE(x11_drop_action, edge, old_wayland_apps_only_give_a_copy),
		POOP_CASE(
			x11_drop_action, failure, the_app_cannot_take_what_is_not_allowed),
		POOP_CASE(x11_drop_end, normal, leaving_the_window_ends_it),
		POOP_CASE(x11_drop_end, edge, late_answers_change_nothing),
		POOP_CASE(x11_drop_end, edge, a_window_can_go_just_before),
		POOP_CASE(x11_drop_end, edge, a_hidden_window_can_still_take_it),
		POOP_CASE(x11_drop_end, failure, the_x11_app_may_be_gone),
		POOP_CASE(x11_drop_end, failure, a_part_of_a_window_may_be_gone),
		POOP_CASE(x11_drop_end, failure, the_wayland_app_may_be_gone),
	};
	return POOP_RUN(cases);
}
