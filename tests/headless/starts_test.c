// Apps whose windows take so long to open that the user has gone on by then.
#include "app.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "stage.h"
#include "x11.h"

#include "poopwm/platform/windows.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <poopwm-x11-v1-client-protocol.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
	RED = 0xcc2222,
	GREEN = 0x22cc22,
	BLUE = 0x2222cc,
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app terminal;
static struct poop_app other;
static struct poop_app late;
static struct poop_app_window red; // of terminal
static struct poop_app_window green; // of other
static struct poop_app_window blue; // of late
static int calls_until_failure; // of calloc, or 0 for never

// Real processes that do nothing: one that stands for a terminal, a shell that
// it has started, and "sleep", which that has started.
static pid_t terminal_pid;
static pid_t shell_pid;
static pid_t program_pid;
static pid_t late_pid; // of the app, or 0 for our own

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}

// All apps are in this process, so we have to say who they are.
void __real_wl_client_get_credentials(
	struct wl_client *client, pid_t *pid, uid_t *uid, gid_t *gid);
void __wrap_wl_client_get_credentials(
	struct wl_client *client, pid_t *pid, uid_t *uid, gid_t *gid);
void __wrap_wl_client_get_credentials(
	struct wl_client *client, pid_t *pid, uid_t *uid, gid_t *gid) {
	__real_wl_client_get_credentials(client, pid, uid, gid);
	if (client == terminal.client)
		*pid = terminal_pid;
	else if (client == late.client && late_pid != 0)
		*pid = late_pid;
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void start_processes(void) {
	extern char **environ;
	static char script[] = "sh -c 'sleep 60 & echo $$ $!; wait' & wait";
	char *argv[] = {(char *)"sh", (char *)"-c", script, NULL};
	int ends[2];
	assert_int_equal(pipe(ends), 0);
	posix_spawn_file_actions_t actions;
	assert_int_equal(posix_spawn_file_actions_init(&actions), 0);
	assert_int_equal(
		posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO), 0);
	assert_int_equal(posix_spawn_file_actions_addclose(&actions, ends[0]), 0);
	// Otherwise, they would keep that of a failed test open.
	int error = posix_spawn_file_actions_addopen(
		&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
	assert_int_equal(error, 0);
	assert_int_equal(
		posix_spawnp(&terminal_pid, "sh", &actions, NULL, argv, environ), 0);
	(void)posix_spawn_file_actions_destroy(&actions);
	close(ends[1]);
	char text[64] = "";
	FILE *output = fdopen(ends[0], "r");
	assert_non_null(output);
	assert_non_null(fgets(text, sizeof(text), output));
	(void)fclose(output);
	char *rest = NULL;
	shell_pid = (pid_t)strtol(text, &rest, 10);
	program_pid = (pid_t)strtol(rest, NULL, 10);
	assert_true(shell_pid > 1 && program_pid > 1);
}

static void end_processes(void) {
	assert_int_equal(kill(program_pid, SIGKILL), 0);
	assert_int_equal(kill(terminal_pid, SIGKILL), 0);
	(void)kill(shell_pid, SIGKILL); // it may have ended with its program
	assert_int_equal(waitpid(terminal_pid, NULL, 0), terminal_pid);
}

static void sync_apps(void) {
	poop_app_sync(&terminal);
	poop_app_sync(&other);
	if (late.display != NULL)
		poop_app_sync(&late);
}

static void use_shortcut(uint32_t key) {
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, key);
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
}

static uint32_t color_at(int x) {
	return poop_stage_color(&stage, monitor, x, 50);
}

// The terminal is on the first workspace.
static void log_in(void) {
	start_processes();
	late_pid = 0;
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_plug_mouse(stage.backend, 0);
	poop_app_start(&terminal, stage.display);
	poop_app_start(&other, stage.display);
	poop_app_open(&terminal, &red, RED);
	sync_apps();
}

// The user has gone on to another app on the second workspace.
static void go_on(void) {
	use_shortcut(KEY_2);
	poop_app_open(&other, &green, GREEN);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
}

static void log_out(void) {
	if (late.display != NULL)
		poop_app_stop(&late);
	poop_app_stop(&other);
	poop_app_stop(&terminal);
	poop_stage_close(&stage);
	end_processes();
}

static void start(const char *program, char token[static POOP_TOKEN_SIZE]) {
	const char *text = poop_windows_note_start(stage.windows, program);
	assert_non_null(text);
	(void)snprintf(token, POOP_TOKEN_SIZE, "%s", text);
}

// That the late window is on the first workspace, and nobody has disturbed the
// user.
static void expect_there(void) {
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
	assert_null(late.focused);
	assert_int_equal(color_at(50), GREEN);
	assert_int_equal(color_at(150), GREEN);
	assert_int_equal(blue.width, 96); // from the start
	assert_int_equal(blue.configures, 1);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(150), BLUE);
	assert_ptr_equal(late.focused, blue.surface);
}

// That it is where the user is, and has the focus.
static void expect_here(void) {
	sync_apps();
	assert_ptr_equal(late.focused, blue.surface);
	assert_int_equal(color_at(150), BLUE);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(150), RED);
}

POOP_TEST(start_place, normal, a_window_opens_where_its_app_was_started) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	go_on();
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	expect_there();
	log_out();
}

// Such as one that a click on a link has started.
POOP_TEST(start_place, normal, an_app_can_start_another_one) {
	log_in();
	poop_tap(0, KEY_A);
	sync_apps();
	char token[POOP_TOKEN_SIZE];
	poop_app_ask_for_token(&terminal, terminal.serial, token);
	go_on();
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	expect_there();
	log_out();
}

POOP_TEST(start_place, edge, its_next_window_opens_where_the_user_is) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	go_on();
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	struct poop_app_window second;
	poop_app_open(&late, &second, RED);
	sync_apps();
	assert_ptr_equal(late.focused, second.surface);
	assert_int_equal(color_at(50), GREEN);
	assert_int_equal(color_at(150), RED);
	log_out();
}

// A shell can pass on the one of its terminal much later.
POOP_TEST(start_place, edge, a_token_counts_once) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	go_on();
	struct poop_app first;
	struct poop_app_window window;
	poop_app_start(&first, stage.display);
	poop_app_open_with_token(&first, &window, RED, token);
	poop_app_sync(&first);
	assert_null(first.focused);
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	poop_app_sync(&first);
	expect_here();
	poop_app_stop(&first);
	log_out();
}

POOP_TEST(start_place, edge, another_monitor_shows_it_with_a_mark) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	(void)poop_stage_add_monitor(&stage, 200, 100);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 300, 50);
	poop_press_button(0);
	poop_release_button(0);
	poop_app_open(&other, &green, GREEN);
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
	assert_int_equal(color_at(150), BLUE);
	uint32_t border = color_at(199);
	assert_true(border >> 16U > 0xc0 && (border & 0xffU) < 0x40);
	log_out();
}

// It has the focus there, so it needs no mark.
POOP_TEST(start_place, failure, without_its_monitor_it_opens_here) {
	log_in();
	struct wlr_output *second = poop_stage_add_monitor(&stage, 200, 100);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 300, 50);
	poop_press_button(0);
	poop_release_button(0);
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	wlr_output_destroy(second);
	go_on();
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	expect_here();
	log_out();
}

POOP_TEST(start_place, failure, without_a_known_token_it_opens_here) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("app", token);
	go_on();
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, token);
	assert_null(late.focused);
	poop_app_stop(&late);
	poop_app_start(&late, stage.display);
	poop_app_open_with_token(&late, &blue, BLUE, "worthless");
	expect_here();
	log_out();
}

// The app is started by a shell inside of the terminal.
POOP_TEST(start_trace, normal, a_command_opens_where_its_terminal_is) {
	log_in();
	go_on();
	late_pid = program_pid;
	poop_app_start(&late, stage.display);
	poop_app_open(&late, &blue, BLUE);
	expect_there();
	log_out();
}

static void open_x11(struct poop_x11 *x11, struct poop_x11_window *window,
	uint32_t color, pid_t process) {
	poop_x11_prepare(x11, window, color);
	poopwm_x11_window_v1_set_process(window->window, (uint32_t)process);
	poop_x11_ask(window, 50, 50);
	poop_x11_match(window);
	poop_x11_draw(window);
	sync_apps();
}

// They all share the connection of Xwayland, so that says nothing about them.
POOP_TEST(start_trace, normal, each_x11_app_opens_where_its_terminal_is) {
	log_in();
	go_on();
	struct poop_x11 x11;
	struct poop_x11_window here;
	struct poop_x11_window there;
	poop_x11_start(&x11, stage.display);
	open_x11(&x11, &here, RED, getpid());
	assert_int_equal(color_at(150), RED);
	assert_ptr_equal(x11.focused, here.window);
	open_x11(&x11, &there, BLUE, program_pid);
	assert_int_equal(color_at(50), GREEN);
	assert_int_equal(color_at(150), RED);
	assert_ptr_equal(x11.focused, here.window);
	assert_int_equal(there.width, 96); // from the start
	assert_int_equal(there.places, 1);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(150), BLUE);
	poop_x11_close(&there);
	poop_x11_close(&here);
	poop_x11_stop(&x11);
	log_out();
}

POOP_TEST(start_trace, edge, the_terminal_may_have_moved) {
	log_in();
	go_on();
	use_shortcut(KEY_1);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_3);
	poop_release(0, KEY_LEFTSHIFT);
	poop_tap(0, KEY_2);
	poop_release(0, KEY_LEFTMETA);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
	late_pid = program_pid;
	poop_app_start(&late, stage.display);
	poop_app_open(&late, &blue, BLUE);
	sync_apps();
	assert_null(late.focused);
	use_shortcut(KEY_1);
	assert_int_not_equal(color_at(150), BLUE);
	use_shortcut(KEY_3);
	assert_int_equal(color_at(50), RED);
	assert_int_equal(color_at(150), BLUE);
	log_out();
}

POOP_TEST(start_trace, edge, a_program_needs_no_support_for_tokens) {
	log_in();
	char token[POOP_TOKEN_SIZE];
	start("/usr/bin/sleep", token);
	use_shortcut(KEY_2);
	poop_app_close(&red); // so there is no terminal
	poop_app_open(&other, &green, GREEN);
	late_pid = program_pid;
	poop_app_start(&late, stage.display);
	poop_app_open(&late, &blue, BLUE);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
	assert_int_equal(color_at(150), GREEN);
	// Its shell has the token, too. It was good for one window.
	struct poop_app second;
	struct poop_app_window window;
	poop_app_start(&second, stage.display);
	poop_app_open_with_token(&second, &window, RED, token);
	poop_app_sync(&second);
	assert_ptr_equal(second.focused, window.surface);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(50), BLUE);
	assert_int_equal(color_at(150), BLUE);
	poop_app_stop(&second);
	log_out();
}

// It covers its own workspace instead.
POOP_TEST(start_trace, edge, a_fullscreen_one_does_not_cover_the_user) {
	log_in();
	go_on();
	late_pid = program_pid;
	poop_app_start(&late, stage.display);
	poop_app_open_fullscreen(&late, &blue, BLUE);
	sync_apps();
	assert_ptr_equal(other.focused, green.surface);
	assert_int_equal(color_at(50), GREEN);
	use_shortcut(KEY_1);
	assert_int_equal(color_at(0), BLUE);
	assert_int_equal(color_at(199), BLUE);
	assert_ptr_equal(late.focused, blue.surface);
	log_out();
}

POOP_TEST(start_trace, failure, without_a_trace_it_opens_here) {
	log_in();
	go_on();
	late_pid = program_pid;
	poop_app_start(&late, stage.display);
	poop_app_open(&late, &blue, BLUE);
	assert_null(late.focused);
	poop_app_stop(&late);
	late_pid = 0x7ffffff0; // more than Linux allows
	poop_app_start(&late, stage.display);
	poop_app_open(&late, &blue, BLUE);
	expect_here();
	log_out();
}

// An app that cannot be told its size any more is disconnected, but never the
// one of the user.
POOP_TEST(start_trace, failure, a_shortage_does_not_disturb_the_user) {
	bool has_worked = false;
	int calls = 0;
	while (!has_worked && calls < 1000) {
		log_in();
		go_on();
		late_pid = program_pid;
		poop_app_start(&late, stage.display);
		calls_until_failure = ++calls;
		poop_app_open(&late, &blue, BLUE);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		sync_apps();
		assert_false(other.is_broken);
		assert_true(green.is_active || blue.is_active);
		assert_int_equal(color_at(50), GREEN);
		if (has_worked)
			expect_there();
		log_out();
	}
	assert_int_in_range(calls, 10, 999);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(
			start_place, normal, a_window_opens_where_its_app_was_started),
		POOP_CASE(start_place, normal, an_app_can_start_another_one),
		POOP_CASE(start_place, edge, its_next_window_opens_where_the_user_is),
		POOP_CASE(start_place, edge, a_token_counts_once),
		POOP_CASE(start_place, edge, another_monitor_shows_it_with_a_mark),
		POOP_CASE(start_place, failure, without_its_monitor_it_opens_here),
		POOP_CASE(start_place, failure, without_a_known_token_it_opens_here),
		POOP_CASE(start_trace, normal, a_command_opens_where_its_terminal_is),
		POOP_CASE(
			start_trace, normal, each_x11_app_opens_where_its_terminal_is),
		POOP_CASE(start_trace, edge, the_terminal_may_have_moved),
		POOP_CASE(start_trace, edge, a_program_needs_no_support_for_tokens),
		POOP_CASE(start_trace, edge, a_fullscreen_one_does_not_cover_the_user),
		POOP_CASE(start_trace, failure, without_a_trace_it_opens_here),
		POOP_CASE(start_trace, failure, a_shortage_does_not_disturb_the_user),
	};
	return POOP_RUN(cases);
}
