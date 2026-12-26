// Lets apps cover their monitor, and looks at what the user would see.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "scaling.h"
#include "stage.h"

#include "poopwm/platform/windows.h"

#include <wlr/types/wlr_output.h>

#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tearing-control-v1-client-protocol.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
	BLACK = 0,
	WIDTH = 200, // of the monitor
	HEIGHT = 100,
};

static struct poop_stage stage;
static struct poop_app app;
static struct wlr_output *monitor;

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&app, stage.display);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static uint32_t color_at(int x, int y) {
	return poop_stage_color(&stage, monitor, x, y);
}

// That this color fills the monitor, up to its corners.
static void expect_all(uint32_t color) {
	assert_int_equal(color_at(0, 0), color);
	assert_int_equal(color_at(WIDTH - 1, HEIGHT - 1), color);
	assert_int_equal(color_at(WIDTH / 2, HEIGHT / 2), color);
	assert_int_equal(color_at(WIDTH / 2 - 1, 0), color);
}

static void expect_size(
	const struct poop_app_window *window, int width, int height) {
	assert_int_equal(window->width, width);
	assert_int_equal(window->height, height);
}

// Draws the window in the size that the compositor wants.
static void follow(struct poop_app_window *window) {
	poop_app_draw(window, window->width, window->height);
}

static void click(int x, int y) {
	poop_move_mouse_home(0);
	poop_move_mouse(0, x, y);
	poop_press_button(0);
	poop_release_button(0);
	poop_app_sync(&app);
}

// Whether the border at the left side calls for the user.
static bool is_left_border_loud(void) {
	uint32_t color = color_at(0, 50);
	return color >> 16U > 0xc0 && (color & 0xffU) < 0x40;
}

static void use_shortcut(uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, key);
	poop_release(0, KEY_LEFTMETA);
	poop_app_sync(&app);
}

POOP_TEST(fullscreen_app, normal, covers_the_monitor_without_a_border) {
	log_in();
	struct poop_app_window film;
	struct poop_app_window other;
	poop_app_open(&app, &film, RED);
	poop_app_open(&app, &other, GREEN);
	click(50, 50); // on the film
	poop_app_set_fullscreen(&film, true);
	assert_true(film.is_fullscreen);
	expect_size(&film, WIDTH, HEIGHT);
	follow(&film);
	expect_all(RED);
	assert_ptr_equal(app.focused, film.surface);
	assert_true(film.is_active);
	assert_false(other.is_active);
	assert_false(other.is_fullscreen);
	log_out();
}

POOP_TEST(fullscreen_app, normal, goes_back_to_its_place) {
	log_in();
	struct poop_app_window film;
	struct poop_app_window other;
	poop_app_open(&app, &film, RED);
	poop_app_open(&app, &other, GREEN);
	click(50, 50); // on the film
	poop_app_set_fullscreen(&film, true);
	follow(&film);
	poop_app_set_fullscreen(&film, false);
	assert_false(film.is_fullscreen);
	expect_size(&film, 96, 96);
	follow(&film);
	assert_int_equal(color_at(50, 50), RED);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_int_not_equal(color_at(0, 0), RED); // its border
	assert_ptr_equal(app.focused, film.surface);
	log_out();
}

POOP_TEST(fullscreen_app, normal, may_start_that_way) {
	log_in();
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	struct poop_app_window film;
	poop_app_open_fullscreen(&app, &film, RED);
	assert_int_equal(film.configures, 2); // the second one has the focus
	assert_true(film.is_fullscreen);
	expect_size(&film, WIDTH, HEIGHT);
	expect_all(RED);
	assert_ptr_equal(app.focused, film.surface);
	log_out();
}

// So that it shows the button for it, but none that does nothing.
POOP_TEST(fullscreen_app, normal, knows_that_it_can) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	assert_true(film.can_be_fullscreen);
	assert_int_equal(film.capability_count, 1);
	log_out();
}

POOP_TEST(fullscreen_app, edge, can_change_its_mind_before_it_opens) {
	log_in();
	struct poop_app_window film;
	poop_app_prepare(&app, &film);
	expect_size(&film, WIDTH - 4, HEIGHT - 4);
	poop_app_set_fullscreen(&film, true);
	assert_true(film.is_fullscreen);
	expect_size(&film, WIDTH, HEIGHT);
	poop_app_set_fullscreen(&film, false);
	assert_false(film.is_fullscreen);
	expect_size(&film, WIDTH - 4, HEIGHT - 4);
	poop_app_set_fullscreen(&film, true);
	film.color = RED;
	follow(&film);
	expect_all(RED);
	log_out();
}

// Such as an old game.
POOP_TEST(fullscreen_app, edge, a_small_picture_is_in_the_middle) {
	log_in();
	struct poop_app_window game;
	poop_app_open(&app, &game, RED);
	poop_app_set_fullscreen(&game, true);
	poop_app_draw(&game, 100, 60);
	assert_int_equal(color_at(50, 20), RED);
	assert_int_equal(color_at(149, 79), RED);
	assert_int_equal(color_at(49, 50), BLACK);
	assert_int_equal(color_at(150, 50), BLACK);
	assert_int_equal(color_at(100, 19), BLACK);
	assert_int_equal(color_at(0, 0), BLACK);
	struct poop_app_window menu;
	poop_app_open_menu(&game, &menu, 10, 10, 20, 20, 0);
	assert_int_equal(color_at(60, 30), color_at(79, 49));
	assert_int_not_equal(color_at(60, 30), RED);
	assert_int_equal(color_at(59, 30), RED);
	poop_app_close(&menu);
	poop_app_draw(&game, WIDTH, HEIGHT);
	expect_all(RED);
	log_out();
}

POOP_TEST(fullscreen_app, edge, its_dialog_stays_above) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	poop_app_set_fullscreen(&film, true);
	follow(&film);
	struct poop_app_window question;
	poop_app_open_dialog(&app, &film, &question, BLUE, 60, 40);
	assert_int_equal(color_at(70, 30), BLUE);
	assert_int_equal(color_at(129, 69), BLUE);
	assert_int_equal(color_at(0, 0), RED);
	assert_ptr_equal(app.focused, question.surface);
	poop_app_close(&question);
	expect_all(RED);
	assert_ptr_equal(app.focused, film.surface);
	log_out();
}

// It is ready when the film ends, and takes no keys until then.
POOP_TEST(fullscreen_app, edge, others_open_behind_it) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	poop_app_set_fullscreen(&film, true);
	follow(&film);
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	expect_all(RED);
	assert_ptr_equal(app.focused, film.surface);
	assert_false(other.is_active);
	expect_size(&other, 96, 96);
	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &other, &dialog, BLUE, 40, 40);
	expect_all(RED);
	poop_app_close(&film);
	expect_size(&other, WIDTH - 4, HEIGHT - 4);
	follow(&other);
	assert_int_equal(color_at(10, 10), GREEN);
	assert_int_equal(color_at(150, 50), BLUE);
	log_out();
}

POOP_TEST(fullscreen_app, edge, a_dialog_gets_its_size_back) {
	log_in();
	struct poop_app_window dialog;
	poop_app_open_fixed(&app, &dialog, RED, 60, 40);
	poop_app_set_fullscreen(&dialog, true);
	expect_size(&dialog, WIDTH, HEIGHT);
	follow(&dialog);
	expect_all(RED);
	poop_app_set_fullscreen(&dialog, false);
	expect_size(&dialog, 60, 40);
	follow(&dialog);
	assert_int_equal(color_at(70, 30), RED);
	assert_int_equal(color_at(129, 69), RED);
	assert_int_equal(color_at(10, 10), BLACK);
	log_out();
}

POOP_TEST(fullscreen_app, edge, other_monitors_stay_as_they_are) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 200, 100);
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	click(300, 50);
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	assert_int_equal(poop_stage_color(&stage, second, 100, 50), GREEN);
	poop_app_set_fullscreen(&film, true);
	follow(&film);
	expect_all(RED);
	assert_int_equal(poop_stage_color(&stage, second, 100, 50), GREEN);
	assert_ptr_equal(app.focused, other.surface);
	log_out();
}

// The protocol wants one each time.
POOP_TEST(fullscreen_app, failure, always_gets_an_answer) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	int configures = film.configures;
	poop_app_set_fullscreen(&film, false);
	assert_int_equal(film.configures, ++configures);
	poop_app_set_fullscreen(&film, true);
	assert_int_equal(film.configures, ++configures);
	assert_true(film.is_fullscreen);
	poop_app_set_fullscreen(&film, true);
	assert_int_equal(film.configures, ++configures);
	assert_true(film.is_fullscreen);
	log_out();
}

POOP_TEST(fullscreen_app, failure, a_crash_shows_the_others_again) {
	log_in();
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	struct poop_app game;
	poop_app_start(&game, stage.display);
	struct poop_app_window window;
	poop_app_open_fullscreen(&game, &window, RED);
	expect_all(RED);
	poop_app_crash(&game);
	poop_app_stop(&game);
	poop_app_sync(&app);
	assert_int_equal(color_at(100, 50), GREEN);
	assert_ptr_equal(app.focused, other.surface);
	expect_size(&other, WIDTH - 4, HEIGHT - 4);
	log_out();
}

POOP_TEST(fullscreen_app, failure, waits_for_a_monitor) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	wlr_output_destroy(monitor);
	int configures = film.configures;
	poop_app_set_fullscreen(&film, true);
	assert_int_equal(film.configures, configures + 1);
	monitor = poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	poop_app_sync(&app);
	assert_true(film.is_fullscreen);
	expect_size(&film, WIDTH, HEIGHT);
	follow(&film);
	expect_all(RED);
	log_out();
}

// Otherwise, a film that has loaded at last would get what the user types.
static struct wlr_output *add_tv(void) {
	return poop_stage_add_monitor(&stage, 300, 200);
}

// How an app sees it that has started before.
static struct wl_output *find_tv(struct poop_app *viewer) {
	poop_app_sync(viewer);
	assert_int_equal(viewer->extras.monitor_count, 2);
	return viewer->extras.monitors[1];
}

static void expect_all_on(struct wlr_output *tv, uint32_t color) {
	assert_int_equal(poop_stage_color(&stage, tv, 0, 0), color);
	assert_int_equal(poop_stage_color(&stage, tv, 150, 100), color);
	assert_int_equal(poop_stage_color(&stage, tv, 299, 199), color);
}

POOP_TEST(fullscreen_choice, normal, covers_the_monitor_that_the_app_names) {
	log_in();
	struct wlr_output *tv = add_tv();
	struct wl_output *choice = find_tv(&app);
	struct poop_app_window film;
	struct poop_app_window other;
	poop_app_open(&app, &film, RED);
	poop_app_open(&app, &other, GREEN);
	click(50, 50); // on the film
	poop_app_cover(&film, choice);
	assert_true(film.is_fullscreen);
	expect_size(&film, 300, 200);
	expect_size(&other, 196, 96); // it has the monitor for itself now
	follow(&film);
	follow(&other);
	expect_all_on(tv, RED);
	assert_int_equal(color_at(50, 50), GREEN);
	assert_ptr_equal(app.focused, film.surface);
	poop_app_set_fullscreen(&film, false);
	assert_false(film.is_fullscreen);
	expect_size(&film, 96, 96);
	expect_size(&other, 96, 96);
	follow(&film);
	follow(&other);
	assert_int_equal(color_at(50, 50), RED);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_int_not_equal(poop_stage_color(&stage, tv, 150, 100), RED);
	assert_ptr_equal(app.focused, film.surface);
	log_out();
}

// It knows the size and the scale before it draws anything.
POOP_TEST(fullscreen_choice, edge, a_window_can_open_there) {
	log_in();
	struct wlr_output *tv = add_tv();
	poop_stage_scale_monitor(tv, 2);
	struct wl_output *choice = find_tv(&app);
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	struct poop_app_window film;
	poop_app_open_covering(&app, &film, RED, choice);
	assert_int_equal(film.configures, 2); // the second one has the focus
	assert_true(film.is_fullscreen);
	expect_size(&film, 150, 100);
	assert_int_equal(film.scaling.first_scale, 2 * POOP_SCALE_ONE);
	expect_all_on(tv, RED);
	expect_size(&other, 196, 96);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_ptr_equal(app.focused, film.surface);
	log_out();
}

// Nobody is disturbed there, and the user types on.
POOP_TEST(fullscreen_choice, edge, leaves_the_focus_with_the_user) {
	log_in();
	struct poop_app player;
	poop_app_start(&player, stage.display);
	struct wlr_output *tv = add_tv();
	struct wl_output *choice = find_tv(&player);
	struct poop_app_window film;
	struct poop_app_window text;
	poop_app_open(&player, &film, RED);
	poop_app_open(&app, &text, GREEN);
	poop_app_cover(&film, choice);
	poop_app_sync(&app);
	assert_true(film.is_fullscreen);
	follow(&film);
	expect_all_on(tv, RED);
	assert_ptr_equal(app.focused, text.surface);
	assert_null(player.focused);
	poop_app_stop(&player);
	log_out();
}

// The monitor counts that it would cover, and not the one where it is.
POOP_TEST(fullscreen_choice, edge, only_calls_the_user_who_works_there) {
	log_in();
	struct poop_app player;
	poop_app_start(&player, stage.display);
	struct wlr_output *tv = add_tv();
	struct wl_output *choice = find_tv(&player);
	struct poop_app_window film;
	struct poop_app_window text;
	poop_app_open(&player, &film, RED);
	click(350, 100);
	poop_app_open(&app, &text, GREEN);
	poop_app_cover(&film, choice);
	poop_app_sync(&app);
	assert_false(film.is_fullscreen);
	assert_true(is_left_border_loud());
	assert_int_equal(poop_stage_color(&stage, tv, 150, 100), GREEN);
	assert_ptr_equal(app.focused, text.surface);
	poop_app_stop(&player);
	log_out();
}

POOP_TEST(fullscreen_choice, failure, comes_back_from_an_unplugged_monitor) {
	log_in();
	struct wlr_output *tv = add_tv();
	struct wl_output *choice = find_tv(&app);
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	poop_app_cover(&film, choice);
	expect_size(&film, 300, 200);
	wlr_output_destroy(tv);
	poop_app_sync(&app);
	assert_false(film.is_fullscreen);
	expect_size(&film, 196, 96);
	assert_ptr_equal(app.focused, film.surface);
	// The app may not know yet that it is gone.
	poop_app_cover(&film, choice);
	assert_true(film.is_fullscreen);
	expect_size(&film, WIDTH, HEIGHT);
	follow(&film);
	expect_all(RED);
	log_out();
}

POOP_TEST(fullscreen_request, normal, only_marks_one_in_the_background) {
	log_in();
	struct poop_app player;
	poop_app_start(&player, stage.display);
	struct poop_app_window film;
	struct poop_app_window text;
	poop_app_open(&player, &film, RED);
	poop_app_open(&app, &text, GREEN);
	poop_app_set_fullscreen(&film, true);
	poop_app_sync(&app);
	assert_false(film.is_fullscreen);
	expect_size(&film, 96, 96);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_ptr_equal(app.focused, text.surface);
	assert_true(is_left_border_loud());
	click(50, 50); // on the film
	assert_false(is_left_border_loud());
	assert_false(film.is_fullscreen);
	poop_app_set_fullscreen(&film, true);
	assert_true(film.is_fullscreen);
	poop_app_draw(&film, WIDTH, HEIGHT);
	expect_all(RED);
	poop_app_stop(&player);
	log_out();
}

// Such as the slides of a talk, after a click in the window with the notes.
POOP_TEST(fullscreen_request, edge, a_press_in_another_window_of_the_app) {
	log_in();
	struct poop_app_window slides;
	struct poop_app_window notes;
	poop_app_open(&app, &slides, RED);
	poop_app_open(&app, &notes, GREEN);
	poop_app_set_fullscreen(&slides, true);
	assert_false(slides.is_fullscreen);
	poop_tap(0, KEY_A);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, notes.surface);
	poop_app_set_fullscreen(&slides, true);
	assert_true(slides.is_fullscreen);
	follow(&slides);
	expect_all(RED);
	assert_ptr_equal(app.focused, slides.surface);
	log_out();
}

// The user has done something else since then.
POOP_TEST(fullscreen_request, edge, a_shortcut_is_no_press_in_the_app) {
	log_in();
	struct poop_app_window film;
	struct poop_app_window text;
	poop_app_open(&app, &film, RED);
	poop_app_open(&app, &text, GREEN);
	click(50, 50);
	assert_ptr_equal(app.focused, film.surface);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_L);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, text.surface);
	poop_app_set_fullscreen(&film, true);
	assert_false(film.is_fullscreen);
	assert_true(is_left_border_loud());
	poop_release(0, KEY_L);
	poop_release(0, KEY_LEFTMETA);
	log_out();
}

// The protocol wants one each time.
POOP_TEST(fullscreen_request, failure, still_gets_an_answer) {
	log_in();
	struct poop_app_window film;
	struct poop_app_window text;
	poop_app_open(&app, &film, RED);
	poop_app_open(&app, &text, GREEN);
	int configures = film.configures;
	poop_app_set_fullscreen(&film, true);
	assert_int_equal(film.configures, ++configures);
	assert_false(film.is_fullscreen);
	poop_app_set_fullscreen(&film, true);
	assert_int_equal(film.configures, ++configures);
	assert_false(film.is_fullscreen);
	poop_app_set_fullscreen(&film, false);
	assert_int_equal(film.configures, ++configures);
	assert_false(film.is_fullscreen);
	expect_size(&film, 96, 96);
	log_out();
}

POOP_TEST(fullscreen_shortcut, normal, covers_the_monitor_and_ends_that) {
	log_in();
	struct poop_app_window left;
	struct poop_app_window right;
	poop_app_open(&app, &left, RED);
	poop_app_open(&app, &right, GREEN);
	use_shortcut(KEY_F);
	assert_true(right.is_fullscreen);
	follow(&right);
	expect_all(GREEN);
	use_shortcut(KEY_F);
	assert_false(right.is_fullscreen);
	follow(&right);
	assert_int_equal(color_at(50, 50), RED);
	assert_int_equal(color_at(150, 50), GREEN);
	assert_string_equal(app.keys, "+125 -125 +125 -125 ");
	log_out();
}

// Otherwise, an app could keep the user from everything else.
POOP_TEST(fullscreen_shortcut, edge, ends_what_an_app_has_asked_for) {
	log_in();
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	struct poop_app_window film;
	poop_app_open_fullscreen(&app, &film, RED);
	assert_true(film.is_fullscreen);
	use_shortcut(KEY_F);
	assert_false(film.is_fullscreen);
	expect_size(&film, 96, 96);
	follow(&film);
	assert_int_equal(color_at(50, 50), GREEN);
	log_out();
}

POOP_TEST(fullscreen_shortcut, failure, needs_a_window) {
	log_in();
	use_shortcut(KEY_F);
	expect_all(BLACK);
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	assert_false(film.is_fullscreen);
	use_shortcut(KEY_F);
	assert_true(film.is_fullscreen);
	log_out();
}

POOP_TEST(fullscreen_monitor, normal, is_covered_until_that_ends) {
	log_in();
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	assert_false(poop_windows_cover(stage.windows, monitor));
	poop_app_set_fullscreen(&film, true);
	assert_true(poop_windows_cover(stage.windows, monitor));
	poop_app_set_fullscreen(&film, false);
	assert_false(poop_windows_cover(stage.windows, monitor));
	log_out();
}

POOP_TEST(fullscreen_monitor, edge, others_are_not_covered) {
	log_in();
	const struct wlr_output *other =
		poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	struct poop_app_window film;
	poop_app_open(&app, &film, RED);
	poop_app_set_fullscreen(&film, true);
	assert_int_not_equal(poop_windows_cover(stage.windows, monitor),
		poop_windows_cover(stage.windows, other));
	log_out();
}

POOP_TEST(fullscreen_monitor, failure, a_crash_ends_it) {
	log_in();
	struct poop_app game;
	poop_app_start(&game, stage.display);
	struct poop_app_window window;
	poop_app_open_fullscreen(&game, &window, RED);
	assert_true(poop_windows_cover(stage.windows, monitor));
	poop_app_crash(&game);
	poop_app_stop(&game);
	poop_app_sync(&app);
	assert_false(poop_windows_cover(stage.windows, monitor));
	log_out();
}

// What a game says about its window.
struct wish {
	struct wp_tearing_control_manager_v1 *manager;
	struct wp_tearing_control_v1 *control;
};

static struct wish start_wish(
	struct poop_app *by, const struct poop_app_window *about) {
	struct wish wish;
	wish.manager =
		poop_app_bind(by, &wp_tearing_control_manager_v1_interface, 1);
	wish.control = wp_tearing_control_manager_v1_get_tearing_control(
		wish.manager, about->surface);
	assert_non_null(wish.control);
	return wish;
}

static void end_wish(const struct wish *wish) {
	wp_tearing_control_v1_destroy(wish->control);
	wp_tearing_control_manager_v1_destroy(wish->manager);
}

static void set_wish(
	const struct wish *wish, struct poop_app_window *about, bool tears) {
	uint32_t hint = WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC;
	if (tears)
		hint = WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC;
	wp_tearing_control_v1_set_presentation_hint(wish->control, hint);
	follow(about);
}

POOP_TEST(tearing_wish, normal, the_game_decides) {
	log_in();
	struct poop_app_window game;
	poop_app_open_fullscreen(&app, &game, RED);
	assert_false(poop_windows_tear(stage.windows, monitor));
	struct wish wish = start_wish(&app, &game);
	set_wish(&wish, &game, true);
	assert_true(poop_windows_tear(stage.windows, monitor));
	set_wish(&wish, &game, false);
	assert_false(poop_windows_tear(stage.windows, monitor));
	end_wish(&wish);
	log_out();
}

// Otherwise, a game in a window would make the others tear.
POOP_TEST(tearing_wish, edge, only_what_covers_the_monitor_counts) {
	log_in();
	struct poop_app_window game;
	poop_app_open(&app, &game, RED);
	struct wish wish = start_wish(&app, &game);
	set_wish(&wish, &game, true);
	assert_false(poop_windows_tear(stage.windows, monitor));
	poop_app_set_fullscreen(&game, true);
	assert_true(poop_windows_tear(stage.windows, monitor));
	const struct wlr_output *other =
		poop_stage_add_monitor(&stage, WIDTH, HEIGHT);
	assert_false(poop_windows_tear(stage.windows, other));
	poop_app_set_fullscreen(&game, false);
	assert_false(poop_windows_tear(stage.windows, monitor));
	end_wish(&wish);
	log_out();
}

POOP_TEST(tearing_wish, failure, it_ends_with_the_game) {
	log_in();
	struct poop_app player;
	poop_app_start(&player, stage.display);
	struct poop_app_window game;
	poop_app_open_fullscreen(&player, &game, RED);
	struct wish wish = start_wish(&player, &game);
	set_wish(&wish, &game, true);
	assert_true(poop_windows_tear(stage.windows, monitor));
	poop_app_crash(&player);
	end_wish(&wish);
	poop_app_stop(&player);
	poop_app_sync(&app);
	struct poop_app_window film;
	poop_app_open_fullscreen(&app, &film, GREEN);
	assert_true(poop_windows_cover(stage.windows, monitor));
	assert_false(poop_windows_tear(stage.windows, monitor));
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(fullscreen_app, normal, covers_the_monitor_without_a_border),
		POOP_CASE(fullscreen_app, normal, goes_back_to_its_place),
		POOP_CASE(fullscreen_app, normal, may_start_that_way),
		POOP_CASE(fullscreen_app, normal, knows_that_it_can),
		POOP_CASE(fullscreen_app, edge, can_change_its_mind_before_it_opens),
		POOP_CASE(fullscreen_app, edge, a_small_picture_is_in_the_middle),
		POOP_CASE(fullscreen_app, edge, its_dialog_stays_above),
		POOP_CASE(fullscreen_app, edge, others_open_behind_it),
		POOP_CASE(fullscreen_app, edge, a_dialog_gets_its_size_back),
		POOP_CASE(fullscreen_app, edge, other_monitors_stay_as_they_are),
		POOP_CASE(fullscreen_app, failure, always_gets_an_answer),
		POOP_CASE(fullscreen_app, failure, a_crash_shows_the_others_again),
		POOP_CASE(fullscreen_app, failure, waits_for_a_monitor),
		POOP_CASE(
			fullscreen_choice, normal, covers_the_monitor_that_the_app_names),
		POOP_CASE(fullscreen_choice, edge, a_window_can_open_there),
		POOP_CASE(fullscreen_choice, edge, leaves_the_focus_with_the_user),
		POOP_CASE(fullscreen_choice, edge, only_calls_the_user_who_works_there),
		POOP_CASE(
			fullscreen_choice, failure, comes_back_from_an_unplugged_monitor),
		POOP_CASE(fullscreen_request, normal, only_marks_one_in_the_background),
		POOP_CASE(
			fullscreen_request, edge, a_press_in_another_window_of_the_app),
		POOP_CASE(fullscreen_request, edge, a_shortcut_is_no_press_in_the_app),
		POOP_CASE(fullscreen_request, failure, still_gets_an_answer),
		POOP_CASE(
			fullscreen_shortcut, normal, covers_the_monitor_and_ends_that),
		POOP_CASE(fullscreen_shortcut, edge, ends_what_an_app_has_asked_for),
		POOP_CASE(fullscreen_shortcut, failure, needs_a_window),
		POOP_CASE(fullscreen_monitor, normal, is_covered_until_that_ends),
		POOP_CASE(fullscreen_monitor, edge, others_are_not_covered),
		POOP_CASE(fullscreen_monitor, failure, a_crash_ends_it),
		POOP_CASE(tearing_wish, normal, the_game_decides),
		POOP_CASE(tearing_wish, edge, only_what_covers_the_monitor_counts),
		POOP_CASE(tearing_wish, failure, it_ends_with_the_game),
	};
	return POOP_RUN(cases);
}
