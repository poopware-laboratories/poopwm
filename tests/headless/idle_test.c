// A program such as swayidle, which wants to know when nobody is there, and an
// app that shows a video. The program asks to be told after no time at all, so
// that no test has to wait: it is told that somebody is there, and right after
// that nobody is.
#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>

#include <ext-idle-notify-v1-client-protocol.h>
#include <idle-inhibit-unstable-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { RED = 0xcc2222, GREEN = 0x22cc22 };

// What the program has been told.
struct news {
	struct ext_idle_notification_v1 *source;
	bool is_idle;
	int returns; // how often somebody was there again
};

struct program {
	struct poop_app app;
	struct ext_idle_notifier_v1 *notifier;
	struct news news;
	struct news input_only; // the same, whatever videos want
};

// Something that an app looks for among what the compositor offers.
struct search {
	const struct wl_interface *interface;
	uint32_t version;
	void *found;
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct program program;
static struct poop_app app;
static struct poop_app_window window; // of app
static struct zwp_idle_inhibit_manager_v1 *manager; // of app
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

static void handle_global(void *data, struct wl_registry *registry, uint32_t id,
	const char *interface, uint32_t version) {
	struct search *search = data;
	if (strcmp(interface, search->interface->name) != 0)
		return;
	assert_int_equal(version, search->version);
	search->found =
		wl_registry_bind(registry, id, search->interface, search->version);
}

static void ignore_removal(
	void *data, struct wl_registry *registry, uint32_t id) {
	(void)data;
	(void)registry;
	(void)id;
}

static const struct wl_registry_listener registry_listener = {
	.global = handle_global,
	.global_remove = ignore_removal,
};

static void *take(struct poop_app *by, const struct wl_interface *interface,
	uint32_t version) {
	struct search search = {.interface = interface, .version = version};
	struct wl_registry *registry = wl_display_get_registry(by->display);
	assert_non_null(registry);
	(void)wl_registry_add_listener(registry, &registry_listener, &search);
	poop_app_sync(by);
	wl_registry_destroy(registry);
	assert_non_null(search.found);
	return search.found;
}

static void handle_idled(void *data, struct ext_idle_notification_v1 *source) {
	(void)source;
	struct news *news = data;
	assert_false(news->is_idle);
	news->is_idle = true;
}

static void handle_resumed(
	void *data, struct ext_idle_notification_v1 *source) {
	(void)source;
	struct news *news = data;
	assert_true(news->is_idle);
	news->is_idle = false;
	news->returns++;
}

static const struct ext_idle_notification_v1_listener news_listener = {
	.idled = handle_idled,
	.resumed = handle_resumed,
};

static void listen(struct news *news, struct ext_idle_notification_v1 *source) {
	assert_non_null(source);
	news->source = source;
	(void)ext_idle_notification_v1_add_listener(source, &news_listener, news);
}

static void start_program(void) {
	program = (struct program){0};
	poop_app_start(&program.app, stage.display);
	program.notifier = take(&program.app, &ext_idle_notifier_v1_interface, 2);
	struct wl_seat *seat = program.app.seat;
	listen(&program.news,
		ext_idle_notifier_v1_get_idle_notification(program.notifier, 0, seat));
	listen(&program.input_only,
		ext_idle_notifier_v1_get_input_idle_notification(
			program.notifier, 0, seat));
	poop_app_sync(&program.app);
}

static void stop_program(void) {
	ext_idle_notification_v1_destroy(program.news.source);
	ext_idle_notification_v1_destroy(program.input_only.source);
	ext_idle_notifier_v1_destroy(program.notifier);
	poop_app_stop(&program.app);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	start_program();
	poop_app_start(&app, stage.display);
	manager = take(&app, &zwp_idle_inhibit_manager_v1_interface, 1);
}

static void log_out(void) {
	zwp_idle_inhibit_manager_v1_destroy(manager);
	poop_app_stop(&app);
	stop_program();
	poop_stage_close(&stage);
}

static void press_key(void) { poop_press(0, KEY_A); }

static void release_key(void) { poop_release(0, KEY_A); }

static void move(void) { poop_move_mouse(0, 1, 1); }

static void move_absolutely(void) {
	struct wlr_pointer *mouse = poop_mouse(0);
	struct wlr_pointer_motion_absolute_event event = {
		.pointer = mouse, .x = 0.5, .y = 0.5};
	wl_signal_emit_mutable(&mouse->events.motion_absolute, &event);
}

static void press_button(void) { poop_press_button(0); }

static void release_button(void) { poop_release_button(0); }

static void scroll(void) {
	struct wlr_pointer *mouse = poop_mouse(0);
	struct wlr_pointer_axis_event event = {.pointer = mouse, .delta = 15};
	wl_signal_emit_mutable(&mouse->events.axis, &event);
}

// How often somebody was there because of this.
static int count_returns(void (*act)(void)) {
	int before = program.news.returns;
	act();
	poop_app_sync(&program.app);
	assert_int_equal(program.input_only.returns, program.news.returns);
	assert_true(program.news.is_idle);
	assert_true(program.input_only.is_idle);
	return program.news.returns - before;
}

POOP_TEST(idle, normal, whatever_the_user_does_counts) {
	static const struct {
		const char *name;
		void (*act)(void);
	} actions[] = {
		{"pressing a key", press_key},
		{"releasing a key", release_key},
		{"moving", move},
		{"moving to a place", move_absolutely},
		{"pressing a button", press_button},
		{"releasing a button", release_button},
		{"scrolling", scroll},
	};
	log_in();
	assert_true(program.news.is_idle);
	assert_int_equal(program.news.returns, 0);
	for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); i++)
		if (count_returns(actions[i].act) != 1)
			fail_msg("%s does not count", actions[i].name);
	log_out();
}

static void use_shortcut(void) {
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_L);
	poop_release(0, KEY_LEFTMETA);
}

// No app gets to see its key.
POOP_TEST(idle, edge, a_shortcut_counts_too) {
	log_in();
	assert_int_equal(count_returns(use_shortcut), 4);
	log_out();
}

static void tap_on_the_other_keyboard(void) { poop_tap(1, KEY_A); }

static void do_nothing(void) {}

POOP_TEST(idle, edge, devices_may_come_and_go) {
	log_in();
	poop_plug_keyboard(stage.backend, 1);
	poop_unplug_keyboard(0);
	assert_int_equal(count_returns(do_nothing), 0);
	assert_int_equal(count_returns(tap_on_the_other_keyboard), 2);
	poop_unplug_mouse(0);
	poop_plug_mouse(stage.backend, 0);
	poop_plug_keyboard(stage.backend, 0);
	assert_int_equal(count_returns(move), 1);
	assert_int_equal(count_returns(press_key), 1);
	log_out();
}

POOP_TEST(idle, failure, a_crash_of_the_program_harms_nobody) {
	log_in();
	poop_app_open(&app, &window, RED);
	poop_app_crash(&program.app);
	press_key();
	poop_app_sync(&app);
	assert_string_equal(app.keys, "+30 ");
	stop_program();
	start_program();
	assert_int_equal(count_returns(release_key), 1);
	log_out();
}

// If the memory runs out for something else, the device still counts.
POOP_TEST(idle, failure, a_device_can_arrive_during_a_shortage) {
	log_in();
	int calls = 0;
	int unnoticed = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		poop_unplug_mouse(0);
		calls_until_failure = ++calls;
		poop_plug_mouse(stage.backend, 0);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		int returns = count_returns(move);
		assert_int_in_range(returns, has_worked ? 1 : 0, 1);
		unnoticed += 1 - returns;
	}
	assert_int_in_range(calls, 2, 99);
	assert_int_equal(unnoticed, 1);
	log_out();
}

static struct zwp_idle_inhibitor_v1 *stay_awake(struct wl_surface *surface) {
	struct zwp_idle_inhibitor_v1 *request =
		zwp_idle_inhibit_manager_v1_create_inhibitor(manager, surface);
	assert_non_null(request);
	poop_app_sync(&app);
	return request;
}

// Whether the program believes that somebody is there, although nobody touches
// anything. Input alone tells it the truth.
static bool is_kept_awake(void) {
	poop_app_sync(&app);
	poop_stage_draw(&stage);
	poop_app_sync(&program.app);
	assert_true(program.input_only.is_idle);
	return !program.news.is_idle;
}

POOP_TEST(keep_awake, normal, a_video_keeps_the_screen_on) {
	log_in();
	poop_app_open(&app, &window, RED);
	assert_false(is_kept_awake());
	struct zwp_idle_inhibitor_v1 *request = stay_awake(window.surface);
	assert_true(is_kept_awake());
	press_key();
	assert_true(is_kept_awake());
	zwp_idle_inhibitor_v1_destroy(request);
	poop_app_sync(&app);
	poop_app_sync(&program.app); // nothing has to be drawn for this
	assert_true(program.news.is_idle);
	assert_false(is_kept_awake());
	log_out();
}

POOP_TEST(keep_awake, edge, only_while_it_can_be_seen) {
	log_in();
	poop_app_prepare(&app, &window);
	struct zwp_idle_inhibitor_v1 *request = stay_awake(window.surface);
	assert_false(is_kept_awake());
	poop_app_show(&window);
	poop_app_sync(&app);
	poop_app_draw(&window, window.width, window.height);
	assert_true(is_kept_awake());

	struct poop_app_window dialog;
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 100, 60);
	assert_true(is_kept_awake());
	poop_app_close(&dialog);
	poop_app_open_dialog(&app, &window, &dialog, GREEN, 1000, 1000);
	assert_int_equal(poop_stage_color(&stage, monitor, 3, 3), GREEN);
	assert_false(is_kept_awake());
	poop_app_close(&dialog);
	assert_true(is_kept_awake());

	poop_app_hide(&window);
	assert_false(is_kept_awake());
	zwp_idle_inhibitor_v1_destroy(request);
	log_out();
}

POOP_TEST(keep_awake, edge, one_of_several_is_enough) {
	log_in();
	struct poop_app_window other;
	poop_app_open(&app, &window, RED);
	poop_app_open(&app, &other, GREEN);
	struct zwp_idle_inhibitor_v1 *request = stay_awake(window.surface);
	struct zwp_idle_inhibitor_v1 *second = stay_awake(other.surface);
	zwp_idle_inhibitor_v1_destroy(request);
	assert_true(is_kept_awake());
	poop_app_close(&other);
	assert_false(is_kept_awake());
	zwp_idle_inhibitor_v1_destroy(second);
	log_out();
}

// Otherwise, a laptop in a bag would never lock itself.
POOP_TEST(keep_awake, edge, not_without_a_monitor) {
	log_in();
	poop_app_open(&app, &window, RED);
	struct zwp_idle_inhibitor_v1 *request = stay_awake(window.surface);
	assert_true(is_kept_awake());
	wlr_output_destroy(monitor);
	poop_app_sync(&program.app); // nothing is drawn any more
	assert_true(program.news.is_idle);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	assert_true(is_kept_awake());
	zwp_idle_inhibitor_v1_destroy(request);
	log_out();
}

POOP_TEST(keep_awake, failure, it_ends_with_a_crash) {
	log_in();
	struct poop_app player;
	struct poop_app_window video;
	poop_app_start(&player, stage.display);
	struct zwp_idle_inhibit_manager_v1 *its_manager =
		take(&player, &zwp_idle_inhibit_manager_v1_interface, 1);
	poop_app_open(&player, &video, RED);
	struct zwp_idle_inhibitor_v1 *request =
		zwp_idle_inhibit_manager_v1_create_inhibitor(
			its_manager, video.surface);
	poop_app_sync(&player);
	assert_true(is_kept_awake());
	poop_app_crash(&player);
	poop_app_sync(&program.app);
	assert_true(program.news.is_idle);
	zwp_idle_inhibitor_v1_destroy(request);
	zwp_idle_inhibit_manager_v1_destroy(its_manager);
	poop_app_stop(&player);
	log_out();
}

// The screen may go off then, but nothing worse.
POOP_TEST(keep_awake, failure, a_shortage_ends_at_most_the_app) {
	log_in();
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		struct poop_app player;
		struct poop_app_window video;
		poop_app_start(&player, stage.display);
		struct zwp_idle_inhibit_manager_v1 *its_manager =
			take(&player, &zwp_idle_inhibit_manager_v1_interface, 1);
		poop_app_open(&player, &video, RED);
		struct zwp_idle_inhibitor_v1 *request =
			zwp_idle_inhibit_manager_v1_create_inhibitor(
				its_manager, video.surface);
		calls_until_failure = ++calls;
		poop_app_sync(&player);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		assert_int_equal(is_kept_awake(), has_worked);
		assert_false(app.is_broken);
		zwp_idle_inhibitor_v1_destroy(request);
		zwp_idle_inhibit_manager_v1_destroy(its_manager);
		poop_app_stop(&player);
		assert_false(is_kept_awake());
	}
	assert_int_in_range(calls, 3, 99);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(idle, normal, whatever_the_user_does_counts),
		POOP_CASE(idle, edge, a_shortcut_counts_too),
		POOP_CASE(idle, edge, devices_may_come_and_go),
		POOP_CASE(idle, failure, a_crash_of_the_program_harms_nobody),
		POOP_CASE(idle, failure, a_device_can_arrive_during_a_shortage),
		POOP_CASE(keep_awake, normal, a_video_keeps_the_screen_on),
		POOP_CASE(keep_awake, edge, only_while_it_can_be_seen),
		POOP_CASE(keep_awake, edge, one_of_several_is_enough),
		POOP_CASE(keep_awake, edge, not_without_a_monitor),
		POOP_CASE(keep_awake, failure, it_ends_with_a_crash),
		POOP_CASE(keep_awake, failure, a_shortage_ends_at_most_the_app),
	};
	return POOP_RUN(cases);
}
