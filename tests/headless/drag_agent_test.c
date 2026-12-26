// An X11 app drags something onto windows that its X server doesn't know. Our
// helper is its agent, and here a stand-in. The app keeps the mouse meanwhile.
#include "app.h"
#include "devices.h"
#include "exchange.h"
#include "poop_test.h"
#include "stage.h"
#include "x11.h"

#include <wayland-client-protocol.h>
#include <wlr/types/wlr_output.h>

#include <linux/input-event-codes.h>
#include <poopwm-x11-v1-client-protocol.h>
#include <stddef.h>
#include <stdint.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	NOTHING = POOPWM_X11_SERVER_V1_BELOW_NOTHING,
	ITSELF = POOPWM_X11_SERVER_V1_BELOW_ITSELF,
	OTHER = POOPWM_X11_SERVER_V1_BELOW_OTHER,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app wayland;
static struct poop_app_window red; // of the Wayland app, on the left
static struct poop_x11 x11;
static struct poop_x11_window green; // of the X11 app, on the right
static struct poop_exchange *source; // what the helper drags
static struct poop_exchange *target; // what the Wayland app gets
static struct wl_surface *hidden; // of the helper

static void sync_all(void) {
	poop_app_sync(&wayland);
	poop_x11_sync(&x11);
	poop_app_sync(&wayland);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 400, 300);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&wayland, stage.display);
	poop_x11_start(&x11, stage.display);
	source = &x11.helper.exchange;
	target = &wayland.exchange;
	poop_app_open(&wayland, &red, RED);
	poop_x11_open(&x11, &green, GREEN, 100, 60);
	hidden = wl_compositor_create_surface(x11.helper.compositor);
	assert_non_null(hidden);
	poopwm_x11_window_v1_set_drop_surface(green.window, hidden);
	sync_all();
}

static void leave(void) {
	poop_x11_close(&green);
	wl_surface_destroy(hidden);
	poop_x11_stop(&x11);
	poop_app_stop(&wayland);
	poop_stage_close(&stage);
}

static void log_out(void) {
	assert_false(x11.helper.is_broken); // it has made no mistake
	leave();
}

static void move_by(int x, int y) {
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	sync_all();
}

static void press_at(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_end_frame(0);
	sync_all();
}

static void let_go(void) {
	poop_release_button(0);
	poop_end_frame(0);
	sync_all();
}

// As the helper does once the X11 app has said what it drags.
static void start_drag(const char *text) {
	struct poop_app_window window = {.app = &x11.helper, .surface = hidden};
	poop_app_drag(&window, text, 0, 0, 0);
	sync_all();
}

static void drop(void) {
	poopwm_x11_server_v1_drop(x11.server);
	sync_all();
}

// Out of the X11 window, over the Wayland one at 52, 52.
static void drag_over_red(const char *text) {
	press_at(252, 52);
	move_by(-200, 0);
	start_drag(text);
	assert_ptr_equal(target->below, red.surface);
}

// What the helper hears while a button is held.

POOP_TEST(x11_held, normal, the_helper_knows_what_is_below) {
	log_in();
	assert_int_equal(x11.below, NOTHING);
	press_at(252, 52);
	assert_int_equal(x11.below, ITSELF);
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	move_by(10, 0);
	assert_int_equal(x11.below_changes, 2);
	move_by(190, 0);
	assert_int_equal(x11.below, ITSELF);
	let_go();
	assert_int_equal(x11.below, NOTHING);
	move_by(-200, 0);
	assert_int_equal(x11.below_changes, 4);
	log_out();
}

POOP_TEST(x11_held, edge, a_menu_belongs_to_the_app) {
	log_in();
	struct poop_x11_window blue;
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 30, 30, 50, 50);
	press_at(252, 52);
	move_by(-200, 0);
	assert_int_equal(x11.below, ITSELF);
	poopwm_x11_popup_v1_place(blue.popup, 30, 30); // where it is
	sync_all();
	move_by(1, 0);
	assert_int_equal(x11.below, ITSELF);
	move_by(49, 0);
	assert_int_equal(x11.below, OTHER);
	let_go();
	poop_x11_close(&blue);
	log_out();
}

// Many apps show what they drag in a window that follows the cursor.
POOP_TEST(x11_held, edge, what_follows_the_cursor_does_not_count) {
	log_in();
	struct poop_x11_window blue;
	press_at(252, 52);
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 250, 50, 50, 50);
	move_by(-200, 0);
	poopwm_x11_popup_v1_place(blue.popup, 50, 50);
	sync_all();
	move_by(1, 0);
	assert_int_equal(poop_stage_color(&stage, monitor, 53, 52), BLUE);
	assert_int_equal(x11.below, OTHER);
	let_go();
	assert_null(wayland.pointed);
	assert_ptr_equal(x11.xwayland.pointed, blue.surface); // it counts again
	poop_x11_close(&blue);
	log_out();
}

POOP_TEST(x11_held, edge, it_can_come_back_meanwhile) {
	log_in();
	struct poop_x11_window blue;
	press_at(252, 52);
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 250, 50, 50, 50);
	poopwm_x11_popup_v1_place(blue.popup, 100, 50);
	sync_all();
	wl_surface_attach(blue.surface, NULL, 0, 0);
	wl_surface_commit(blue.surface);
	poop_x11_draw_as(&blue, 50, 50);
	poopwm_x11_popup_v1_place(blue.popup, 50, 50);
	sync_all();
	move_by(-200, 0);
	assert_int_equal(poop_stage_color(&stage, monitor, 53, 52), BLUE);
	assert_int_equal(x11.below, OTHER);
	let_go();
	poop_x11_close(&blue);
	log_out();
}

// Where the mouse went through it before, it still does.
POOP_TEST(x11_held, edge, its_holes_stay) {
	log_in();
	struct poop_x11_window blue;
	press_at(252, 52);
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 250, 50, 50, 50);
	struct wl_region *region =
		wl_compositor_create_region(x11.xwayland.compositor);
	wl_region_add(region, 0, 0, 10, 50);
	wl_surface_set_input_region(blue.surface, region);
	wl_surface_commit(blue.surface);
	wl_region_destroy(region);
	sync_all();
	poopwm_x11_popup_v1_place(blue.popup, 50, 50);
	sync_all();
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	let_go();
	assert_ptr_equal(x11.xwayland.pointed, blue.surface);
	move_by(20, 0);
	assert_ptr_equal(wayland.pointed, red.surface);
	poop_x11_close(&blue);
	log_out();
}

// Such as a panel without a border, which the app moves itself.
POOP_TEST(x11_held, edge, a_window_can_follow_its_own_button) {
	log_in();
	struct poop_x11_window blue;
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 250, 100, 50, 50);
	press_at(252, 102);
	poopwm_x11_popup_v1_place(blue.popup, 50, 100);
	sync_all();
	move_by(-200, 0);
	assert_int_equal(x11.below, ITSELF);
	let_go();
	assert_ptr_equal(x11.xwayland.pointed, blue.surface);
	poop_x11_close(&blue);
	log_out();
}

POOP_TEST(x11_held, edge, the_background_is_something_else) {
	log_in();
	press_at(252, 52);
	move_by(0, -52);
	assert_int_equal(x11.below, OTHER);
	move_by(0, 52);
	assert_int_equal(x11.below, ITSELF);
	let_go();
	log_out();
}

POOP_TEST(x11_held, failure, menus_move_without_a_button) {
	log_in();
	struct poop_x11_window blue;
	poop_x11_open_popup(&x11, &blue, &green, BLUE, 250, 50, 50, 50);
	poop_move_mouse_home(0);
	move_by(52, 40);
	poopwm_x11_popup_v1_place(blue.popup, 50, 50);
	sync_all();
	move_by(0, 12);
	assert_ptr_equal(x11.xwayland.pointed, blue.surface);
	assert_null(wayland.pointed);
	poop_press_button(0);
	poop_end_frame(0);
	sync_all();
	assert_int_equal(x11.below, ITSELF);
	let_go();
	poop_x11_close(&blue);
	log_out();
}

POOP_TEST(x11_held, failure, it_hears_nothing_about_other_apps) {
	log_in();
	press_at(52, 52);
	move_by(200, 0);
	let_go();
	press_at(252, 52);
	assert_int_equal(x11.below_changes, 1);
	let_go();
	assert_int_equal(x11.below_changes, 2);
	press_at(52, 52);
	move_by(200, 0);
	assert_int_equal(x11.below_changes, 2);
	let_go();
	log_out();
}

POOP_TEST(x11_held, failure, the_window_can_go_meanwhile) {
	log_in();
	struct poop_x11_window blue;
	poop_x11_open_popup(&x11, &blue, NULL, BLUE, 250, 100, 50, 50);
	press_at(252, 102);
	assert_int_equal(x11.below, ITSELF);
	poop_x11_close(&blue);
	move_by(-200, 0);
	assert_int_equal(x11.below, NOTHING);
	let_go();
	log_out();
}

// What the helper drags for the app.

POOP_TEST(x11_drag, normal, a_wayland_app_gets_it) {
	log_in();
	drag_over_red("hello");
	assert_int_equal(target->x, 50);
	assert_true(source->is_wanted);
	move_by(5, 3);
	assert_int_equal(target->x, 55);
	assert_int_equal(target->y, 53);
	let_go();
	assert_false(target->is_dropped); // the app has not said so yet
	drop();
	assert_string_equal(poop_app_take(&wayland, &x11.helper), "hello");
	sync_all();
	assert_int_equal(source->finishes, 1);
	log_out();
}

// It draws the cursor, and Escape is for it, too.
POOP_TEST(x11_drag, normal, the_app_keeps_mouse_and_keys) {
	log_in();
	press_at(252, 52);
	int entries = x11.xwayland.entries;
	move_by(-200, 0);
	start_drag("hello");
	assert_ptr_equal(target->below, red.surface);
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	assert_null(wayland.pointed);
	poop_tap(0, KEY_ESC);
	sync_all();
	assert_string_equal(x11.xwayland.keys, "+1 -1 ");
	let_go();
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	drop();
	assert_null(x11.xwayland.pointed);
	assert_ptr_equal(wayland.pointed, red.surface);
	assert_int_equal(x11.xwayland.entries, entries);
	assert_ptr_equal(x11.xwayland.focused, green.surface);
	log_out();
}

// There, the X server does everything itself.
POOP_TEST(x11_drag, edge, own_windows_are_no_target) {
	log_in();
	drag_over_red("hello");
	move_by(200, 0);
	assert_null(target->below);
	assert_null(source->below);
	assert_false(source->is_wanted);
	move_by(-200, 0);
	assert_ptr_equal(target->below, red.surface);
	assert_true(source->is_wanted);
	let_go();
	drop();
	assert_true(target->is_dropped);
	log_out();
}

POOP_TEST(x11_drag, edge, another_x_server_can_take_it) {
	log_in();
	struct poop_x11 next;
	struct poop_x11_window blue;
	poop_x11_start(&next, stage.display);
	poop_x11_open_popup(&next, &blue, NULL, BLUE, 30, 30, 50, 50);
	struct wl_surface *surface =
		wl_compositor_create_surface(next.helper.compositor);
	poopwm_x11_popup_v1_set_drop_surface(blue.popup, surface);
	poop_x11_sync(&next);
	press_at(252, 52);
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	assert_int_equal(next.below, NOTHING);
	start_drag("hello");
	poopwm_x11_server_v1_drop(next.server); // it is not for this one to say
	poop_x11_sync(&next);
	assert_ptr_equal(next.helper.exchange.below, surface);
	assert_int_equal(next.helper.exchange.x, 22);
	assert_false(next.helper.exchange.is_dropped);
	let_go();
	drop();
	poop_x11_sync(&next);
	assert_string_equal(poop_app_take(&next.helper, &x11.helper), "hello");
	wl_surface_destroy(surface);
	poop_x11_close(&blue);
	poop_x11_stop(&next);
	log_out();
}

// The app says what it drags when the user has let go already.
POOP_TEST(x11_drag, edge, the_user_can_be_faster) {
	log_in();
	press_at(252, 52);
	move_by(-200, 0);
	let_go();
	assert_ptr_equal(wayland.pointed, red.surface);
	start_drag("hello");
	assert_ptr_equal(target->below, red.surface);
	assert_int_equal(target->x, 50);
	move_by(300, 0); // what was let go stays there
	assert_ptr_equal(target->below, red.surface);
	assert_int_equal(target->x, 50);
	drop();
	assert_string_equal(poop_app_take(&wayland, &x11.helper), "hello");
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	log_out();
}

// The app drops when its button is up, whichever others are held.
POOP_TEST(x11_drag, edge, a_second_button_may_stay_down) {
	log_in();
	drag_over_red("hello");
	poop_press_right_button(0);
	let_go();
	assert_int_equal(x11.below, OTHER);
	drop();
	struct poop_app_window next;
	poop_app_open(&wayland, &next, BLUE); // the drag is over, so it gets keys
	assert_ptr_equal(wayland.focused, next.surface);
	poop_app_close(&next);
	assert_string_equal(poop_app_take(&wayland, &x11.helper), "hello");
	assert_null(target->below);
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	poop_release_right_button(0);
	poop_end_frame(0);
	sync_all();
	assert_ptr_equal(wayland.pointed, red.surface);
	log_out();
}

// The app can change its mind about what others may do with it.
POOP_TEST(x11_drag, edge, a_new_one_can_replace_it) {
	log_in();
	drag_over_red("hello");
	start_drag("bye");
	assert_ptr_equal(target->below, red.surface);
	assert_int_equal(source->refusals, 0);
	let_go();
	drop();
	assert_string_equal(poop_app_take(&wayland, &x11.helper), "bye");
	log_out();
}

POOP_TEST(x11_drag, edge, the_next_ones_start_anew) {
	log_in();
	drag_over_red("hello");
	let_go();
	drop();
	drag_over_red("again");
	let_go();
	drop();
	assert_string_equal(poop_app_take(&wayland, &x11.helper), "again");
	press_at(52, 52);
	poop_app_drag(&red, "bye", wayland.serial, 0, 0); // without a helper
	move_by(10, 0);
	move_by(10, 0);
	assert_int_equal(target->x, 70);
	let_go();
	assert_true(target->is_dropped);
	assert_ptr_equal(wayland.focused, red.surface);
	log_out();
}

// The app has crashed, or its helper hangs.
POOP_TEST(x11_drag, failure, the_next_click_ends_the_wait) {
	log_in();
	drag_over_red("hello");
	let_go();
	assert_int_equal(source->refusals, 0);
	poop_press_button(0);
	poop_end_frame(0);
	sync_all();
	assert_int_equal(source->refusals, 1);
	assert_null(target->below);
	assert_false(target->is_dropped);
	assert_ptr_equal(wayland.pointed, red.surface);
	assert_string_equal(wayland.clicks, "+272 ");
	assert_ptr_equal(wayland.focused, red.surface);
	let_go();
	log_out();
}

POOP_TEST(x11_drag, failure, it_takes_a_button_and_a_way_out) {
	log_in();
	start_drag("hello"); // no button
	assert_int_equal(source->refusals, 1);
	press_at(252, 52);
	start_drag("hello"); // still over the app
	assert_int_equal(source->refusals, 2);
	let_go();
	press_at(252, 52);
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	let_go();
	press_at(52, 52);
	start_drag("hello"); // this click is for another app
	assert_int_equal(source->refusals, 3);
	assert_ptr_equal(wayland.pointed, red.surface);
	assert_null(target->below);
	let_go();
	log_out();
}

// The user drags something in an X11 app, and another app wants to profit.
POOP_TEST(x11_drag, failure, it_is_only_for_the_helper) {
	log_in();
	press_at(252, 52);
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	poop_app_drag(&red, "hello", 0, 0, 0);
	assert_int_equal(target->refusals, 1);
	assert_ptr_equal(x11.xwayland.pointed, green.surface);
	let_go();
	log_out();
}

// Wayland apps can drag something that is only for themselves.
POOP_TEST(x11_drag, failure, there_has_to_be_something) {
	log_in();
	press_at(252, 52);
	move_by(-200, 0);
	assert_int_equal(x11.below, OTHER);
	start_drag(NULL);
	let_go();
	assert_ptr_equal(wayland.pointed, red.surface);
	log_out();
}

POOP_TEST(x11_drag, failure, nobody_may_want_it) {
	log_in();
	drag_over_red("hello");
	move_by(0, -52);
	assert_null(target->below);
	let_go();
	drop();
	assert_int_equal(source->refusals, 1);
	assert_int_equal(source->finishes, 0);
	assert_false(target->is_dropped);
	log_out();
}

// Only what the helper drags is for it to drop.
POOP_TEST(x11_drag, failure, drops_need_a_drag) {
	log_in();
	drop();
	press_at(52, 52);
	poop_app_drag(&red, "hello", wayland.serial, 0, 0);
	move_by(10, 0);
	assert_ptr_equal(target->below, red.surface);
	drop();
	assert_false(target->is_dropped);
	assert_ptr_equal(target->below, red.surface);
	let_go();
	assert_true(target->is_dropped);
	drag_over_red("bye");
	assert_false(target->is_dropped);
	drop();
	assert_true(target->is_dropped);
	log_out();
}

POOP_TEST(x11_drag, failure, a_crash_of_the_helper_ends_it) {
	log_in();
	drag_over_red("hello");
	poop_app_crash(&x11.helper);
	sync_all();
	assert_null(target->below);
	let_go();
	assert_ptr_equal(wayland.pointed, red.surface);
	leave();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_held, normal, the_helper_knows_what_is_below),
		POOP_CASE(x11_held, edge, a_menu_belongs_to_the_app),
		POOP_CASE(x11_held, edge, what_follows_the_cursor_does_not_count),
		POOP_CASE(x11_held, edge, it_can_come_back_meanwhile),
		POOP_CASE(x11_held, edge, its_holes_stay),
		POOP_CASE(x11_held, edge, a_window_can_follow_its_own_button),
		POOP_CASE(x11_held, edge, the_background_is_something_else),
		POOP_CASE(x11_held, failure, menus_move_without_a_button),
		POOP_CASE(x11_held, failure, it_hears_nothing_about_other_apps),
		POOP_CASE(x11_held, failure, the_window_can_go_meanwhile),
		POOP_CASE(x11_drag, normal, a_wayland_app_gets_it),
		POOP_CASE(x11_drag, normal, the_app_keeps_mouse_and_keys),
		POOP_CASE(x11_drag, edge, own_windows_are_no_target),
		POOP_CASE(x11_drag, edge, another_x_server_can_take_it),
		POOP_CASE(x11_drag, edge, the_user_can_be_faster),
		POOP_CASE(x11_drag, edge, a_second_button_may_stay_down),
		POOP_CASE(x11_drag, edge, a_new_one_can_replace_it),
		POOP_CASE(x11_drag, edge, the_next_ones_start_anew),
		POOP_CASE(x11_drag, failure, the_next_click_ends_the_wait),
		POOP_CASE(x11_drag, failure, it_takes_a_button_and_a_way_out),
		POOP_CASE(x11_drag, failure, it_is_only_for_the_helper),
		POOP_CASE(x11_drag, failure, there_has_to_be_something),
		POOP_CASE(x11_drag, failure, nobody_may_want_it),
		POOP_CASE(x11_drag, failure, drops_need_a_drag),
		POOP_CASE(x11_drag, failure, a_crash_of_the_helper_ends_it),
	};
	return POOP_RUN(cases);
}
