// Windows of real X11 apps, with the real Xwayland and our helper. Whatever
// happens to them afterwards is in x11_windows_test.c.
#include "app.h"
#include "devices.h"
#include "helper.h"
#include "poop_test.h"
#include "process.h"
#include "stage.h"
#include "x11_app.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	WIDTH = 400, // of the monitor
	HEIGHT = 300,
	BORDER = 2,
	SOURCE_APP = 1, // the request comes from an app
	// For the first number of WM_NORMAL_HINTS.
	HAS_LIMITS = 0x30,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_helper helper;
static struct poop_app wayland; // an app that doesn't know X11
static struct poop_x11_app app;
static struct poop_x11_app_window red;
static struct poop_x11_app_window green;

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&wayland, stage.display);
	poop_helper_start(&helper, stage.display, true);
	poop_x11_app_start(&app, &helper);
}

static void log_out(void) {
	poop_x11_app_stop(&app);
	poop_helper_stop(&helper);
	poop_app_stop(&wayland);
	poop_stage_close(&stage);
}

static uint32_t color_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

// Looks only once, because that takes a while.
static bool is_at(uint32_t color, int x, int y, int width, int height) {
	uint32_t *pixels = poop_stage_look(&stage, monitor);
	const struct {
		int x;
		int y;
		bool is_inside;
	} places[] = {
		{x, y, true},
		{x + width - 1, y + height - 1, true},
		{x - 1, y, false},
		{x, y - 1, false},
		{x + width, y + height - 1, false},
		{x + width - 1, y + height, false},
	};
	bool is_right = true;
	for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
		uint32_t found = pixels[places[i].y * WIDTH + places[i].x] & 0xffffffU;
		is_right = is_right && (found == color) == places[i].is_inside;
	}
	free(pixels);
	return is_right;
}

// Lets everybody work, and shows frames, until this becomes true.
#define UNTIL(condition) \
	POOP_HELPER_UNTIL(&helper, (poop_stage_draw(&stage), (condition)))

// That the window is there, in this color, and that the app knows.
static void expect_window(const struct poop_x11_app_window *window,
	uint32_t color, int x, int y, int width, int height) {
	UNTIL(is_at(color, x, y, width, height));
	assert_int_equal(window->x, x);
	assert_int_equal(window->y, y);
	assert_int_equal(window->width, width);
	assert_int_equal(window->height, height);
}

static void expect_whole_tile(
	const struct poop_x11_app_window *window, uint32_t color) {
	expect_window(
		window, color, BORDER, BORDER, WIDTH - 2 * BORDER, HEIGHT - 2 * BORDER);
}

static void open_red(void) {
	poop_x11_app_create(&app, &red, RED, 200, 100);
	poop_x11_app_show(&red);
}

static void ask(struct poop_x11_app_window *window, const char *message,
	uint32_t first, uint32_t second) {
	const uint32_t data[5] = {first, second, 0, SOURCE_APP, 0};
	poop_x11_app_ask(window, message, data);
}

POOP_TEST(x11_app_window, normal, becomes_a_tile) {
	log_in();
	open_red();
	expect_whole_tile(&red, RED);
	// The first picture had the right size already.
	assert_int_equal(red.width_at_start, WIDTH - 2 * BORDER);
	log_out();
}

POOP_TEST(x11_app_window, normal, two_share_the_monitor) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	expect_window(&red, RED, 2, 2, 196, 296);
	expect_window(&green, GREEN, 202, 2, 196, 296);
	xcb_destroy_window(app.x11, green.id);
	poop_x11_app_sync(&app);
	expect_whole_tile(&red, RED);
	log_out();
}

POOP_TEST(x11_app_window, normal, is_listed_for_tools) {
	log_in();
	open_red();
	uint32_t ids[4];
	size_t count =
		poop_x11_app_get(&app, app.screen->root, "_NET_CLIENT_LIST", ids, 4);
	assert_int_equal(count, 1);
	assert_int_equal(ids[0], red.id);
	assert_int_equal(poop_x11_app_get(&app, red.id, "WM_STATE", ids, 4), 2);
	assert_int_equal(ids[0], 1);
	poop_x11_app_hide(&red);
	assert_int_equal(poop_x11_app_get(&app, red.id, "WM_STATE", ids, 4), 2);
	assert_int_equal(ids[0], 0);
	count =
		poop_x11_app_get(&app, app.screen->root, "_NET_CLIENT_LIST", ids, 4);
	assert_int_equal(count, 0);
	log_out();
}

// What the helper tells about processes.
static uint32_t told_process;

static void note_process(void *data, enum wl_protocol_logger_type direction,
	const struct wl_protocol_logger_message *message) {
	(void)data;
	if (direction == WL_PROTOCOL_LOGGER_REQUEST &&
		strcmp(message->message->name, "set_process") == 0)
		told_process = message->arguments[0].u;
}

// So that windows open where their app was started.
POOP_TEST(x11_app_window, normal, belongs_to_a_process) {
	log_in();
	told_process = 0;
	struct wl_protocol_logger *logger =
		wl_display_add_protocol_logger(stage.display, note_process, NULL);
	assert_non_null(logger);
	open_red();
	assert_int_equal(told_process, getpid());
	wl_protocol_logger_destroy(logger);
	log_out();
}

POOP_TEST(x11_app_window, edge, can_come_back) {
	log_in();
	open_red();
	expect_whole_tile(&red, RED);
	poop_x11_app_hide(&red);
	UNTIL(color_at(WIDTH / 2, HEIGHT / 2) != RED);
	poop_x11_app_show(&red);
	expect_whole_tile(&red, RED);
	log_out();
}

// It catches clicks, for example. There is nothing to show.
POOP_TEST(x11_app_window, edge, without_a_picture_is_left_alone) {
	log_in();
	open_red();
	xcb_window_t id = xcb_generate_id(app.x11);
	xcb_create_window(app.x11, XCB_COPY_FROM_PARENT, id, app.screen->root, 0, 0,
		50, 50, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, 0, NULL);
	xcb_map_window(app.x11, id);
	poop_x11_app_sync(&app);
	xcb_get_window_attributes_reply_t *attributes =
		xcb_get_window_attributes_reply(
			app.x11, xcb_get_window_attributes(app.x11, id), NULL);
	assert_non_null(attributes);
	assert_int_equal(attributes->map_state, XCB_MAP_STATE_VIEWABLE);
	free(attributes);
	uint32_t state[2];
	assert_int_equal(poop_x11_app_get(&app, id, "WM_STATE", state, 2), 0);
	expect_whole_tile(&red, RED);
	log_out();
}

// Some apps take their window out of the root window, to put it into another.
POOP_TEST(x11_app_window, edge, can_move_into_another) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 202, 2, 196, 296);
	xcb_reparent_window(app.x11, green.id, red.id, 0, 0);
	poop_x11_app_sync(&app);
	assert_int_equal(red.width, WIDTH - 2 * BORDER);
	UNTIL(color_at(WIDTH - 5, 5) == RED);
	assert_int_equal(color_at(5, 5), GREEN);
	xcb_reparent_window(app.x11, green.id, app.screen->root, 0, 0);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 202, 2, 196, 296);
	log_out();
}

static void press_close(void) {
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_LEFTSHIFT);
	poop_press(0, KEY_Q);
	poop_release(0, KEY_Q);
	poop_release(0, KEY_LEFTSHIFT);
	poop_release(0, KEY_LEFTMETA);
}

// Nobody tells the window manager when a window inside another one is gone.
POOP_TEST(x11_app_window, edge, its_number_can_be_used_again) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	xcb_reparent_window(app.x11, green.id, red.id, 0, 0);
	xcb_destroy_window(app.x11, green.id);
	poop_x11_app_sync(&app);
	const uint32_t values[] = {GREEN, XCB_EVENT_MASK_STRUCTURE_NOTIFY};
	const uint32_t mask =
		(uint32_t)XCB_CW_BACK_PIXEL | (uint32_t)XCB_CW_EVENT_MASK;
	xcb_create_window(app.x11, XCB_COPY_FROM_PARENT, green.id, app.screen->root,
		0, 0, 200, 100, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
		mask, values);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 202, 2, 196, 296);
	poop_x11_app_set_names(&green, "WM_PROTOCOLS", "WM_DELETE_WINDOW", NULL);
	poop_x11_app_sync(&app);
	press_close();
	poop_x11_app_sync(&app);
	assert_int_equal(green.close_requests, 1);
	log_out();
}

// The next thing that happens would reveal it, but maybe nothing does.
POOP_TEST(x11_app_window, edge, is_heard_while_the_helper_writes) {
	char *usual = strdup(poop_require_env("POOPWM_X11_BINARY"));
	assert_non_null(usual);
	const char *slow = poop_require_env("POOPWM_X11_SLOW_BINARY");
	assert_int_equal(setenv("POOPWM_X11_BINARY", slow, 1), 0);
	log_in();
	assert_int_equal(setenv("POOPWM_X11_BINARY", usual, 1), 0);
	free(usual);
	helper.patience_ms = 2000; // it needs a tenth of a second
	poop_x11_app_sync(&app);
	// The helper asks for news of each window. As soon as the server has
	// answered us, it knows of this one, and waits before it writes that.
	poop_x11_app_create(&app, &red, RED, 200, 100);
	(void)poop_x11_app_focused(&app);
	poop_x11_app_sync(&app);
	helper.patience_ms = POOP_TIMEOUT_MS;
	poop_x11_app_show(&red);
	expect_whole_tile(&red, RED);
	log_out();
}

POOP_TEST(x11_app_window, failure, can_be_gone_before_it_opens) {
	log_in();
	open_red();
	for (int i = 0; i < 20; i++) {
		poop_x11_app_create(&app, &green, GREEN, 200, 100);
		xcb_map_window(app.x11, green.id);
		if (i % 2 == 0)
			xcb_unmap_window(app.x11, green.id);
		xcb_destroy_window(app.x11, green.id);
	}
	poop_x11_app_sync(&app);
	expect_whole_tile(&red, RED);
	log_out();
}

POOP_TEST(x11_app_window, failure, others_survive_an_app_that_ends) {
	log_in();
	open_red();
	struct poop_x11_app second;
	poop_x11_app_start(&second, &helper);
	poop_x11_app_create(&second, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 202, 2, 196, 296);
	poop_x11_app_stop(&second);
	UNTIL(color_at(300, 150) == RED);
	poop_x11_app_sync(&app);
	expect_whole_tile(&red, RED);
	log_out();
}

static void set_limits(struct poop_x11_app_window *window, uint32_t min_width,
	uint32_t min_height, uint32_t max_width, uint32_t max_height) {
	const uint32_t values[18] = {
		HAS_LIMITS, 0, 0, 0, 0, min_width, min_height, max_width, max_height};
	poop_x11_app_set(window, "WM_NORMAL_HINTS", XCB_ATOM_WM_SIZE_HINTS, values,
		sizeof(values) / sizeof(values[0]));
}

static void resize(
	const struct poop_x11_app_window *window, uint32_t width, uint32_t height) {
	const uint32_t size[] = {width, height};
	const uint32_t mask =
		(uint32_t)XCB_CONFIG_WINDOW_WIDTH | (uint32_t)XCB_CONFIG_WINDOW_HEIGHT;
	xcb_configure_window(app.x11, window->id, (uint16_t)mask, size);
	poop_x11_app_sync(&app);
}

static void move(const struct poop_x11_app_window *window, uint32_t x) {
	xcb_configure_window(app.x11, window->id, XCB_CONFIG_WINDOW_X, &x);
	poop_x11_app_sync(&app);
}

POOP_TEST(x11_app_size, normal, a_dialog_has_its_own) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	poop_x11_app_set(&green, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &red.id, 1);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	expect_whole_tile(&red, RED);
	log_out();
}

POOP_TEST(x11_app_size, normal, a_fixed_one_stays) {
	log_in();
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	set_limits(&green, 100, 80, 100, 80);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	log_out();
}

POOP_TEST(x11_app_size, normal, a_floating_window_can_change_it) {
	log_in();
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	poop_x11_app_set_names(&green, "_NET_WM_WINDOW_TYPE",
		"_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_WINDOW_TYPE_NORMAL");
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	resize(&green, 200, 100);
	assert_int_equal(green.width, 200);
	assert_int_equal(green.height, 100);
	expect_window(&green, GREEN, green.x, green.y, 200, 100);
	log_out();
}

// It would wait for an answer otherwise.
POOP_TEST(x11_app_size, edge, a_tile_hears_that_nothing_changes) {
	log_in();
	open_red();
	int places = red.places;
	resize(&red, 100, 100);
	assert_int_equal(red.places, places + 1);
	move(&red, 50);
	assert_int_equal(red.places, places + 2);
	expect_whole_tile(&red, RED);
	log_out();
}

POOP_TEST(x11_app_size, edge, is_free_before_it_opens) {
	log_in();
	poop_x11_app_create(&app, &green, GREEN, 10, 10);
	poop_x11_app_set_names(
		&green, "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_DIALOG", NULL);
	resize(&green, 100, 80);
	assert_int_equal(green.width, 100);
	move(&green, 30);
	assert_int_equal(green.x, 30);
	const uint32_t border = 7;
	xcb_configure_window(
		app.x11, green.id, XCB_CONFIG_WINDOW_BORDER_WIDTH, &border);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	log_out();
}

// Every event has 32 bytes, but this one needs only 28. The others could be
// anything from the memory of the helper.
POOP_TEST(x11_app_size, failure, an_answer_tells_nothing_else) {
	log_in();
	open_red();
	int places = red.places;
	resize(&red, 100, 100);
	assert_int_equal(red.places, places + 1);
	assert_int_equal(red.rest, 0);
	log_out();
}

POOP_TEST(x11_app_size, failure, owners_that_make_no_sense_count_as_none) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	const xcb_window_t owners[] = {
		green.id, app.screen->root, XCB_WINDOW_NONE, 0x12345678};
	for (size_t i = 0; i < sizeof(owners) / sizeof(owners[0]); i++) {
		poop_x11_app_set(
			&green, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &owners[i], 1);
		poop_x11_app_show(&green);
		expect_window(&green, GREEN, 150, 110, 100, 80);
		poop_x11_app_hide(&green);
	}
	// Two that own each other.
	poop_x11_app_set(&green, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &red.id, 1);
	poop_x11_app_show(&green);
	poop_x11_app_set(&red, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &green.id, 1);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	log_out();
}

static bool is_fullscreen(void) {
	return color_at(0, 0) == RED && color_at(WIDTH - 1, HEIGHT - 1) == RED;
}

static bool says(struct poop_x11_app_window *window, const char *state) {
	return poop_x11_app_has(window, "_NET_WM_STATE", state);
}

static void ask_for_state(
	struct poop_x11_app_window *window, uint32_t action, const char *state) {
	ask(window, "_NET_WM_STATE", action, poop_x11_app_atom(&app, state));
}

POOP_TEST(x11_app_state, normal, fullscreen_covers_the_monitor) {
	log_in();
	open_red();
	ask_for_state(&red, 1, "_NET_WM_STATE_FULLSCREEN");
	UNTIL(is_fullscreen());
	assert_int_equal(red.width, WIDTH);
	assert_int_equal(red.height, HEIGHT);
	assert_true(says(&red, "_NET_WM_STATE_FULLSCREEN"));
	ask_for_state(&red, 0, "_NET_WM_STATE_FULLSCREEN");
	expect_whole_tile(&red, RED);
	assert_false(says(&red, "_NET_WM_STATE_FULLSCREEN"));
	log_out();
}

POOP_TEST(x11_app_state, edge, can_start_in_fullscreen) {
	log_in();
	poop_x11_app_create(&app, &red, RED, 200, 100);
	poop_x11_app_set_names(
		&red, "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN", NULL);
	poop_x11_app_show(&red);
	UNTIL(is_fullscreen());
	assert_int_equal(red.width_at_start, WIDTH);
	assert_true(says(&red, "_NET_WM_STATE_FULLSCREEN"));
	ask_for_state(&red, 2, "_NET_WM_STATE_FULLSCREEN");
	expect_whole_tile(&red, RED);
	ask_for_state(&red, 2, "_NET_WM_STATE_FULLSCREEN");
	UNTIL(is_fullscreen());
	log_out();
}

// It has the size already, so only the border is in the way.
POOP_TEST(x11_app_state, edge, fullscreen_has_no_border) {
	log_in();
	poop_x11_app_create(&app, &red, RED, WIDTH, HEIGHT);
	const uint32_t border = 7;
	xcb_configure_window(
		app.x11, red.id, XCB_CONFIG_WINDOW_BORDER_WIDTH, &border);
	poop_x11_app_set_names(
		&red, "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN", NULL);
	poop_x11_app_show(&red);
	UNTIL(is_fullscreen());
	xcb_get_geometry_reply_t *geometry = xcb_get_geometry_reply(
		app.x11, xcb_get_geometry(app.x11, red.id), NULL);
	assert_non_null(geometry);
	assert_int_equal(geometry->border_width, 0);
	free(geometry);
	log_out();
}

// An app can ask for two at once.
POOP_TEST(x11_app_state, edge, the_second_one_counts_too) {
	log_in();
	open_red();
	const uint32_t both[5] = {1, poop_x11_app_atom(&app, "_NET_WM_STATE_ABOVE"),
		poop_x11_app_atom(&app, "_NET_WM_STATE_FULLSCREEN"), SOURCE_APP, 0};
	poop_x11_app_ask(&red, "_NET_WM_STATE", both);
	UNTIL(is_fullscreen());
	assert_false(says(&red, "_NET_WM_STATE_ABOVE"));
	log_out();
}

POOP_TEST(x11_app_state, failure, others_change_nothing) {
	log_in();
	open_red();
	ask_for_state(&red, 1, "_NET_WM_STATE_MAXIMIZED_VERT");
	ask_for_state(&red, 1, "_NET_WM_STATE_HIDDEN");
	ask_for_state(&red, 7, "_NET_WM_STATE_FULLSCREEN");
	ask(&red, "_NET_WM_NOTHING", 1, 2);
	assert_false(says(&red, "_NET_WM_STATE_MAXIMIZED_VERT"));
	assert_false(says(&red, "_NET_WM_STATE_HIDDEN"));
	expect_whole_tile(&red, RED);
	log_out();
}

static xcb_window_t active_window(void) {
	uint32_t id = 0;
	size_t count =
		poop_x11_app_get(&app, app.screen->root, "_NET_ACTIVE_WINDOW", &id, 1);
	assert_int_equal(count, 1);
	return id;
}

static void click(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_end_frame(0);
	poop_release_button(0);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
}

POOP_TEST(x11_app_focus, normal, goes_to_the_new_window) {
	log_in();
	open_red();
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	assert_int_equal(active_window(), red.id);
	assert_true(says(&red, "_NET_WM_STATE_FOCUSED"));
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	assert_int_equal(poop_x11_app_focused(&app), green.id);
	assert_int_equal(active_window(), green.id);
	assert_false(says(&red, "_NET_WM_STATE_FOCUSED"));
	assert_true(says(&green, "_NET_WM_STATE_FOCUSED"));
	log_out();
}

// Drag and drop looks for its target from top to bottom.
static xcb_window_t find_top_window(void) {
	xcb_query_tree_reply_t *tree = xcb_query_tree_reply(
		app.x11, xcb_query_tree(app.x11, app.screen->root), NULL);
	assert_non_null(tree);
	int count = xcb_query_tree_children_length(tree);
	assert_true(count > 0);
	xcb_window_t top = xcb_query_tree_children(tree)[count - 1];
	free(tree);
	return top;
}

POOP_TEST(x11_app_focus, normal, follows_a_click) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	expect_window(&red, RED, 2, 2, 196, 296);
	assert_int_equal(find_top_window(), green.id);
	click(100, 100);
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	assert_true(says(&red, "_NET_WM_STATE_FOCUSED"));
	assert_false(says(&green, "_NET_WM_STATE_FOCUSED"));
	assert_int_equal(find_top_window(), red.id);
	log_out();
}

POOP_TEST(x11_app_focus, edge, can_leave_x11) {
	log_in();
	open_red();
	struct poop_app_window window;
	poop_app_open(&wayland, &window, BLUE);
	poop_x11_app_sync(&app);
	assert_int_equal(active_window(), XCB_WINDOW_NONE);
	assert_int_equal(poop_x11_app_focused(&app), XCB_WINDOW_NONE);
	assert_false(says(&red, "_NET_WM_STATE_FOCUSED"));
	poop_app_close(&window);
	log_out();
}

static void set_focus_model(
	struct poop_x11_app_window *window, uint32_t input, bool takes_focus) {
	const uint32_t hints[9] = {1, input};
	poop_x11_app_set(window, "WM_HINTS", XCB_ATOM_WM_HINTS, hints, 9);
	poop_x11_app_set_names(window, "WM_PROTOCOLS",
		takes_focus ? "WM_TAKE_FOCUS" : "WM_DELETE_WINDOW", NULL);
}

// Some apps give the keys to one of their windows themselves.
POOP_TEST(x11_app_focus, edge, some_apps_want_to_hear_of_it) {
	log_in();
	poop_x11_app_create(&app, &red, RED, 200, 100);
	set_focus_model(&red, 1, true);
	poop_x11_app_show(&red);
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	assert_int_equal(red.focus_offers, 1);
	struct poop_x11_app second;
	poop_x11_app_start(&second, &helper);
	poop_x11_app_create(&second, &green, GREEN, 200, 100);
	set_focus_model(&green, 0, true);
	poop_x11_app_show(&green);
	assert_int_equal(green.focus_offers, 1);
	assert_int_equal(poop_x11_app_focused(&app), XCB_WINDOW_NONE);
	xcb_set_input_focus(
		second.x11, XCB_INPUT_FOCUS_NONE, green.id, XCB_CURRENT_TIME);
	poop_x11_app_sync(&second);
	assert_int_equal(poop_x11_app_focused(&app), green.id);
	poop_x11_app_stop(&second);
	log_out();
}

POOP_TEST(x11_app_focus, edge, a_window_can_refuse_it) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	set_focus_model(&green, 0, false);
	poop_x11_app_show(&green);
	assert_int_equal(green.focus_offers, 0);
	assert_int_equal(poop_x11_app_focused(&app), XCB_WINDOW_NONE);
	log_out();
}

// It has to be answered first.
POOP_TEST(x11_app_focus, edge, stays_with_a_modal_dialog) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	poop_x11_app_set(&green, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &red.id, 1);
	poop_x11_app_show(&green);
	click(20, 20);
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	ask_for_state(&green, 1, "_NET_WM_STATE_MODAL");
	assert_true(says(&green, "_NET_WM_STATE_MODAL"));
	set_limits(&green, 50, 50, 200, 200);
	poop_x11_app_sync(&app);
	click(150, 120);
	click(20, 20);
	assert_int_equal(poop_x11_app_focused(&app), green.id);
	log_out();
}

// It would read what the user types for the other one.
POOP_TEST(x11_app_focus, failure, another_app_cannot_steal_it) {
	log_in();
	struct poop_x11_app thief;
	poop_x11_app_start(&thief, &helper);
	poop_x11_app_create(&thief, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	open_red();
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	xcb_set_input_focus(
		thief.x11, XCB_INPUT_FOCUS_NONE, green.id, XCB_CURRENT_TIME);
	poop_x11_app_sync(&thief);
	poop_x11_app_sync(&app);
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	poop_x11_app_stop(&thief);
	log_out();
}

static bool is_orange(int x, int y) {
	uint32_t color = color_at(x, y);
	return (color >> 16U & 0xffU) > (color & 0xffU);
}

POOP_TEST(x11_app_focus, failure, can_only_be_asked_for) {
	log_in();
	open_red();
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	assert_false(is_orange(0, HEIGHT / 2));
	ask(&red, "_NET_ACTIVE_WINDOW", SOURCE_APP, 0);
	UNTIL(is_orange(0, HEIGHT / 2));
	assert_int_equal(poop_x11_app_focused(&app), green.id);
	log_out();
}

POOP_TEST(x11_app_close, normal, the_app_is_asked) {
	log_in();
	poop_x11_app_create(&app, &red, RED, 200, 100);
	poop_x11_app_set_names(
		&red, "WM_PROTOCOLS", "WM_TAKE_FOCUS", "WM_DELETE_WINDOW");
	poop_x11_app_show(&red);
	press_close();
	poop_x11_app_sync(&app);
	assert_int_equal(red.close_requests, 1);
	expect_whole_tile(&red, RED);
	log_out();
}

// Such as taskbars and scripts.
POOP_TEST(x11_app_close, edge, other_apps_can_ask_too) {
	log_in();
	poop_x11_app_create(&app, &red, RED, 200, 100);
	poop_x11_app_set_names(&red, "WM_PROTOCOLS", "WM_DELETE_WINDOW", NULL);
	poop_x11_app_show(&red);
	ask(&red, "_NET_CLOSE_WINDOW", 0, SOURCE_APP);
	assert_int_equal(red.close_requests, 1);
	log_out();
}

POOP_TEST(x11_app_close, failure, an_app_that_cannot_be_asked_ends) {
	log_in();
	struct poop_x11_app simple;
	poop_x11_app_start(&simple, &helper);
	poop_x11_app_create(&simple, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	press_close();
	UNTIL(color_at(WIDTH / 2, HEIGHT / 2) != GREEN);
	xcb_generic_event_t *event = xcb_wait_for_event(simple.x11);
	for (; event != NULL; event = xcb_wait_for_event(simple.x11))
		free(event);
	assert_int_not_equal(xcb_connection_has_error(simple.x11), 0);
	poop_x11_app_stop(&simple);
	open_red();
	log_out();
}

POOP_TEST(x11_app_menu, normal, is_where_the_app_puts_it) {
	log_in();
	open_red();
	poop_x11_app_create_menu(&app, &green, GREEN, 50, 60, 70, 80);
	poop_x11_app_show(&green);
	UNTIL(is_at(GREEN, 50, 60, 70, 80));
	assert_int_equal(poop_x11_app_focused(&app), red.id);
	move(&green, 150);
	UNTIL(is_at(GREEN, 150, 60, 70, 80));
	poop_x11_app_hide(&green);
	expect_whole_tile(&red, RED);
	log_out();
}

static void go_to_workspace(uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, key);
	poop_release(0, key);
	poop_release(0, KEY_LEFTMETA);
	poop_x11_app_sync(&app);
}

// Few menus say to which window they belong.
POOP_TEST(x11_app_menu, edge, belongs_to_the_window_with_the_keys) {
	log_in();
	open_red();
	poop_x11_app_create_menu(&app, &green, GREEN, 50, 60, 70, 80);
	poop_x11_app_show(&green);
	UNTIL(is_at(GREEN, 50, 60, 70, 80));
	go_to_workspace(KEY_2);
	UNTIL(color_at(60, 70) != GREEN);
	go_to_workspace(KEY_1);
	UNTIL(is_at(GREEN, 50, 60, 70, 80));
	log_out();
}

// Even if the user is somewhere else by now.
POOP_TEST(x11_app_menu, edge, a_menu_of_a_menu_belongs_to_the_window) {
	log_in();
	open_red();
	go_to_workspace(KEY_2);
	poop_x11_app_create(&app, &green, GREEN, 200, 100);
	poop_x11_app_show(&green);
	expect_whole_tile(&green, GREEN);
	struct poop_x11_app_window first;
	poop_x11_app_create_menu(&app, &first, RED, 50, 60, 70, 80);
	poop_x11_app_set(&first, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &red.id, 1);
	poop_x11_app_show(&first);
	struct poop_x11_app_window second;
	poop_x11_app_create_menu(&app, &second, BLUE, 130, 60, 70, 80);
	poop_x11_app_set(
		&second, "WM_TRANSIENT_FOR", XCB_ATOM_WINDOW, &first.id, 1);
	poop_x11_app_show(&second);
	expect_whole_tile(&green, GREEN);
	assert_int_equal(color_at(60, 70), GREEN);
	assert_int_equal(color_at(140, 70), GREEN);
	go_to_workspace(KEY_1);
	UNTIL(is_at(BLUE, 130, 60, 70, 80));
	log_out();
}

POOP_TEST(x11_app_menu, edge, can_come_back) {
	log_in();
	open_red();
	poop_x11_app_create_menu(&app, &green, GREEN, 50, 60, 70, 80);
	for (int i = 0; i < 2; i++) {
		poop_x11_app_show(&green);
		UNTIL(is_at(GREEN, 50, 60, 70, 80));
		poop_x11_app_hide(&green);
		expect_whole_tile(&red, RED);
	}
	log_out();
}

// Such as a notification.
POOP_TEST(x11_app_menu, failure, does_not_belong_to_another_app) {
	log_in();
	open_red();
	struct poop_x11_app second;
	poop_x11_app_start(&second, &helper);
	poop_x11_app_create_menu(&second, &green, GREEN, 50, 60, 70, 80);
	poop_x11_app_show(&green);
	UNTIL(is_at(GREEN, 50, 60, 70, 80));
	go_to_workspace(KEY_2);
	UNTIL(color_at(200, 200) != RED);
	assert_true(is_at(GREEN, 50, 60, 70, 80));
	poop_x11_app_stop(&second);
	log_out();
}

POOP_TEST(x11_app_menu, failure, needs_no_window) {
	log_in();
	poop_x11_app_create_menu(&app, &green, GREEN, 50, 60, 70, 80);
	poop_x11_app_show(&green);
	UNTIL(is_at(GREEN, 50, 60, 70, 80));
	assert_int_equal(poop_x11_app_focused(&app), XCB_WINDOW_NONE);
	log_out();
}

static void hold(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
}

static void open_dialog(void) {
	poop_x11_app_create(&app, &green, GREEN, 100, 80);
	poop_x11_app_set_names(
		&green, "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_DIALOG", NULL);
	poop_x11_app_show(&green);
	expect_window(&green, GREEN, 150, 110, 100, 80);
}

static void ask_to_pull(uint32_t direction) {
	const uint32_t data[5] = {0, 0, direction, 1, SOURCE_APP};
	poop_x11_app_ask(&green, "_NET_WM_MOVERESIZE", data);
}

// Apps that draw their own title bar.
POOP_TEST(x11_app_mouse, normal, an_app_can_let_it_move_the_window) {
	log_in();
	open_dialog();
	hold(200, 150);
	ask_to_pull(8);
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 180, 130, 100, 80);
	log_out();
}

POOP_TEST(x11_app_mouse, edge, or_pull_at_a_corner) {
	log_in();
	open_dialog();
	hold(245, 185);
	ask_to_pull(4);
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 150, 110, 130, 100);
	log_out();
}

// The app has set them while the window was open.
POOP_TEST(x11_app_mouse, edge, stops_at_new_limits) {
	log_in();
	open_dialog();
	set_limits(&green, 50, 50, 120, 90);
	poop_x11_app_sync(&app);
	hold(245, 185);
	ask_to_pull(4);
	poop_move_mouse(0, 100, 80);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 150, 110, 120, 90);
	log_out();
}

POOP_TEST(x11_app_mouse, failure, not_without_a_button) {
	log_in();
	open_dialog();
	hold(200, 150);
	ask_to_pull(9); // with the keyboard
	poop_release_button(0);
	poop_end_frame(0);
	ask_to_pull(8);
	poop_move_mouse(0, 30, 20);
	poop_end_frame(0);
	poop_x11_app_sync(&app);
	expect_window(&green, GREEN, 150, 110, 100, 80);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_app_window, normal, becomes_a_tile),
		POOP_CASE(x11_app_window, normal, two_share_the_monitor),
		POOP_CASE(x11_app_window, normal, is_listed_for_tools),
		POOP_CASE(x11_app_window, normal, belongs_to_a_process),
		POOP_CASE(x11_app_window, edge, can_come_back),
		POOP_CASE(x11_app_window, edge, without_a_picture_is_left_alone),
		POOP_CASE(x11_app_window, edge, can_move_into_another),
		POOP_CASE(x11_app_window, edge, its_number_can_be_used_again),
		POOP_CASE(x11_app_window, failure, can_be_gone_before_it_opens),
		POOP_CASE(x11_app_window, failure, others_survive_an_app_that_ends),
		POOP_CASE(x11_app_size, normal, a_dialog_has_its_own),
		POOP_CASE(x11_app_size, normal, a_fixed_one_stays),
		POOP_CASE(x11_app_size, normal, a_floating_window_can_change_it),
		POOP_CASE(x11_app_size, edge, a_tile_hears_that_nothing_changes),
		POOP_CASE(x11_app_size, edge, is_free_before_it_opens),
		POOP_CASE(x11_app_size, failure, an_answer_tells_nothing_else),
		POOP_CASE(
			x11_app_size, failure, owners_that_make_no_sense_count_as_none),
		POOP_CASE(x11_app_state, normal, fullscreen_covers_the_monitor),
		POOP_CASE(x11_app_state, edge, can_start_in_fullscreen),
		POOP_CASE(x11_app_state, edge, fullscreen_has_no_border),
		POOP_CASE(x11_app_state, edge, the_second_one_counts_too),
		POOP_CASE(x11_app_state, failure, others_change_nothing),
		POOP_CASE(x11_app_focus, normal, goes_to_the_new_window),
		POOP_CASE(x11_app_focus, normal, follows_a_click),
		POOP_CASE(x11_app_focus, edge, can_leave_x11),
		POOP_CASE(x11_app_focus, edge, some_apps_want_to_hear_of_it),
		POOP_CASE(x11_app_focus, edge, a_window_can_refuse_it),
		POOP_CASE(x11_app_focus, edge, stays_with_a_modal_dialog),
		POOP_CASE(x11_app_focus, failure, another_app_cannot_steal_it),
		POOP_CASE(x11_app_focus, failure, can_only_be_asked_for),
		POOP_CASE(x11_app_close, normal, the_app_is_asked),
		POOP_CASE(x11_app_close, edge, other_apps_can_ask_too),
		POOP_CASE(x11_app_close, failure, an_app_that_cannot_be_asked_ends),
		POOP_CASE(x11_app_menu, normal, is_where_the_app_puts_it),
		POOP_CASE(x11_app_menu, edge, belongs_to_the_window_with_the_keys),
		POOP_CASE(x11_app_menu, edge, a_menu_of_a_menu_belongs_to_the_window),
		POOP_CASE(x11_app_menu, edge, can_come_back),
		POOP_CASE(x11_app_menu, failure, does_not_belong_to_another_app),
		POOP_CASE(x11_app_menu, failure, needs_no_window),
		POOP_CASE(x11_app_mouse, normal, an_app_can_let_it_move_the_window),
		POOP_CASE(x11_app_mouse, edge, or_pull_at_a_corner),
		POOP_CASE(x11_app_mouse, edge, stops_at_new_limits),
		POOP_CASE(x11_app_mouse, failure, not_without_a_button),
		// If it fails, its helper keeps running and slows down all others.
		POOP_CASE(x11_app_window, edge, is_heard_while_the_helper_writes),
	};
	return POOP_RUN(cases);
}
