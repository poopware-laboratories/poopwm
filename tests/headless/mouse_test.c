// Moves and resizes windows with the mouse, and looks at what the user would
// see.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"

#include <wlr/types/wlr_output.h>

#include <stddef.h>
#include <stdint.h>
#include <xdg-shell-client-protocol.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	WIDTH = 400, // of the monitor
	HEIGHT = 300,
};

static struct poop_stage stage;
static struct poop_app app;
static struct wlr_output *monitor;
static struct poop_app_window window; // red, fills the monitor
static struct poop_app_window dialog; // green, floats over its middle
static struct poop_app_window neighbor; // blue, see log_in_with_two()

// The dialog is at 150, 120 without its border, and 100 x 60 pixels large.
static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, RED);
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static uint32_t color_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

// Neither of the apps nor of the monitor behind them.
static void expect_border(int x, int y) {
	uint32_t color = color_at(x, y);
	assert_int_not_equal(color, RED);
	assert_int_not_equal(color, GREEN);
	assert_int_not_equal(color, BLUE);
	assert_int_not_equal(color, 0);
}

// That a window of this color is here, without its border, and nothing else is
// above it.
static void expect_at(uint32_t color, int x, int y, int width, int height) {
	assert_int_equal(color_at(x, y), color);
	assert_int_equal(color_at(x + width - 1, y + height - 1), color);
	expect_border(x - 1, y - 1);
	expect_border(x + width, y + height);
	assert_int_not_equal(color_at(x - 3, y - 3), color);
	assert_int_not_equal(color_at(x + width + 2, y + height + 2), color);
}

static void expect_size(
	const struct poop_app_window *one, int width, int height) {
	assert_int_equal(one->width, width);
	assert_int_equal(one->height, height);
}

// Draws the window in the size that the compositor wants.
static void follow(struct poop_app_window *one) {
	poop_app_draw(one, one->width, one->height);
}

static void move(int x, int y) {
	poop_move_mouse(0, x, y);
	poop_end_frame(0);
	poop_app_sync(&app);
}

static void point_at(int x, int y) {
	poop_move_mouse_home(0);
	move(x, y);
}

static void press(void) {
	poop_press_button(0);
	poop_end_frame(0);
	poop_app_sync(&app);
}

static void release(void) {
	poop_release_button(0);
	poop_end_frame(0);
	poop_app_sync(&app);
}

// Takes hold of what is there with Super and the left button.
static void grip(int x, int y) {
	point_at(x, y);
	poop_press(0, KEY_LEFTMETA);
	press();
	poop_release(0, KEY_LEFTMETA); // it is only needed at the start
	poop_app_sync(&app);
}

// The same with the right button.
static void grip_side(int x, int y) {
	point_at(x, y);
	poop_press(0, KEY_LEFTMETA);
	poop_press_right_button(0);
	poop_end_frame(0);
	poop_release(0, KEY_LEFTMETA);
	poop_app_sync(&app);
}

static void release_side(void) {
	poop_release_right_button(0);
	poop_end_frame(0);
	poop_app_sync(&app);
}

// That a tile of this color has this part of the monitor, from its upper to its
// lower end.
static void expect_column(uint32_t color, int x, int width) {
	assert_int_equal(color_at(x + 2, 2), color);
	assert_int_equal(color_at(x + width - 3, HEIGHT - 3), color);
	expect_border(x, 0);
	expect_border(x + width - 1, HEIGHT - 1);
}

// That the monitor is divided between two tiles of these colors.
static void expect_tiles(uint32_t left, uint32_t right) {
	expect_column(left, 0, 200);
	expect_column(right, 200, 200);
}

// The same, but the window has only the left half, and another one the right
// half. The dialog is gone.
static void log_in_with_two(void) {
	log_in();
	poop_app_close(&dialog);
	poop_app_open(&app, &neighbor, BLUE);
	follow(&window);
	expect_tiles(RED, BLUE);
}

POOP_TEST(mouse_move, normal, super_and_the_left_button_do_it) {
	log_in();
	grip(160, 130);
	assert_null(app.pointed);
	move(30, -20);
	expect_at(GREEN, 180, 100, 100, 60);
	assert_int_equal(color_at(150, 170), RED);
	move(-100, 50);
	expect_at(GREEN, 80, 150, 100, 60);
	assert_null(app.pointed);
	release();
	assert_ptr_equal(app.pointed, dialog.surface);
	assert_int_equal(app.x, 10);
	assert_int_equal(app.y, 10);
	move(20, 20);
	expect_at(GREEN, 80, 150, 100, 60);
	assert_int_equal(app.x, 30);
	assert_string_equal(app.clicks, "");
	expect_size(&dialog, 100, 60);
	log_out();
}

POOP_TEST(mouse_move, edge, the_window_comes_to_the_front) {
	log_in();
	struct poop_app_window other;
	poop_app_open_dialog(&app, &window, &other, BLUE, 40, 40);
	expect_at(BLUE, 180, 130, 40, 40);
	assert_ptr_equal(app.focused, other.surface);
	grip(160, 130);
	assert_ptr_equal(app.focused, dialog.surface);
	expect_at(GREEN, 150, 120, 100, 60);
	assert_int_equal(color_at(200, 150), GREEN);
	move(10, 10);
	expect_at(GREEN, 160, 130, 100, 60);
	release();
	log_out();
}

POOP_TEST(mouse_move, edge, it_goes_to_the_next_monitor_with_the_mouse) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	grip(160, 130);
	move(239, 0); // the last pixel
	assert_int_equal(color_at(WIDTH - 105, 150), RED);
	assert_int_equal(color_at(WIDTH - 102, 120), GREEN);
	assert_int_equal(color_at(WIDTH - 3, 179), GREEN);
	expect_border(WIDTH - 1, 150);
	assert_int_not_equal(poop_stage_color(&stage, second, 2, 150), GREEN);
	move(1, 0);
	assert_int_equal(color_at(WIDTH - 50, 150), RED);
	assert_int_equal(poop_stage_color(&stage, second, 2, 120), GREEN);
	assert_int_equal(poop_stage_color(&stage, second, 101, 179), GREEN);
	assert_int_not_equal(poop_stage_color(&stage, second, 102, 150), GREEN);
	assert_ptr_equal(app.focused, dialog.surface);
	release();
	log_out();
}

POOP_TEST(mouse_move, edge, its_menu_closes) {
	log_in();
	struct poop_app_window menu;
	point_at(200, 150);
	press();
	release();
	poop_app_open_menu(&dialog, &menu, 10, 10, 20, 20, true);
	assert_false(menu.is_asked_to_close);
	grip(240, 170);
	assert_true(menu.is_asked_to_close);
	poop_app_close(&menu);
	move(10, 10);
	expect_at(GREEN, 160, 130, 100, 60);
	release();
	assert_string_equal(app.clicks, "+272 -272 ");
	log_out();
}

// Only the one that took hold of it counts.
POOP_TEST(mouse_move, edge, other_buttons_do_nothing_meanwhile) {
	log_in();
	grip(160, 130);
	poop_press_right_button(0);
	move(10, 0);
	poop_release_right_button(0);
	move(10, 0);
	expect_at(GREEN, 170, 120, 100, 60);
	release();
	move(10, 0);
	expect_at(GREEN, 170, 120, 100, 60);
	assert_string_equal(app.clicks, "");
	poop_press_right_button(0);
	poop_release_right_button(0);
	poop_app_sync(&app);
	assert_string_equal(app.clicks, "+273 -273 ");
	log_out();
}

// So that the user can look behind it, but still sees what waits for them.
POOP_TEST(mouse_move, edge, one_behind_a_dialog_leaves_that_the_focus) {
	log_in();
	struct poop_app_window question;
	poop_app_open_dialog(&app, &dialog, &question, BLUE, 40, 40);
	poop_app_block_owner(&question);
	expect_at(BLUE, 180, 130, 40, 40);
	grip(160, 130);
	move(-100, 0);
	expect_at(GREEN, 50, 120, 100, 60);
	expect_at(BLUE, 180, 130, 40, 40);
	assert_ptr_equal(app.focused, question.surface);
	release();
	log_out();
}

POOP_TEST(mouse_move, failure, the_window_may_close_meanwhile) {
	log_in();
	grip(160, 130);
	poop_app_close(&dialog);
	poop_stage_draw(&stage);
	move(10, 10);
	assert_ptr_equal(app.pointed, window.surface);
	release();
	assert_string_equal(app.clicks, "");
	press();
	release();
	assert_string_equal(app.clicks, "+272 -272 ");
	log_out();
}

POOP_TEST(mouse_move, failure, an_unplugged_mouse_lets_go) {
	log_in();
	grip(160, 130);
	move(10, 10);
	poop_unplug_mouse(0);
	poop_plug_mouse(stage.backend, 1);
	poop_move_mouse(1, 40, 40);
	poop_end_frame(1);
	poop_app_sync(&app);
	expect_at(GREEN, 160, 130, 100, 60);
	assert_ptr_equal(app.pointed, dialog.surface);
	log_out();
}

POOP_TEST(mouse_move, failure, the_app_may_crash_meanwhile) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct poop_app_window lost;
	poop_app_open_fixed(&other, &lost, BLUE, 40, 40);
	expect_at(BLUE, 180, 130, 40, 40);
	grip(200, 150);
	move(10, 10);
	expect_at(BLUE, 190, 140, 40, 40);
	poop_app_crash(&other);
	poop_app_stop(&other);
	poop_stage_draw(&stage);
	move(10, 10);
	assert_ptr_equal(app.pointed, dialog.surface);
	release();
	expect_at(GREEN, 150, 120, 100, 60);
	log_out();
}

POOP_TEST(mouse_resize, normal, the_closest_corner_follows) {
	log_in();
	grip_side(245, 175);
	assert_true(dialog.is_resizing);
	move(20, 10);
	expect_size(&dialog, 120, 70);
	follow(&dialog);
	expect_at(GREEN, 150, 120, 120, 70);
	release_side();
	assert_false(dialog.is_resizing);
	move(20, 10);
	expect_size(&dialog, 120, 70);
	assert_string_equal(app.clicks, "");
	log_out();
}

POOP_TEST(mouse_resize, normal, or_only_the_closest_side) {
	log_in();
	grip_side(200, 125);
	move(50, -20);
	expect_size(&dialog, 100, 80);
	follow(&dialog);
	expect_at(GREEN, 150, 100, 100, 80);
	release_side();
	log_out();
}

// Otherwise, it would shake: the app always draws a moment later.
POOP_TEST(mouse_resize, edge, what_is_drawn_stays_at_the_other_side) {
	log_in();
	grip_side(155, 150);
	move(-30, 0);
	expect_size(&dialog, 130, 60);
	expect_border(119, 150);
	assert_int_equal(color_at(149, 150), RED);
	assert_int_equal(color_at(150, 150), GREEN);
	assert_int_equal(color_at(249, 150), GREEN);
	expect_border(250, 150);
	follow(&dialog);
	expect_at(GREEN, 120, 120, 130, 60);
	move(80, 0);
	expect_size(&dialog, 50, 60);
	expect_border(199, 150);
	assert_int_equal(color_at(200, 150), GREEN);
	assert_int_equal(color_at(249, 150), GREEN);
	expect_border(250, 150);
	release_side();
	log_out();
}

// Its shadow is not a part of it, so nobody sees that meanwhile.
POOP_TEST(mouse_resize, edge, a_shadow_stays_hidden) {
	log_in();
	poop_app_draw_with_shadow(&dialog, 100, 60, 10);
	grip_side(155, 125);
	move(-30, -20);
	expect_size(&dialog, 130, 80);
	assert_int_equal(color_at(145, 150), RED);
	assert_int_equal(color_at(200, 115), RED);
	assert_int_equal(color_at(150, 120), GREEN);
	assert_int_equal(color_at(249, 179), GREEN);
	expect_border(250, 180);
	poop_app_draw_with_shadow(&dialog, 130, 80, 10);
	expect_at(GREEN, 120, 100, 130, 80);
	release_side();
	log_out();
}

// Such as a terminal that only shows whole letters.
POOP_TEST(mouse_resize, edge, the_app_has_the_last_word) {
	log_in();
	grip_side(155, 150);
	move(-30, 0);
	release_side();
	poop_app_draw(&dialog, 110, 60);
	expect_at(GREEN, 140, 120, 110, 60);
	expect_size(&dialog, 110, 60);
	poop_app_draw(&dialog, 90, 60); // later, for a reason of its own
	expect_at(GREEN, 140, 120, 90, 60);
	log_out();
}

POOP_TEST(mouse_resize, edge, not_beyond_what_the_app_can_do) {
	log_in();
	poop_app_set_limits(&dialog, 80, 50, 120, 70);
	follow(&dialog);
	grip_side(245, 175);
	move(-90, -50);
	expect_size(&dialog, 80, 50);
	move(300, 100);
	expect_size(&dialog, 120, 70);
	follow(&dialog);
	expect_at(GREEN, 150, 120, 120, 70);
	release_side();
	log_out();
}

POOP_TEST(mouse_resize, failure, one_of_a_fixed_size_keeps_it) {
	log_in();
	struct poop_app_window fixed;
	poop_app_open_fixed(&app, &fixed, BLUE, 100, 60);
	expect_at(BLUE, 150, 120, 100, 60);
	grip_side(155, 125);
	move(-20, -20);
	move(100, 100);
	expect_size(&fixed, 100, 60);
	expect_at(BLUE, 150, 120, 100, 60);
	release_side();
	assert_string_equal(app.clicks, "");
	log_out();
}

POOP_TEST(mouse_resize, failure, a_window_that_hides_lets_go) {
	log_in();
	grip_side(245, 175);
	assert_true(dialog.is_resizing);
	poop_app_hide(&dialog);
	poop_stage_draw(&stage);
	move(-10, -10);
	assert_ptr_equal(app.pointed, window.surface);
	release_side();
	assert_string_equal(app.clicks, "");
	log_out();
}

// The upper half is for the first window then. Before that, nothing moves.
POOP_TEST(tile_move, normal, an_area_shows_where_it_goes) {
	log_in_with_two();
	grip(100, 150);
	assert_null(app.pointed);
	assert_int_equal(color_at(100, 50), RED);
	move(200, -140); // near the upper side of the other one
	uint32_t before = color_at(100, 50);
	assert_int_not_equal(before, RED);
	assert_int_not_equal(before, 0);
	uint32_t other = color_at(300, 50);
	assert_int_not_equal(other, BLUE);
	assert_int_not_equal(other, before); // both can be seen through it
	assert_int_equal(color_at(100, 250), RED);
	assert_int_equal(color_at(300, 250), BLUE);
	assert_int_not_equal(color_at(300, 1), other); // it has a border
	release();
	follow(&window);
	follow(&neighbor);
	assert_int_equal(color_at(2, 2), RED);
	assert_int_equal(color_at(WIDTH - 3, 147), RED);
	assert_int_equal(color_at(2, 152), BLUE);
	assert_int_equal(color_at(WIDTH - 3, HEIGHT - 3), BLUE);
	expect_border(200, 148);
	expect_border(200, 151);
	assert_ptr_equal(app.focused, window.surface);
	assert_string_equal(app.clicks, "");
	log_out();
}

POOP_TEST(tile_move, normal, in_the_middle_they_trade_places) {
	log_in_with_two();
	grip(100, 150);
	move(200, 0);
	assert_int_not_equal(color_at(300, 50), BLUE);
	assert_int_equal(color_at(100, 50), RED);
	release();
	expect_tiles(BLUE, RED);
	assert_ptr_equal(app.focused, window.surface);
	log_out();
}

POOP_TEST(tile_move, edge, a_click_alone_changes_nothing) {
	log_in_with_two();
	assert_ptr_equal(app.focused, neighbor.surface);
	grip(100, 150);
	assert_ptr_equal(app.focused, window.surface);
	assert_null(app.pointed);
	release();
	expect_tiles(RED, BLUE);
	assert_string_equal(app.clicks, "");
	assert_ptr_equal(app.pointed, window.surface);
	log_out();
}

POOP_TEST(tile_move, edge, back_at_its_place_the_area_is_gone) {
	log_in_with_two();
	grip(100, 150);
	move(200, 0);
	assert_int_not_equal(color_at(300, 50), BLUE);
	move(-190, 0);
	expect_tiles(RED, BLUE);
	release();
	expect_tiles(RED, BLUE);
	log_out();
}

POOP_TEST(tile_move, edge, it_goes_to_the_next_monitor) {
	log_in_with_two();
	struct wlr_output *next = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	grip(100, 150);
	move(WIDTH, 0);
	assert_int_not_equal(poop_stage_color(&stage, next, 200, 150), 0);
	assert_int_not_equal(poop_stage_color(&stage, next, 200, 150), RED);
	assert_int_equal(color_at(100, 50), RED);
	release();
	follow(&window);
	follow(&neighbor);
	assert_int_equal(poop_stage_color(&stage, next, 2, 2), RED);
	assert_int_equal(
		poop_stage_color(&stage, next, WIDTH - 3, HEIGHT - 3), RED);
	expect_column(BLUE, 0, WIDTH);
	log_out();
}

POOP_TEST(tile_move, failure, the_other_one_may_close_meanwhile) {
	log_in_with_two();
	grip(100, 150);
	move(200, 0);
	assert_int_not_equal(color_at(300, 50), BLUE);
	poop_app_close(&neighbor);
	follow(&window);
	expect_column(RED, 0, WIDTH);
	release();
	expect_column(RED, 0, WIDTH);
	log_out();
}

POOP_TEST(tile_move, failure, it_may_close_itself_meanwhile) {
	log_in_with_two();
	grip(100, 150);
	move(200, 0);
	assert_int_not_equal(color_at(300, 50), BLUE);
	poop_app_close(&window);
	follow(&neighbor);
	expect_column(BLUE, 0, WIDTH);
	move(10, 0);
	assert_ptr_equal(app.pointed, neighbor.surface);
	release();
	log_out();
}

POOP_TEST(tile_resize, normal, the_border_between_two_follows) {
	log_in_with_two();
	grip_side(190, 20);
	assert_true(window.is_resizing);
	assert_null(app.pointed);
	move(-50, 30);
	expect_size(&window, 146, 296);
	expect_size(&neighbor, 246, 296);
	follow(&window);
	follow(&neighbor);
	expect_column(RED, 0, 150);
	expect_column(BLUE, 150, 250);
	release_side();
	assert_false(window.is_resizing);
	assert_string_equal(app.clicks, "");
	log_out();
}

// The app has not drawn the new size yet.
POOP_TEST(tile_resize, edge, what_is_drawn_stays_at_the_other_side) {
	log_in_with_two();
	grip_side(210, 150);
	move(-50, 0);
	expect_size(&neighbor, 246, 296);
	assert_int_not_equal(color_at(195, 150), BLUE);
	assert_int_not_equal(color_at(195, 150), RED);
	assert_int_equal(color_at(202, 150), BLUE);
	assert_int_equal(color_at(WIDTH - 3, 150), BLUE);
	follow(&neighbor);
	assert_int_equal(color_at(152, 150), BLUE);
	release_side();
	log_out();
}

POOP_TEST(tile_resize, failure, one_alone_gets_the_click_instead) {
	log_in_with_two();
	grip_side(190, 150);
	assert_null(app.pointed);
	release_side();
	assert_string_equal(app.clicks, "");
	poop_app_close(&neighbor);
	follow(&window);
	grip_side(190, 150);
	assert_ptr_equal(app.pointed, window.surface);
	release_side();
	assert_string_equal(app.clicks, "+273 -273 ");
	log_out();
}

POOP_TEST(app_drag, normal, a_title_bar_moves_the_window) {
	log_in();
	point_at(200, 125);
	press();
	assert_ptr_equal(app.pointed, dialog.surface);
	poop_app_move(&dialog, app.serial);
	assert_null(app.pointed);
	move(30, 20);
	expect_at(GREEN, 180, 140, 100, 60);
	release();
	assert_ptr_equal(app.pointed, dialog.surface);
	move(30, 20);
	expect_at(GREEN, 180, 140, 100, 60);
	press();
	release();
	assert_string_equal(app.clicks, "+272 +272 -272 ");
	log_out();
}

POOP_TEST(app_drag, normal, an_edge_resizes_the_window) {
	log_in();
	point_at(151, 150);
	press();
	poop_app_resize(&dialog, app.serial, XDG_TOPLEVEL_RESIZE_EDGE_LEFT);
	assert_true(dialog.is_resizing);
	move(-20, 30);
	expect_size(&dialog, 120, 60);
	follow(&dialog);
	expect_at(GREEN, 130, 120, 120, 60);
	release();
	assert_false(dialog.is_resizing);
	log_out();
}

POOP_TEST(app_drag, edge, a_tile_goes_elsewhere) {
	log_in_with_two();
	point_at(20, 20);
	press();
	poop_app_move(&window, app.serial);
	assert_null(app.pointed);
	move(310, 130);
	release();
	expect_tiles(BLUE, RED);
	log_out();
}

// It has one at the left only. The app may not know that.
POOP_TEST(app_drag, edge, only_the_border_of_a_tile) {
	log_in_with_two();
	point_at(210, 20);
	press();
	poop_app_resize(&neighbor, app.serial, XDG_TOPLEVEL_RESIZE_EDGE_RIGHT);
	assert_ptr_equal(app.pointed, neighbor.surface);
	assert_false(neighbor.is_resizing);
	poop_app_resize(&neighbor, app.serial, XDG_TOPLEVEL_RESIZE_EDGE_LEFT);
	assert_null(app.pointed);
	assert_true(neighbor.is_resizing);
	move(-50, 0);
	expect_size(&neighbor, 246, 296);
	expect_size(&window, 146, 296);
	release();
	assert_false(neighbor.is_resizing);
	log_out();
}

POOP_TEST(app_drag, edge, no_side_is_no_reason) {
	log_in();
	point_at(151, 150);
	press();
	uint32_t serial = app.serial;
	poop_app_resize(&dialog, serial, XDG_TOPLEVEL_RESIZE_EDGE_NONE);
	assert_false(dialog.is_resizing);
	assert_ptr_equal(app.pointed, dialog.surface);
	poop_app_resize(&dialog, serial, XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT);
	assert_true(dialog.is_resizing);
	release();
	log_out();
}

POOP_TEST(app_drag, failure, only_while_the_button_is_held) {
	log_in();
	point_at(200, 125);
	press();
	uint32_t serial = app.serial;
	release();
	poop_app_move(&dialog, serial);
	poop_app_move(&dialog, app.serial);
	move(30, 20);
	expect_at(GREEN, 150, 120, 100, 60);
	assert_ptr_equal(app.pointed, dialog.surface);
	press();
	poop_app_move(&dialog, serial); // from another time
	assert_ptr_equal(app.pointed, dialog.surface);
	poop_app_move(&dialog, app.serial);
	assert_null(app.pointed);
	release();
	log_out();
}

// It could follow the user around.
POOP_TEST(app_drag, failure, only_for_the_app_that_was_clicked) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct poop_app_window stranger;
	poop_app_open_fixed(&other, &stranger, BLUE, 40, 40);
	point_at(155, 125);
	press();
	assert_ptr_equal(app.pointed, dialog.surface);
	poop_app_move(&stranger, app.serial);
	move(20, 20);
	assert_ptr_equal(app.pointed, dialog.surface);
	poop_app_move(&dialog, app.serial);
	assert_null(app.pointed);
	move(20, 20);
	expect_at(GREEN, 170, 140, 100, 60);
	release();
	poop_app_stop(&other);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(mouse_move, normal, super_and_the_left_button_do_it),
		POOP_CASE(mouse_move, edge, the_window_comes_to_the_front),
		POOP_CASE(mouse_move, edge, it_goes_to_the_next_monitor_with_the_mouse),
		POOP_CASE(mouse_move, edge, its_menu_closes),
		POOP_CASE(mouse_move, edge, other_buttons_do_nothing_meanwhile),
		POOP_CASE(mouse_move, edge, one_behind_a_dialog_leaves_that_the_focus),
		POOP_CASE(mouse_move, failure, the_window_may_close_meanwhile),
		POOP_CASE(mouse_move, failure, an_unplugged_mouse_lets_go),
		POOP_CASE(mouse_move, failure, the_app_may_crash_meanwhile),
		POOP_CASE(mouse_resize, normal, the_closest_corner_follows),
		POOP_CASE(mouse_resize, normal, or_only_the_closest_side),
		POOP_CASE(mouse_resize, edge, what_is_drawn_stays_at_the_other_side),
		POOP_CASE(mouse_resize, edge, a_shadow_stays_hidden),
		POOP_CASE(mouse_resize, edge, the_app_has_the_last_word),
		POOP_CASE(mouse_resize, edge, not_beyond_what_the_app_can_do),
		POOP_CASE(mouse_resize, failure, one_of_a_fixed_size_keeps_it),
		POOP_CASE(mouse_resize, failure, a_window_that_hides_lets_go),
		POOP_CASE(tile_move, normal, an_area_shows_where_it_goes),
		POOP_CASE(tile_move, normal, in_the_middle_they_trade_places),
		POOP_CASE(tile_move, edge, a_click_alone_changes_nothing),
		POOP_CASE(tile_move, edge, back_at_its_place_the_area_is_gone),
		POOP_CASE(tile_move, edge, it_goes_to_the_next_monitor),
		POOP_CASE(tile_move, failure, the_other_one_may_close_meanwhile),
		POOP_CASE(tile_move, failure, it_may_close_itself_meanwhile),
		POOP_CASE(tile_resize, normal, the_border_between_two_follows),
		POOP_CASE(tile_resize, edge, what_is_drawn_stays_at_the_other_side),
		POOP_CASE(tile_resize, failure, one_alone_gets_the_click_instead),
		POOP_CASE(app_drag, normal, a_title_bar_moves_the_window),
		POOP_CASE(app_drag, normal, an_edge_resizes_the_window),
		POOP_CASE(app_drag, edge, a_tile_goes_elsewhere),
		POOP_CASE(app_drag, edge, only_the_border_of_a_tile),
		POOP_CASE(app_drag, edge, no_side_is_no_reason),
		POOP_CASE(app_drag, failure, only_while_the_button_is_held),
		POOP_CASE(app_drag, failure, only_for_the_app_that_was_clicked),
	};
	return POOP_RUN(cases);
}
