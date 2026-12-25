// Opens windows that float above the others, and looks at what the user would
// see.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-util.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xdg-dialog-v1-client-protocol.h>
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
static struct poop_app_window window; // fills the monitor
static int calls_until_failure; // of calloc, or 0 for never

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, RED);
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

static void click(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_end_frame(0);
	poop_release_button(0);
	poop_end_frame(0);
	poop_app_sync(&app);
}

// Together with Super and this one, or 0. The app does not know of it yet.
static void press_shortcut(uint32_t modifier, uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	if (modifier != 0)
		poop_press(0, modifier);
	poop_tap(0, key);
	if (modifier != 0)
		poop_release(0, modifier);
	poop_release(0, KEY_LEFTMETA);
}

static void use_shortcut(uint32_t modifier, uint32_t key) {
	press_shortcut(modifier, key);
	poop_app_sync(&app);
}

static int count_nodes(const struct wlr_scene_tree *tree) {
	int count = 0;
	struct wlr_scene_node *node = NULL;
	wl_list_for_each(node, &tree->children, link) {
		count++;
		if (node->type == WLR_SCENE_NODE_TREE)
			count += count_nodes(wlr_scene_tree_from_node(node));
	}
	return count;
}

POOP_TEST(dialog, normal, floats_over_its_window) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	expect_size(&window, WIDTH - 4, HEIGHT - 4);
	assert_int_equal(color_at(10, 10), RED);
	assert_true(dialog.is_active);
	assert_false(window.is_active);
	assert_true(dialog.is_tiled); // so it draws no shadow
	assert_int_equal(dialog.bounds_width, WIDTH - 4);
	assert_int_equal(dialog.bounds_height, HEIGHT - 4);
	poop_app_close(&dialog);
	assert_int_equal(color_at(200, 150), RED);
	assert_true(window.is_active);
	log_out();
}

POOP_TEST(dialog, normal, belongs_to_a_place_not_to_the_monitor) {
	log_in();
	struct poop_app_window right;
	poop_app_open(&app, &right, BLUE);
	poop_app_draw(&window, window.width, window.height);
	click(10, 10); // so the focus is elsewhere
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &right, &dialog, GREEN, 100, 60);
	expect_at(GREEN, 250, 120, 100, 60);
	assert_int_equal(dialog.bounds_width, WIDTH - 4); // it may cover both
	log_out();
}

// It would look broken in any other size.
POOP_TEST(dialog, normal, a_window_of_one_size_floats_too) {
	log_in();
	struct poop_app_window fixed;
	poop_app_open_fixed(&app, &fixed, GREEN, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	expect_size(&window, WIDTH - 4, HEIGHT - 4);
	struct poop_app_window wide;
	poop_app_open_fixed(&app, &wide, BLUE, 0, 40);
	expect_at(BLUE, 150, 130, 100, 40);
	log_out();
}

POOP_TEST(dialog, edge, a_window_with_limits_is_a_tile) {
	log_in();
	struct poop_app_window fixed;
	poop_app_open_fixed(&app, &fixed, GREEN, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	poop_app_close(&fixed);
	struct poop_app_window next;
	poop_app_open_fixed(&app, &next, GREEN, 0, 0);
	expect_size(&next, WIDTH / 2 - 4, HEIGHT - 4);
	log_out();
}

// The user is elsewhere, but the dialog is not.
POOP_TEST(dialog, edge, opens_on_the_monitor_of_its_window) {
	log_in();
	(void)poop_stage_add_monitor(&stage, 200, 100);
	click(WIDTH + 50, 50);
	assert_null(app.focused);
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	assert_int_equal(dialog.bounds_width, WIDTH - 4);
	assert_int_equal(dialog.bounds_height, HEIGHT - 4);
	expect_at(GREEN, 150, 120, 100, 60);
	log_out();
}

// The window that asks must not hide the question.
POOP_TEST(dialog, edge, stays_above_its_window) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 200, 160);
	struct poop_app_window question;
	poop_app_open_dialog(&app, &dialog, &question, BLUE, 100, 60);
	expect_at(BLUE, 150, 120, 100, 60);
	click(110, 80);
	assert_ptr_equal(app.focused, dialog.surface);
	expect_at(BLUE, 150, 120, 100, 60);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	expect_at(BLUE, 150, 120, 100, 60);
	assert_int_equal(color_at(110, 80), GREEN);
	log_out();
}

POOP_TEST(dialog, edge, a_click_brings_it_to_the_front) {
	log_in();
	struct poop_app_window first;
	struct poop_app_window second;
	poop_app_open_dialog(&app, &window, &first, GREEN, 200, 60);
	poop_app_open_dialog(&app, &window, &second, BLUE, 100, 160);
	assert_int_equal(color_at(200, 150), BLUE);
	click(110, 150);
	assert_ptr_equal(app.focused, first.surface);
	expect_at(GREEN, 100, 120, 200, 60);
	click(200, 80);
	assert_ptr_equal(app.focused, second.surface);
	expect_at(BLUE, 150, 70, 100, 160);
	log_out();
}

POOP_TEST(dialog, edge, fits_on_the_monitor) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 1000, 60);
	expect_size(&dialog, WIDTH - 4, 60);
	expect_border(0, 150);
	expect_border(WIDTH - 1, 150);
	assert_int_equal(color_at(2, 150), GREEN);
	assert_int_equal(color_at(WIDTH - 3, 150), GREEN);
	assert_int_equal(color_at(200, 100), RED);
	log_out();
}

POOP_TEST(dialog, edge, a_shadow_is_not_part_of_it) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	poop_app_draw_with_shadow(&dialog, 100, 60, 20);
	expect_at(GREEN, 150, 120, 100, 60);
	log_out();
}

POOP_TEST(dialog, edge, outlives_its_window) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	poop_app_close(&window);
	expect_at(GREEN, 150, 120, 100, 60);
	assert_ptr_equal(app.focused, dialog.surface);
	assert_int_equal(color_at(10, 10), 0);
	log_out();
}

// Then nobody knows where it belongs.
POOP_TEST(dialog, failure, of_a_hidden_window_is_a_tile) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	poop_app_close(&dialog);
	poop_app_hide(&window);
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	expect_size(&dialog, WIDTH - 4, HEIGHT - 4);
	log_out();
}

POOP_TEST(dialog, failure, waits_for_a_monitor) {
	log_in();
	wlr_output_destroy(monitor);
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	assert_int_equal(dialog.bounds_width, 0); // nobody knows
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_app_sync(&app);
	expect_at(GREEN, 150, 120, 100, 60);
	assert_ptr_equal(app.focused, dialog.surface);
	log_out();
}

POOP_TEST(dialog, failure, opening_one_without_memory_leaves_no_trace) {
	log_in();
	poop_app_close(&window); // it would lack the memory, too
	int nodes = count_nodes(&stage.scene->tree);
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		struct poop_app unlucky;
		struct poop_app_window fixed;
		poop_app_start(&unlucky, stage.display);
		calls_until_failure = ++calls;
		poop_app_open_fixed(&unlucky, &fixed, GREEN, 100, 60);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		assert_true(unlucky.is_broken || fixed.is_active);
		if (has_worked)
			expect_at(GREEN, 150, 120, 100, 60);
		poop_app_stop(&unlucky);
		poop_app_sync(&app); // the compositor notices that it is gone
		assert_int_equal(count_nodes(&stage.scene->tree), nodes);
	}
	assert_int_in_range(calls, 10, 999);
	log_out();
}

// Another app than the one that has opened the window, such as the file chooser
// of a sandboxed app.
static struct poop_app helper;

static void check_foreign_dialog(int shared, int used) {
	log_in();
	poop_app_start(&helper, stage.display);
	poop_app_share(&window, shared);
	struct poop_app_window dialog;
	poop_app_open_foreign_dialog(
		&helper, app.extras.foreign.handle, used, &dialog, GREEN, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	poop_app_sync(&app);
	expect_size(&window, WIDTH - 4, HEIGHT - 4);
	assert_ptr_equal(helper.focused, dialog.surface);
	assert_false(helper.extras.foreign.is_gone);
	poop_app_stop(&helper);
	log_out();
}

POOP_TEST(foreign_dialog, normal, floats_over_the_window_of_another_app) {
	check_foreign_dialog(2, 2);
}

POOP_TEST(foreign_dialog, edge, both_versions_understand_each_other) {
	check_foreign_dialog(1, 1);
	check_foreign_dialog(1, 2);
	check_foreign_dialog(2, 1);
}

POOP_TEST(foreign_dialog, edge, outlives_the_other_app) {
	log_in();
	poop_app_start(&helper, stage.display);
	struct poop_app_window other;
	poop_app_open_dialog(&helper, NULL, &other, BLUE, 100, 100);
	poop_app_share(&other, 2);
	struct poop_app_window dialog;
	poop_app_open_foreign_dialog(
		&app, helper.extras.foreign.handle, 2, &dialog, GREEN, 100, 60);
	expect_at(GREEN, 250, 120, 100, 60);
	poop_app_crash(&helper);
	poop_app_stop(&helper);
	poop_app_sync(&app);
	assert_true(app.extras.foreign.is_gone);
	expect_at(GREEN, 250, 120, 100, 60);
	assert_ptr_equal(app.focused, dialog.surface);
	log_out();
}

// It might be made up, or too old.
POOP_TEST(foreign_dialog, failure, a_wrong_handle_gives_a_tile) {
	log_in();
	poop_app_start(&helper, stage.display);
	struct poop_app_window dialog;
	poop_app_open_foreign_dialog(&helper, "poop", 2, &dialog, GREEN, 100, 60);
	assert_true(helper.extras.foreign.is_gone);
	expect_size(&dialog, WIDTH / 2 - 4, HEIGHT - 4);
	assert_false(helper.is_broken);
	poop_app_stop(&helper);
	log_out();
}

// Opens a dialog that blocks the window, and then gives the focus to that
// window.
static void open_question(struct poop_app_window *question) {
	poop_app_open_dialog(&app, &window, question, GREEN, 100, 60);
	poop_app_block_owner(question);
	use_shortcut(0, KEY_SPACE);
	assert_ptr_equal(app.focused, window.surface);
}

POOP_TEST(modal_dialog, normal, a_click_on_its_window_goes_to_it) {
	log_in();
	struct poop_app_window question;
	open_question(&question);
	struct poop_app_window other;
	poop_app_open_dialog(&app, &window, &other, BLUE, 60, 100);
	assert_int_equal(color_at(200, 150), BLUE);
	click(10, 10);
	assert_ptr_equal(app.focused, question.surface);
	expect_at(GREEN, 150, 120, 100, 60);
	assert_string_equal(app.clicks, "+272 -272 "); // the app gets it, too
	poop_app_close(&question);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	log_out();
}

// Such as a question about the file that a dialog has asked for.
POOP_TEST(modal_dialog, edge, may_be_blocked_itself) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 200, 160);
	poop_app_block_owner(&dialog);
	struct poop_app_window question;
	poop_app_open_dialog(&app, &dialog, &question, BLUE, 100, 60);
	poop_app_block_owner(&question);
	use_shortcut(0, KEY_SPACE);
	click(10, 10);
	assert_ptr_equal(app.focused, question.surface);
	use_shortcut(0, KEY_SPACE);
	click(110, 80); // on the first dialog
	assert_ptr_equal(app.focused, question.surface);
	log_out();
}

POOP_TEST(modal_dialog, edge, the_newest_one_comes_first) {
	log_in();
	struct poop_app_window older;
	open_question(&older);
	struct poop_app_window newer;
	poop_app_open_dialog(&app, &window, &newer, BLUE, 60, 100);
	poop_app_block_owner(&newer);
	click(155, 150); // on the older one, which nothing blocks
	assert_ptr_equal(app.focused, older.surface);
	click(10, 10);
	assert_ptr_equal(app.focused, newer.surface);
	poop_app_close(&newer);
	use_shortcut(0, KEY_SPACE);
	click(10, 10);
	assert_ptr_equal(app.focused, older.surface);
	log_out();
}

POOP_TEST(modal_dialog, edge, blocks_only_while_the_app_says_so) {
	log_in();
	struct poop_app_window question;
	open_question(&question);
	click(10, 10);
	assert_ptr_equal(app.focused, question.surface);
	poop_app_unblock_owner(&question);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	poop_app_block_owner(&question);
	click(10, 10);
	assert_ptr_equal(app.focused, question.surface);
	log_out();
}

// The user could not answer it.
POOP_TEST(modal_dialog, edge, blocks_nothing_before_it_is_visible) {
	log_in();
	struct poop_app_window question;
	poop_app_prepare(&app, &question);
	xdg_toplevel_set_parent(question.toplevel, window.toplevel);
	poop_app_block_owner(&question);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	poop_app_draw(&question, 100, 60);
	use_shortcut(0, KEY_SPACE);
	click(10, 10);
	assert_ptr_equal(app.focused, question.surface);
	log_out();
}

// Such as the file chooser of a sandboxed app.
POOP_TEST(modal_dialog, edge, blocks_the_window_of_another_app) {
	log_in();
	poop_app_start(&helper, stage.display);
	poop_app_share(&window, 2);
	struct poop_app_window chooser;
	poop_app_open_foreign_dialog(
		&helper, app.extras.foreign.handle, 2, &chooser, GREEN, 100, 60);
	poop_app_block_owner(&chooser);
	use_shortcut(0, KEY_SPACE);
	assert_ptr_equal(app.focused, window.surface);
	click(10, 10);
	assert_null(app.focused);
	poop_app_sync(&helper);
	assert_ptr_equal(helper.focused, chooser.surface);
	poop_app_crash(&helper);
	poop_app_stop(&helper);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	log_out();
}

POOP_TEST(modal_dialog, failure, an_app_that_describes_it_twice_has_to_go) {
	log_in();
	poop_app_start(&helper, stage.display);
	struct poop_app_window question;
	poop_app_open_dialog(&helper, NULL, &question, GREEN, 100, 60);
	poop_app_block_owner(&question);
	assert_false(helper.is_broken);
	struct xdg_dialog_v1 *first = question.dialog;
	question.dialog = NULL;
	poop_app_block_owner(&question);
	assert_true(helper.is_broken);
	xdg_dialog_v1_destroy(first);
	poop_app_stop(&helper);
	click(10, 10);
	assert_ptr_equal(app.focused, window.surface);
	log_out();
}

POOP_TEST(floating_size, normal, the_app_can_change_it) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	poop_app_draw(&dialog, 140, 80);
	expect_at(GREEN, 150, 120, 140, 80);
	poop_app_draw(&dialog, 140, 90);
	expect_at(GREEN, 150, 120, 140, 90);
	poop_app_draw(&dialog, 130, 90);
	expect_at(GREEN, 150, 120, 130, 90);
	click(10, 10); // which tells it the size once more
	expect_size(&dialog, 130, 90);
	log_out();
}

POOP_TEST(floating_size, normal, keys_move_and_resize_it) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	use_shortcut(KEY_LEFTSHIFT, KEY_H);
	use_shortcut(KEY_LEFTSHIFT, KEY_K);
	expect_at(GREEN, 100, 70, 100, 60);
	use_shortcut(KEY_LEFTCTRL, KEY_L);
	use_shortcut(KEY_LEFTCTRL, KEY_J);
	expect_size(&dialog, 150, 110);
	poop_app_draw(&dialog, 150, 110);
	expect_at(GREEN, 100, 70, 150, 110);
	expect_size(&window, WIDTH - 4, HEIGHT - 4);
	log_out();
}

// The app was not done with the old size yet.
POOP_TEST(floating_size, edge, an_old_picture_does_not_undo_it) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	press_shortcut(KEY_LEFTCTRL, KEY_L);
	poop_app_draw(&dialog, 100, 60);
	expect_size(&dialog, 150, 60);
	assert_int_equal(color_at(249, 150), GREEN);
	assert_int_equal(color_at(250, 150), RED); // as in a round corner
	expect_border(300, 150);
	poop_app_draw(&dialog, 150, 60);
	expect_at(GREEN, 150, 120, 150, 60);
	log_out();
}

POOP_TEST(floating_size, edge, the_app_has_the_last_word) {
	log_in();
	struct poop_app_window fixed;
	poop_app_open_fixed(&app, &fixed, GREEN, 100, 60);
	use_shortcut(KEY_LEFTCTRL, KEY_L);
	expect_size(&fixed, 150, 60);
	poop_app_draw(&fixed, 100, 60);
	expect_at(GREEN, 150, 120, 100, 60);
	log_out();
}

// The app can't get smaller, so a part of it can't be seen.
POOP_TEST(floating_size, failure, too_large_for_the_monitor) {
	log_in();
	struct poop_app_window fixed;
	poop_app_open_fixed(&app, &fixed, GREEN, 1000, 60);
	expect_size(&fixed, WIDTH - 4, 60);
	int configures = fixed.configures;
	for (int i = 0; i < 5; i++)
		poop_app_draw(&fixed, 1000, 60);
	assert_int_equal(fixed.configures, configures); // no endless discussion
	assert_int_equal(color_at(WIDTH - 3, 150), GREEN);
	expect_border(WIDTH - 1, 150);
	poop_stage_resize_monitor(monitor, 2000, HEIGHT);
	poop_app_sync(&app);
	poop_app_draw(&fixed, 1000, 60);
	expect_at(GREEN, 500, 120, 1000, 60);
	log_out();
}

POOP_TEST(floating_shortcuts, normal, one_lets_a_window_float) {
	log_in();
	struct poop_app_window next;
	poop_app_open(&app, &next, GREEN);
	use_shortcut(KEY_LEFTSHIFT, KEY_SPACE);
	expect_size(&next, WIDTH / 2 - 4, HEIGHT * 3 / 4 - 4);
	expect_size(&window, WIDTH - 4, HEIGHT - 4);
	poop_app_draw(&next, next.width, next.height);
	poop_app_draw(&window, window.width, window.height);
	assert_ptr_equal(app.focused, next.surface);
	expect_at(GREEN, 102, 39, WIDTH / 2 - 4, HEIGHT * 3 / 4 - 4);
	assert_int_equal(color_at(10, 10), RED);
	use_shortcut(KEY_LEFTSHIFT, KEY_SPACE);
	expect_size(&next, WIDTH / 2 - 4, HEIGHT - 4);
	expect_size(&window, WIDTH / 2 - 4, HEIGHT - 4);
	log_out();
}

POOP_TEST(floating_shortcuts, normal, one_goes_to_the_floating_ones_and_back) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	assert_ptr_equal(app.focused, dialog.surface);
	use_shortcut(0, KEY_SPACE);
	assert_ptr_equal(app.focused, window.surface);
	use_shortcut(0, KEY_SPACE);
	assert_ptr_equal(app.focused, dialog.surface);
	log_out();
}

// A tile must not cover a window that floats, whichever was there first.
POOP_TEST(floating_shortcuts, edge, tiles_go_below) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	struct poop_app_window next;
	poop_app_open(&app, &next, BLUE);
	expect_at(GREEN, 150, 120, 100, 60);
	click(200, 150);
	use_shortcut(KEY_LEFTSHIFT, KEY_SPACE); // now it is one of them
	click(10, 10);
	use_shortcut(KEY_LEFTSHIFT, KEY_SPACE);
	poop_app_draw(&window, window.width, window.height);
	expect_at(RED, 102, 39, WIDTH / 2 - 4, HEIGHT * 3 / 4 - 4);
	log_out();
}

POOP_TEST(floating_shortcuts, failure, nothing_can_float) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	poop_app_close(&window);
	use_shortcut(0, KEY_SPACE); // there is only one
	assert_ptr_equal(app.focused, dialog.surface);
	expect_at(GREEN, 150, 120, 100, 60);
	poop_app_close(&dialog);
	use_shortcut(0, KEY_SPACE);
	use_shortcut(KEY_LEFTSHIFT, KEY_SPACE);
	assert_null(app.focused);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(dialog, normal, floats_over_its_window),
		POOP_CASE(dialog, normal, belongs_to_a_place_not_to_the_monitor),
		POOP_CASE(dialog, normal, a_window_of_one_size_floats_too),
		POOP_CASE(dialog, edge, a_window_with_limits_is_a_tile),
		POOP_CASE(dialog, edge, opens_on_the_monitor_of_its_window),
		POOP_CASE(dialog, edge, stays_above_its_window),
		POOP_CASE(dialog, edge, a_click_brings_it_to_the_front),
		POOP_CASE(dialog, edge, fits_on_the_monitor),
		POOP_CASE(dialog, edge, a_shadow_is_not_part_of_it),
		POOP_CASE(dialog, edge, outlives_its_window),
		POOP_CASE(dialog, failure, of_a_hidden_window_is_a_tile),
		POOP_CASE(dialog, failure, waits_for_a_monitor),
		POOP_CASE(dialog, failure, opening_one_without_memory_leaves_no_trace),
		POOP_CASE(
			foreign_dialog, normal, floats_over_the_window_of_another_app),
		POOP_CASE(foreign_dialog, edge, both_versions_understand_each_other),
		POOP_CASE(foreign_dialog, edge, outlives_the_other_app),
		POOP_CASE(foreign_dialog, failure, a_wrong_handle_gives_a_tile),
		POOP_CASE(modal_dialog, normal, a_click_on_its_window_goes_to_it),
		POOP_CASE(modal_dialog, edge, may_be_blocked_itself),
		POOP_CASE(modal_dialog, edge, the_newest_one_comes_first),
		POOP_CASE(modal_dialog, edge, blocks_only_while_the_app_says_so),
		POOP_CASE(modal_dialog, edge, blocks_nothing_before_it_is_visible),
		POOP_CASE(modal_dialog, edge, blocks_the_window_of_another_app),
		POOP_CASE(
			modal_dialog, failure, an_app_that_describes_it_twice_has_to_go),
		POOP_CASE(floating_size, normal, the_app_can_change_it),
		POOP_CASE(floating_size, normal, keys_move_and_resize_it),
		POOP_CASE(floating_size, edge, an_old_picture_does_not_undo_it),
		POOP_CASE(floating_size, edge, the_app_has_the_last_word),
		POOP_CASE(floating_size, failure, too_large_for_the_monitor),
		POOP_CASE(floating_shortcuts, normal, one_lets_a_window_float),
		POOP_CASE(
			floating_shortcuts, normal, one_goes_to_the_floating_ones_and_back),
		POOP_CASE(floating_shortcuts, edge, tiles_go_below),
		POOP_CASE(floating_shortcuts, failure, nothing_can_float),
	};
	return POOP_RUN(cases);
}
