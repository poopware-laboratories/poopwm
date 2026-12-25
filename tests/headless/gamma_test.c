// A program such as gammastep, which makes the colors of a monitor warmer. The
// monitors here can't do that, so the first one pretends to. For each of red,
// green and blue, it takes a table that says how bright each of LEVELS steps
// is.
#include "app.h"
#include "poop_test.h"
#include "stage.h"

#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/color.h>
#include <wlr/types/wlr_output.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <wlr-gamma-control-unstable-v1-client-protocol.h>

enum { LEVELS = 4, ENTRIES = 3 * LEVELS };

static const uint16_t evening[ENTRIES] = {
	0, 21845, 43690, 65535, 0, 20000, 40000, 60000, 0, 15000, 30000, 45000};
static const uint16_t night[ENTRIES] = {
	0, 21845, 43690, 65535, 0, 15000, 30000, 45000, 0, 5000, 10000, 15000};

// The part of a change that is about them.
static const uint32_t colors = WLR_OUTPUT_STATE_COLOR_TRANSFORM;

// A monitor, as the program sees it.
struct control {
	struct zwlr_gamma_control_v1 *gamma;
	uint32_t levels; // 0 if the program wasn't told
	bool has_failed; // the program can't control it, or not any more
};

struct program {
	struct poop_app app;
	struct zwlr_gamma_control_manager_v1 *manager;
	struct control control; // of the first monitor
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static const struct wlr_output_impl *original; // what monitor really does
static struct wlr_output_impl pretended;
static uint16_t shown[ENTRIES]; // the table of monitor
static bool has_table; // or monitor shows colors as they are
static struct program program;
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

static size_t count_levels(struct wlr_output *output) {
	(void)output;
	return LEVELS;
}

// The rest of the change, for the real monitor. That one insists on being
// itself.
static bool pass_on(struct wlr_output *output,
	const struct wlr_output_state *state,
	bool (*function)(struct wlr_output *, const struct wlr_output_state *)) {
	struct wlr_output_state rest = *state;
	rest.committed &= ~colors;
	output->impl = original;
	bool has_worked = function(output, &rest);
	output->impl = &pretended;
	return has_worked;
}

static bool test(
	struct wlr_output *output, const struct wlr_output_state *state) {
	return pass_on(output, state, original->test);
}

static bool commit(
	struct wlr_output *output, const struct wlr_output_state *state) {
	if (!pass_on(output, state, original->commit))
		return false;
	if ((state->committed & colors) == 0)
		return true;
	has_table = state->color_transform != NULL;
	if (!has_table)
		return true;
	assert_int_equal(
		state->color_transform->type, WLR_COLOR_TRANSFORM_LUT_3X1D);
	const struct wlr_color_transform_lut_3x1d *table =
		wlr_color_transform_lut_3x1d_from_base(state->color_transform);
	assert_int_equal(table->dim, LEVELS);
	for (int i = 0; i < ENTRIES; i++)
		shown[i] = table->lut_3x1d[i];
	return true;
}

static void handle_size(
	void *data, struct zwlr_gamma_control_v1 *gamma, uint32_t size) {
	(void)gamma;
	struct control *control = data;
	control->levels = size;
}

static void handle_failed(void *data, struct zwlr_gamma_control_v1 *gamma) {
	(void)gamma;
	struct control *control = data;
	control->has_failed = true;
}

static const struct zwlr_gamma_control_v1_listener control_listener = {
	.gamma_size = handle_size,
	.failed = handle_failed,
};

static void take_control(
	struct program *by, struct control *control, int which) {
	*control = (struct control){0};
	control->gamma = zwlr_gamma_control_manager_v1_get_gamma_control(
		by->manager, by->app.extras.monitors[which]);
	assert_non_null(control->gamma);
	(void)zwlr_gamma_control_v1_add_listener(
		control->gamma, &control_listener, control);
	poop_app_sync(&by->app);
}

static void start_program(struct program *started) {
	*started = (struct program){0};
	poop_app_start(&started->app, stage.display);
	started->manager = poop_app_bind(
		&started->app, &zwlr_gamma_control_manager_v1_interface, 1);
	take_control(started, &started->control, 0);
}

static void stop_program(struct program *stopped) {
	zwlr_gamma_control_v1_destroy(stopped->control.gamma);
	zwlr_gamma_control_manager_v1_destroy(stopped->manager);
	poop_app_stop(&stopped->app);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	original = monitor->impl;
	pretended = *original;
	pretended.get_gamma_size = count_levels;
	pretended.test = test;
	pretended.commit = commit;
	monitor->impl = &pretended;
	has_table = false;
	start_program(&program);
}

static void log_out(void) {
	stop_program(&program);
	monitor->impl = original;
	poop_stage_close(&stage);
}

static void send_table(
	struct program *by, const uint16_t *table, size_t entries) {
	FILE *file = tmpfile();
	assert_non_null(file);
	assert_int_equal(fwrite(table, sizeof(*table), entries, file), entries);
	assert_int_equal(fflush(file), 0);
	zwlr_gamma_control_v1_set_gamma(by->control.gamma, fileno(file));
	poop_app_sync(&by->app);
	(void)fclose(file);
}

static void ask(struct program *by, const uint16_t *table, size_t entries) {
	send_table(by, table, entries);
	poop_stage_draw(&stage);
}

static void check_colors(const uint16_t *table) {
	assert_true(has_table);
	assert_memory_equal(shown, table, sizeof(shown));
}

static void check_normal(void) {
	poop_stage_draw(&stage);
	assert_false(has_table);
}

// In steps, so that nobody notices.
POOP_TEST(night_colors, normal, a_program_makes_them_warmer) {
	log_in();
	assert_int_equal(program.control.levels, LEVELS);
	check_normal();
	ask(&program, evening, ENTRIES);
	check_colors(evening);
	ask(&program, night, ENTRIES);
	check_colors(night);
	assert_false(program.control.has_failed);

	// They end with the program.
	stop_program(&program);
	check_normal();
	start_program(&program);
	log_out();
}

static void switch_monitor(bool on) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, on);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
}

POOP_TEST(night_colors, edge, the_monitor_was_off_for_a_while) {
	log_in();
	ask(&program, evening, ENTRIES);
	switch_monitor(false);
	switch_monitor(true);
	poop_stage_draw(&stage);
	check_colors(evening);
	switch_monitor(false);
	ask(&program, night, ENTRIES); // it gets late meanwhile
	assert_false(program.control.has_failed);
	switch_monitor(true);
	poop_stage_draw(&stage);
	check_colors(night);
	log_out();
}

POOP_TEST(night_colors, edge, one_program_at_a_time) {
	log_in();
	ask(&program, evening, ENTRIES);
	struct program second;
	start_program(&second);
	assert_true(second.control.has_failed);
	ask(&second, night, ENTRIES); // before it has noticed
	assert_false(second.app.is_broken);
	check_colors(evening);
	stop_program(&second);
	check_colors(evening);
	stop_program(&program);
	start_program(&program);
	assert_false(program.control.has_failed);
	ask(&program, night, ENTRIES);
	check_colors(night);
	log_out();
}

// This also goes for all monitors of a window in another desktop.
POOP_TEST(night_colors, failure, a_monitor_can_not_do_it) {
	log_in();
	(void)poop_stage_add_monitor(&stage, 60, 40);
	poop_app_sync(&program.app);
	struct control other;
	take_control(&program, &other, 1);
	assert_true(other.has_failed);
	assert_int_equal(other.levels, 0);
	zwlr_gamma_control_v1_destroy(other.gamma);
	ask(&program, evening, ENTRIES);
	check_colors(evening);
	log_out();
}

// Nobody has to look at red windows for the rest of the day.
POOP_TEST(night_colors, failure, they_end_with_a_crash) {
	log_in();
	ask(&program, night, ENTRIES);
	check_colors(night);
	poop_app_crash(&program.app);
	check_normal();
	stop_program(&program);
	start_program(&program);
	ask(&program, evening, ENTRIES);
	check_colors(evening);
	log_out();
}

POOP_TEST(night_colors, failure, half_a_table_ends_only_the_program) {
	log_in();
	struct poop_app app;
	poop_app_start(&app, stage.display);
	ask(&program, night, ENTRIES);
	check_colors(night);
	ask(&program, evening, ENTRIES / 2);
	assert_true(program.app.is_broken);
	check_normal();
	poop_app_sync(&app);
	assert_false(app.is_broken);
	poop_app_stop(&app);
	stop_program(&program);
	start_program(&program);
	log_out();
}

POOP_TEST(night_colors, failure, a_shortage_ends_at_most_the_program) {
	log_in();
	struct poop_app app;
	poop_app_start(&app, stage.display);
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		zwlr_gamma_control_v1_destroy(program.control.gamma);
		program.control.gamma = NULL;
		calls_until_failure = ++calls;
		take_control(&program, &program.control, 0);
		send_table(&program, evening, ENTRIES);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		poop_app_sync(&app);
		assert_false(app.is_broken);
		if (!has_worked) {
			check_normal();
			stop_program(&program);
			start_program(&program);
		}
	}
	assert_int_in_range(calls, 2, 99);
	poop_stage_draw(&stage);
	check_colors(evening);
	poop_app_stop(&app);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(night_colors, normal, a_program_makes_them_warmer),
		POOP_CASE(night_colors, edge, the_monitor_was_off_for_a_while),
		POOP_CASE(night_colors, edge, one_program_at_a_time),
		POOP_CASE(night_colors, failure, a_monitor_can_not_do_it),
		POOP_CASE(night_colors, failure, they_end_with_a_crash),
		POOP_CASE(night_colors, failure, half_a_table_ends_only_the_program),
		POOP_CASE(night_colors, failure, a_shortage_ends_at_most_the_program),
	};
	return POOP_RUN(cases);
}
