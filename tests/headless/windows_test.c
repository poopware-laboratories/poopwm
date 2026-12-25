// Opens windows of real apps, and looks at what the user would see.
#include "poopwm/platform/windows.h"

#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/platform/decorations.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	SERVER_SIDE = 2, // in both protocols
};

static struct poop_stage stage;
static struct poop_app app;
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

// A monitor, a keyboard, a mouse and an app without windows.
static struct wlr_output *log_in(void) {
	poop_stage_open(&stage);
	struct wlr_output *monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
	return monitor;
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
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

static void expect_size(
	const struct poop_app_window *window, int width, int height) {
	assert_int_equal(window->width, width);
	assert_int_equal(window->height, height);
}

// Whether the border there is that of the window with the focus.
static bool is_bright(struct wlr_output *monitor, int x, int y) {
	uint32_t color = poop_stage_color(&stage, monitor, x, y);
	uint32_t green = color >> 8U & 0xffU;
	if (green > 0x80)
		return true;
	assert_uint_in_range(green, 0x20, 0x50);
	return false;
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
static double contrast(uint32_t one, uint32_t other) {
	double high = fmax(brightness(one), brightness(other));
	double low = fmin(brightness(one), brightness(other));
	return (high + 0.05) / (low + 0.05);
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

// Together with Super, and with other keys that are held.
static void use_shortcut(uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, key);
	poop_release(0, KEY_LEFTMETA);
	poop_app_sync(&app);
}

POOP_TEST(app_windows, normal, one_fills_the_monitor) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	expect_size(&window, 196, 96);
	assert_true(window.is_tiled);
	assert_true(window.is_active);
	assert_true(is_bright(monitor, 0, 0));
	assert_true(is_bright(monitor, 1, 50));
	assert_true(is_bright(monitor, 198, 98));
	assert_int_equal(poop_stage_color(&stage, monitor, 2, 2), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 197, 97), RED);
	poop_app_close(&window);
	assert_int_equal(poop_stage_color(&stage, monitor, 50, 50), 0);
	log_out();
}

POOP_TEST(app_windows, normal, several_share_it) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	expect_size(&right, 96, 96);
	expect_size(&left, 96, 96);
	assert_int_equal(right.configures, 2); // the size, then the focus
	assert_int_equal(poop_stage_color(&stage, monitor, 50, 50), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), GREEN);
	poop_app_close(&right);
	expect_size(&left, 196, 96);
	assert_true(left.is_active);
	log_out();
}

// Apps take a while until they draw in a new size, and some never do.
POOP_TEST(app_windows, edge, the_wrong_size_harms_nobody) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	poop_app_draw(&left, 196, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 97, 50), RED);
	assert_false(is_bright(monitor, 98, 50));
	assert_int_equal(poop_stage_color(&stage, monitor, 102, 50), GREEN);
	poop_app_draw(&left, 40, 40);
	assert_int_equal(poop_stage_color(&stage, monitor, 41, 41), RED);
	assert_int_not_equal(poop_stage_color(&stage, monitor, 42, 41), RED);
	assert_int_not_equal(poop_stage_color(&stage, monitor, 42, 41), 0);
	assert_false(is_bright(monitor, 1, 50));
	log_out();
}

POOP_TEST(app_windows, edge, shadows_are_cut_off) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	poop_app_draw_with_shadow(&window, 196, 96, 10);
	assert_true(is_bright(monitor, 0, 0));
	assert_int_equal(poop_stage_color(&stage, monitor, 2, 2), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 197, 97), RED);
	assert_true(is_bright(monitor, 199, 99));
	log_out();
}

// Each one takes the left half of the one before, until nothing is left.
POOP_TEST(app_windows, edge, one_without_space_covers_nobody) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window windows[12];
	int count = 0;
	bool has_space = true;
	while (has_space && count < 12) {
		use_shortcut(KEY_B);
		poop_app_open(&app, &windows[count], count == 0 ? RED : GREEN);
		poop_press(0, KEY_LEFTSHIFT);
		use_shortcut(KEY_H);
		poop_release(0, KEY_LEFTSHIFT);
		has_space = windows[count].width > 0;
		count++;
	}
	struct poop_app_window *last = &windows[count - 1];
	assert_int_equal(last->width, 0); // so the app chooses
	for (int i = 0; i < count - 1; i++)
		poop_app_draw(&windows[i], windows[i].width > 0 ? windows[i].width : 1,
			windows[i].height);
	last->color = BLUE;
	poop_app_draw(last, 150, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 75, 50), GREEN);
	assert_ptr_equal(app.focused, last->surface);
	for (int i = count - 2; i > 0; i--)
		poop_app_close(&windows[i]);
	expect_size(last, 96, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 50, 50), BLUE);
	log_out();
}

POOP_TEST(app_windows, edge, one_can_hide_and_come_back) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window other;
	struct poop_app_window window;
	poop_app_open(&app, &other, RED);
	poop_app_open(&app, &window, GREEN);
	poop_app_hide(&window);
	expect_size(&other, 196, 96);
	assert_true(other.is_active);
	poop_app_draw(&other, 196, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), RED);
	// It starts over, so it has to ask for its size first.
	int configures = window.configures;
	poop_app_show(&window);
	assert_int_equal(window.configures, configures + 1);
	expect_size(&window, 96, 96);
	poop_app_draw(&window, 96, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), GREEN);
	assert_true(window.is_active);
	assert_false(other.is_active);
	log_out();
}

POOP_TEST(app_windows, failure, a_crash_leaves_the_others_alone) {
	struct wlr_output *monitor = log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct poop_app_window window;
	struct poop_app_window lost;
	poop_app_open(&app, &window, RED);
	poop_app_open(&other, &lost, GREEN);
	poop_app_crash(&other);
	poop_app_sync(&app);
	expect_size(&window, 196, 96);
	assert_true(window.is_active);
	assert_false(app.is_broken);
	poop_app_draw(&window, 196, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), RED);
	poop_app_stop(&other);
	log_out();
}

// It waits for an answer, though.
POOP_TEST(app_windows, failure, asking_for_the_monitor_changes_nothing) {
	(void)log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	int configures = right.configures;
	poop_app_ask_for_monitor(&right);
	assert_int_equal(right.configures, configures + 2);
	expect_size(&right, 96, 96);
	expect_size(&left, 96, 96);
	log_out();
}

POOP_TEST(app_windows, failure, every_allocation_is_checked) {
	enum poop_error error = POOP_ERR_MEMORY;
	int calls = 0;
	while (error != POOP_OK && calls < 1000) {
		poop_stage_prepare(&stage);
		(void)poop_stage_add_monitor(&stage, 200, 100);
		(void)poop_stage_add_monitor(&stage, 200, 100);
		// Any non-NULL value, to see that it gets cleared.
		stage.windows = (struct poop_windows *)&stage;
		calls_until_failure = ++calls;
		error = poop_windows_create(&stage.windows, stage.display, stage.scene,
			stage.layout, stage.input);
		calls_until_failure = 0;
		if (error == POOP_OK)
			break;
		assert_null(stage.windows);
		assert_int_equal(count_nodes(&stage.scene->tree), 0);
		poop_stage_close(&stage);
	}
	assert_int_equal(error, POOP_OK);
	// The monitors were there first.
	poop_app_start(&app, stage.display);
	struct poop_app_window windows[2];
	poop_windows_click(stage.windows, 100, 50);
	poop_app_open(&app, &windows[0], RED);
	expect_size(&windows[0], 196, 96);
	poop_windows_click(stage.windows, 300, 50);
	poop_app_open(&app, &windows[1], RED);
	expect_size(&windows[1], 196, 96);
	log_out();
	poop_windows_destroy(NULL);
	assert_int_in_range(calls, 5, 999);
}

// The app may have to go, but nothing of it may stay.
POOP_TEST(app_windows, failure, opening_one_without_memory_leaves_no_trace) {
	(void)log_in();
	int nodes = count_nodes(&stage.scene->tree);
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		struct poop_app unlucky;
		struct poop_app_window window;
		poop_app_start(&unlucky, stage.display);
		calls_until_failure = ++calls;
		poop_app_open(&unlucky, &window, GREEN);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		// Waiting for an answer that never comes would be worse than an end.
		assert_true(unlucky.is_broken ||
			(window.is_active && window.decoration_mode == SERVER_SIDE));
		poop_app_stop(&unlucky);
		poop_app_sync(&app); // the compositor notices that it is gone
		assert_int_equal(count_nodes(&stage.scene->tree), nodes);

		struct poop_app_window next;
		poop_app_open(&app, &next, RED);
		expect_size(&next, 196, 96);
		assert_true(next.is_active);
		poop_app_close(&next);
	}
	assert_int_in_range(calls, 10, 999);
	log_out();
}

POOP_TEST(window_focus, normal, only_a_click_changes_it) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, right.surface);
	assert_true(right.is_active);
	assert_false(left.is_active);
	assert_true(is_bright(monitor, 101, 50));
	assert_false(is_bright(monitor, 98, 50));
	poop_move_mouse_home(0);
	poop_move_mouse(0, 50, 50);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, right.surface);
	click(50, 50);
	assert_ptr_equal(app.focused, left.surface);
	assert_true(left.is_active);
	assert_false(right.is_active);
	assert_true(is_bright(monitor, 98, 50));
	assert_false(is_bright(monitor, 101, 50));
	log_out();
}

// Also next to a white or a black window, and without telling colors apart.
POOP_TEST(window_focus, normal, its_border_stands_out) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	uint32_t focused = poop_stage_color(&stage, monitor, 101, 50);
	uint32_t other = poop_stage_color(&stage, monitor, 98, 50);
	assert_true(contrast(focused, other) >= 3);
	assert_true(contrast(focused, 0xffffff) >= 3);
	assert_true(contrast(focused, 0) >= 3);
	log_out();
}

POOP_TEST(window_focus, normal, shortcuts_change_it) {
	(void)log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	use_shortcut(KEY_H);
	assert_ptr_equal(app.focused, left.surface);
	use_shortcut(KEY_L);
	assert_ptr_equal(app.focused, right.surface);
	assert_true(right.is_active);
	log_out();
}

POOP_TEST(window_focus, edge, a_click_on_the_border_is_enough) {
	(void)log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	click(0, 0);
	assert_ptr_equal(app.focused, left.surface);
	assert_string_equal(app.clicks, ""); // no app is there
	log_out();
}

// The next window opens there.
POOP_TEST(window_focus, edge, an_empty_monitor_can_have_it) {
	(void)log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 120, 100);
	struct poop_app_window first;
	struct poop_app_window next;
	poop_app_open(&app, &first, RED);
	expect_size(&first, 196, 96);
	click(250, 50);
	assert_null(app.focused);
	assert_false(first.is_active);
	poop_app_open(&app, &next, GREEN);
	expect_size(&next, 116, 96);
	assert_int_equal(poop_stage_color(&stage, second, 50, 50), GREEN);
	log_out();
}

POOP_TEST(window_focus, failure, there_is_nothing_to_focus) {
	(void)log_in();
	click(50, 50);
	use_shortcut(KEY_H);
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, window.surface);
	use_shortcut(KEY_H);
	use_shortcut(KEY_J);
	assert_ptr_equal(app.focused, window.surface);
	log_out();
}

POOP_TEST(window_shortcuts, normal, move_and_resize) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window red;
	struct poop_app_window green;
	poop_app_open(&app, &red, RED);
	poop_app_open(&app, &green, GREEN);
	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(KEY_H);
	poop_release(0, KEY_LEFTSHIFT);
	poop_app_draw(&red, red.width, red.height);
	assert_int_equal(poop_stage_color(&stage, monitor, 50, 50), GREEN);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), RED);
	assert_ptr_equal(app.focused, green.surface);
	poop_press(0, KEY_LEFTCTRL);
	use_shortcut(KEY_L);
	poop_release(0, KEY_LEFTCTRL);
	assert_true(green.width > 96);
	assert_int_equal(green.width + red.width, 192);
	log_out();
}

POOP_TEST(window_shortcuts, normal, one_asks_the_app_to_close) {
	(void)log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	use_shortcut(KEY_Q);
	assert_true(right.is_asked_to_close);
	assert_false(left.is_asked_to_close);
	// Whether it does is up to the app. It may have to save something first.
	assert_ptr_equal(app.focused, right.surface);
	log_out();
}

// Without one, the longer side is split.
POOP_TEST(window_shortcuts, edge, two_decide_where_the_next_window_opens) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window window;
	struct poop_app_window next;
	poop_app_open(&app, &window, RED);
	use_shortcut(KEY_V);
	poop_app_open(&app, &next, GREEN);
	expect_size(&next, 196, 46);
	expect_size(&window, 196, 46);
	poop_app_close(&next);
	poop_stage_resize_monitor(monitor, 100, 200);
	use_shortcut(KEY_B);
	poop_app_open(&app, &next, GREEN);
	expect_size(&next, 46, 196);
	expect_size(&window, 46, 196);
	log_out();
}

// Where both keys are of a pair, and what the focused window gets from them if
// it is the first of two windows, and then if it is the second one.
static void check_pair(
	uint32_t back, uint32_t forth, struct poop_app_window windows[2]) {
	struct wl_surface *first = windows[0].surface;
	struct wl_surface *second = windows[1].surface;
	assert_ptr_equal(app.focused, second);
	use_shortcut(back);
	assert_ptr_equal(app.focused, first);
	use_shortcut(back); // there is nothing
	assert_ptr_equal(app.focused, first);
	use_shortcut(forth);
	assert_ptr_equal(app.focused, second);

	int width = windows[1].width;
	int height = windows[1].height;
	poop_press(0, KEY_LEFTCTRL);
	use_shortcut(back);
	assert_int_equal(windows[1].width + windows[1].height, width + height + 50);
	use_shortcut(forth);
	use_shortcut(forth);
	assert_int_equal(windows[1].width + windows[1].height, width + height - 50);
	use_shortcut(back);
	poop_release(0, KEY_LEFTCTRL);

	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(back);
	poop_release(0, KEY_LEFTSHIFT);
	assert_ptr_equal(app.focused, second);
	use_shortcut(back); // it is the first one now
	assert_ptr_equal(app.focused, second);
	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(forth);
	poop_release(0, KEY_LEFTSHIFT);
	use_shortcut(back);
	assert_ptr_equal(app.focused, first);
}

POOP_TEST(window_shortcuts, edge, each_key_has_its_direction) {
	struct wlr_output *monitor = log_in();
	poop_stage_resize_monitor(monitor, 400, 300);
	struct poop_app_window windows[2];
	poop_app_open(&app, &windows[0], RED);
	poop_app_open(&app, &windows[1], GREEN);
	check_pair(KEY_H, KEY_L, windows);
	poop_app_close(&windows[1]);
	use_shortcut(KEY_V);
	poop_app_open(&app, &windows[1], GREEN);
	check_pair(KEY_K, KEY_J, windows);
	log_out();
}

POOP_TEST(window_shortcuts, failure, others_are_left_to_the_caller) {
	(void)log_in();
	assert_true(poop_windows_handle(stage.windows, POOP_SHORTCUT_CLOSE));
	assert_true(poop_windows_handle(stage.windows, POOP_SHORTCUT_FOCUS_LEFT));
	assert_true(poop_windows_handle(stage.windows, POOP_SHORTCUT_SPLIT_BESIDE));
	assert_true(poop_windows_handle(stage.windows, POOP_SHORTCUT_SPLIT_BELOW));
	assert_false(poop_windows_handle(stage.windows, POOP_SHORTCUT_NONE));
	assert_false(poop_windows_handle(stage.windows, POOP_SHORTCUT_TERMINAL));
	assert_false(poop_windows_handle(stage.windows, POOP_SHORTCUT_QUIT));
	log_out();
}

POOP_TEST(window_monitors, normal, windows_move_between_them) {
	(void)log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 120, 80);
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	poop_press(0, KEY_LEFTSHIFT);
	use_shortcut(KEY_L);
	poop_release(0, KEY_LEFTSHIFT);
	expect_size(&window, 116, 76);
	assert_int_equal(poop_stage_color(&stage, second, 50, 50), RED);
	log_out();
}

POOP_TEST(window_monitors, edge, a_new_size_counts_at_once) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	poop_stage_resize_monitor(monitor, 300, 150);
	poop_app_sync(&app);
	expect_size(&window, 296, 146);
	log_out();
}

POOP_TEST(window_monitors, edge, windows_leave_one_that_goes) {
	struct wlr_output *first = log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 120, 80);
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	wlr_output_destroy(first);
	poop_app_sync(&app);
	expect_size(&window, 116, 76);
	assert_true(window.is_active);
	assert_int_equal(poop_stage_color(&stage, second, 50, 50), RED);
	log_out();
}

// Such as while a laptop's lid is closed.
POOP_TEST(window_monitors, failure, without_any_windows_wait) {
	struct wlr_output *monitor = log_in();
	struct poop_app_window early;
	struct poop_app_window late;
	poop_app_open(&app, &early, RED);
	wlr_output_destroy(monitor);
	poop_app_sync(&app);
	poop_app_open(&app, &late, GREEN);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_app_sync(&app);
	expect_size(&early, 96, 96);
	expect_size(&late, 96, 96);
	poop_app_draw(&late, 96, 96);
	assert_int_equal(poop_stage_color(&stage, monitor, 50, 50), RED);
	assert_int_equal(poop_stage_color(&stage, monitor, 150, 50), GREEN);
	assert_true(late.is_active);
	log_out();
}

POOP_TEST(title_bars, normal, apps_draw_none) {
	(void)log_in();
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	assert_int_equal(window.decoration_mode, SERVER_SIDE);
	assert_int_equal(app.older_mode, SERVER_SIDE);
	log_out();
}

POOP_TEST(title_bars, edge, asking_for_one_does_not_help) {
	(void)log_in();
	struct poop_app_window window;
	poop_app_open(&app, &window, RED);
	int configures = window.configures;
	poop_app_ask_for_title_bar(&window);
	assert_int_equal(window.configures, configures + 1); // it waits for that
	assert_int_equal(window.decoration_mode, SERVER_SIDE);
	log_out();
}

POOP_TEST(title_bars, failure, every_allocation_is_checked) {
	struct wl_display *display = wl_display_create();
	assert_non_null(display);
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		calls_until_failure = ++calls;
		has_worked = poop_decorations_offer(display);
		calls_until_failure = 0;
	}
	wl_display_destroy(display);
	assert_true(has_worked);
	assert_int_in_range(calls, 4, 999);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(app_windows, normal, one_fills_the_monitor),
		POOP_CASE(app_windows, normal, several_share_it),
		POOP_CASE(app_windows, edge, the_wrong_size_harms_nobody),
		POOP_CASE(app_windows, edge, shadows_are_cut_off),
		POOP_CASE(app_windows, edge, one_without_space_covers_nobody),
		POOP_CASE(app_windows, edge, one_can_hide_and_come_back),
		POOP_CASE(app_windows, failure, a_crash_leaves_the_others_alone),
		POOP_CASE(app_windows, failure, asking_for_the_monitor_changes_nothing),
		POOP_CASE(app_windows, failure, every_allocation_is_checked),
		POOP_CASE(
			app_windows, failure, opening_one_without_memory_leaves_no_trace),
		POOP_CASE(window_focus, normal, only_a_click_changes_it),
		POOP_CASE(window_focus, normal, its_border_stands_out),
		POOP_CASE(window_focus, normal, shortcuts_change_it),
		POOP_CASE(window_focus, edge, a_click_on_the_border_is_enough),
		POOP_CASE(window_focus, edge, an_empty_monitor_can_have_it),
		POOP_CASE(window_focus, failure, there_is_nothing_to_focus),
		POOP_CASE(window_shortcuts, normal, move_and_resize),
		POOP_CASE(window_shortcuts, normal, one_asks_the_app_to_close),
		POOP_CASE(
			window_shortcuts, edge, two_decide_where_the_next_window_opens),
		POOP_CASE(window_shortcuts, edge, each_key_has_its_direction),
		POOP_CASE(window_shortcuts, failure, others_are_left_to_the_caller),
		POOP_CASE(window_monitors, normal, windows_move_between_them),
		POOP_CASE(window_monitors, edge, a_new_size_counts_at_once),
		POOP_CASE(window_monitors, edge, windows_leave_one_that_goes),
		POOP_CASE(window_monitors, failure, without_any_windows_wait),
		POOP_CASE(title_bars, normal, apps_draw_none),
		POOP_CASE(title_bars, edge, asking_for_one_does_not_help),
		POOP_CASE(title_bars, failure, every_allocation_is_checked),
	};
	return POOP_RUN(cases);
}
