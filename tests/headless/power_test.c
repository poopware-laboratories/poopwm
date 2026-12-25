// A program such as swayidle or wlopm, which switches monitors off and on, and
// an app with a window on one of them.
#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-server-core.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wlr-output-power-management-unstable-v1-client-protocol.h>

enum { RED = 0xcc2222, GREEN = 0x22cc22, MONITORS = 2 };

// A monitor, as the program sees it.
struct control {
	struct zwlr_output_power_v1 *power;
	bool is_on;
	int changes; // how often the program was told
	bool has_failed; // the program can't control it any more
};

struct program {
	struct poop_app app;
	struct zwlr_output_power_manager_v1 *manager;
	struct control controls[MONITORS];
};

static struct poop_stage stage;
static struct wlr_output *monitors[MONITORS];
static struct program program;
static struct poop_app app;
static struct poop_app_window window; // of app, on the first monitor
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

static void handle_mode(
	void *data, struct zwlr_output_power_v1 *power, uint32_t mode) {
	(void)power;
	struct control *control = data;
	control->is_on = mode == ZWLR_OUTPUT_POWER_V1_MODE_ON;
	control->changes++;
}

static void handle_failed(void *data, struct zwlr_output_power_v1 *power) {
	(void)power;
	struct control *control = data;
	control->has_failed = true;
}

static const struct zwlr_output_power_v1_listener control_listener = {
	.mode = handle_mode,
	.failed = handle_failed,
};

// Which of the monitors that the program has heard of.
static void take_control(struct program *by, int which, int monitor) {
	struct control *control = &by->controls[which];
	*control = (struct control){0};
	control->power = zwlr_output_power_manager_v1_get_output_power(
		by->manager, by->app.extras.monitors[monitor]);
	assert_non_null(control->power);
	(void)zwlr_output_power_v1_add_listener(
		control->power, &control_listener, control);
}

static void start_program(struct program *started) {
	*started = (struct program){0};
	poop_app_start(&started->app, stage.display);
	started->manager = poop_app_bind(
		&started->app, &zwlr_output_power_manager_v1_interface, 1);
	for (int i = 0; i < MONITORS; i++)
		take_control(started, i, i);
	poop_app_sync(&started->app);
}

static void stop_program(struct program *stopped) {
	for (int i = 0; i < MONITORS; i++)
		zwlr_output_power_v1_destroy(stopped->controls[i].power);
	zwlr_output_power_manager_v1_destroy(stopped->manager);
	poop_app_stop(&stopped->app);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitors[0] = poop_stage_add_monitor(&stage, 200, 100);
	monitors[1] = poop_stage_add_monitor(&stage, 60, 40);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_move_mouse_home(0);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, RED);
	poop_app_sync(&app);
	start_program(&program);
}

static void log_out(void) {
	stop_program(&program);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void ask(int which, bool on) {
	zwlr_output_power_v1_set_mode(program.controls[which].power,
		on ? ZWLR_OUTPUT_POWER_V1_MODE_ON : ZWLR_OUTPUT_POWER_V1_MODE_OFF);
	poop_app_sync(&program.app);
}

// Whether these are on, and the program knows it.
static void check(bool first, bool second) {
	poop_app_sync(&program.app);
	assert_int_equal(monitors[0]->enabled, first);
	assert_int_equal(monitors[1]->enabled, second);
	assert_int_equal(program.controls[0].is_on, first);
	assert_int_equal(program.controls[1].is_on, second);
}

static void make_dark(void) {
	ask(0, false);
	ask(1, false);
	check(false, false);
}

// A monitor that does nothing any more.
static bool refuse(
	struct wlr_output *output, const struct wlr_output_state *state) {
	(void)output;
	(void)state;
	return false;
}

struct refusal {
	struct wlr_output *monitor;
	const struct wlr_output_impl *original;
	struct wlr_output_impl changed;
};

static void start_refusal(struct refusal *refusal, struct wlr_output *monitor) {
	refusal->monitor = monitor;
	refusal->original = monitor->impl;
	refusal->changed = *monitor->impl;
	refusal->changed.test = refuse;
	refusal->changed.commit = refuse;
	monitor->impl = &refusal->changed;
}

static void end_refusal(const struct refusal *refusal) {
	refusal->monitor->impl = refusal->original;
}

POOP_TEST(switch_off, normal, a_program_does_it_for_each_monitor) {
	log_in();
	check(true, true);
	ask(0, false);
	check(false, true);
	ask(1, false);
	check(false, false);
	ask(0, true);
	check(true, false);
	poop_stage_draw(&stage);
	assert_int_equal(poop_stage_color(&stage, monitors[0], 50, 50), RED);

	// Nothing happens if it is on already.
	int changes = program.controls[0].changes;
	ask(0, true);
	assert_int_equal(program.controls[0].changes, changes);
	log_out();
}

POOP_TEST(switch_off, edge, windows_stay_on_their_monitor) {
	log_in();
	int configures = window.configures;
	ask(0, false);
	check(false, true);
	poop_app_sync(&app);
	assert_int_equal(window.configures, configures);
	struct poop_app_window other;
	poop_app_open(&app, &other, GREEN);
	poop_app_sync(&app);
	poop_app_draw(&window, window.width, window.height);
	poop_stage_draw(&stage);
	ask(0, true);
	poop_stage_draw(&stage);
	assert_int_equal(poop_stage_color(&stage, monitors[0], 50, 50), RED);
	assert_int_equal(poop_stage_color(&stage, monitors[0], 150, 50), GREEN);
	log_out();
}

POOP_TEST(switch_off, failure, another_program_can_go_on_after_a_crash) {
	log_in();
	ask(0, false);
	check(false, true);
	struct program second;
	start_program(&second);
	assert_true(second.controls[0].has_failed); // one at a time
	stop_program(&second);
	poop_app_crash(&program.app);
	poop_app_sync(&app);
	stop_program(&program);
	start_program(&program);
	check(false, true);
	ask(0, true);
	check(true, true);
	log_out();
}

POOP_TEST(switch_off, failure, a_monitor_refuses) {
	log_in();
	struct refusal refusal;
	start_refusal(&refusal, monitors[0]);
	ask(0, false);
	check(true, true);
	end_refusal(&refusal);
	ask(0, false);
	check(false, true);
	start_refusal(&refusal, monitors[0]);
	ask(0, true);
	check(false, true);
	end_refusal(&refusal);
	ask(0, true);
	check(true, true);
	log_out();
}

POOP_TEST(switch_off, failure, the_monitor_goes_meanwhile) {
	log_in();
	ask(0, false);
	check(false, true);
	wlr_output_destroy(monitors[0]);
	poop_app_sync(&program.app);
	assert_true(program.controls[0].has_failed);
	ask(0, true); // before the program has noticed
	assert_false(program.app.is_broken);

	monitors[0] = poop_stage_add_monitor(&stage, 200, 100);
	poop_app_sync(&program.app);
	zwlr_output_power_v1_destroy(program.controls[0].power);
	take_control(&program, 0, MONITORS);
	check(true, true);
	ask(0, false);
	check(false, true);
	log_out();
}

POOP_TEST(switch_off, failure, a_shortage_ends_at_most_the_program) {
	log_in();
	stop_program(&program);
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		poop_app_start(&program.app, stage.display);
		program.manager = poop_app_bind(
			&program.app, &zwlr_output_power_manager_v1_interface, 1);
		for (int i = 0; i < MONITORS; i++)
			take_control(&program, i, i);
		calls_until_failure = ++calls;
		ask(0, false);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		if (!has_worked)
			stop_program(&program);
		assert_false(app.is_broken);
	}
	assert_int_in_range(calls, 2, 99);
	check(false, true);
	log_out();
}

static void press_key(void) { poop_press(0, KEY_A); }

static void release_key(void) { poop_release(0, KEY_A); }

static void press_shortcut(void) {
	poop_press(0, KEY_LEFTMETA);
	poop_release(0, KEY_LEFTMETA);
}

static void press_button(void) { poop_press_button(0); }

static void release_button(void) { poop_release_button(0); }

static void move(void) { poop_move_mouse(0, 1, 1); }

static void scroll(void) {
	struct wlr_pointer *mouse = poop_mouse(0);
	struct wlr_pointer_axis_event event = {.pointer = mouse, .delta = 15};
	wl_signal_emit_mutable(&mouse->events.axis, &event);
}

// The program that switched them off isn't asked. It learns that they are on.
POOP_TEST(wake_up, normal, a_key_or_a_click_lights_all_monitors) {
	void (*const actions[])(void) = {press_key, press_shortcut, press_button};
	log_in();
	for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); i++) {
		make_dark();
		actions[i]();
		check(true, true);
	}
	release_key();
	release_button();
	poop_stage_draw(&stage);
	assert_int_equal(poop_stage_color(&stage, monitors[0], 50, 50), RED);
	log_out();
}

// Somebody has to be able to switch them off with a key, and a table may shake.
POOP_TEST(wake_up, edge, letting_go_and_moving_do_not) {
	log_in();
	press_key();
	press_button();
	make_dark();
	release_key();
	release_button();
	move();
	scroll();
	check(false, false);
	press_key();
	check(true, true);
	release_key();
	log_out();
}

POOP_TEST(wake_up, edge, a_single_dark_monitor_stays_dark) {
	log_in();
	ask(1, false);
	press_key();
	press_button();
	check(true, false);
	release_key();
	release_button();
	ask(0, false);
	press_key();
	check(true, true);
	release_key();
	log_out();
}

POOP_TEST(wake_up, failure, the_program_has_crashed) {
	log_in();
	make_dark();
	poop_app_crash(&program.app);
	poop_app_sync(&app);
	stop_program(&program);
	press_key();
	start_program(&program);
	check(true, true);
	release_key();
	log_out();
}

POOP_TEST(wake_up, failure, a_monitor_refuses) {
	log_in();
	make_dark();
	struct refusal refusals[MONITORS];
	start_refusal(&refusals[0], monitors[0]);
	start_refusal(&refusals[1], monitors[1]);
	press_key();
	release_key();
	check(false, false);
	end_refusal(&refusals[1]);
	press_key();
	release_key();
	check(false, true);
	end_refusal(&refusals[0]);
	ask(0, true);
	check(true, true);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(switch_off, normal, a_program_does_it_for_each_monitor),
		POOP_CASE(switch_off, edge, windows_stay_on_their_monitor),
		POOP_CASE(switch_off, failure, another_program_can_go_on_after_a_crash),
		POOP_CASE(switch_off, failure, a_monitor_refuses),
		POOP_CASE(switch_off, failure, the_monitor_goes_meanwhile),
		POOP_CASE(switch_off, failure, a_shortage_ends_at_most_the_program),
		POOP_CASE(wake_up, normal, a_key_or_a_click_lights_all_monitors),
		POOP_CASE(wake_up, edge, letting_go_and_moving_do_not),
		POOP_CASE(wake_up, edge, a_single_dark_monitor_stays_dark),
		POOP_CASE(wake_up, failure, the_program_has_crashed),
		POOP_CASE(wake_up, failure, a_monitor_refuses),
	};
	return POOP_RUN(cases);
}
