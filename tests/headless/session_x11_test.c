// X11 apps in a session of poopwm-session.
#include "client.h"
#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "session.h"
#include "x11_home.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

static struct poop_x11_home home;
static char fake[256]; // the compositor

// Its compositor asks for an app as soon as it is ready.
static struct poop_process log_in(void) {
	poop_process_stop_all();
	poop_services_prepare_log();
	char app[512];
	(void)snprintf(
		app, sizeof(app), "%s|app|run", poop_require_env("FAKE_SERVICE"));
	setenv("FAKE_LAUNCH", app, 1);
	setenv("FAKE_COMPOSITOR", home.compositor, 1);
	struct poop_process session = poop_start_alone("launch");
	setenv("FAKE_COMPOSITOR", fake, 1);
	unsetenv("FAKE_LAUNCH");
	return session;
}

static void clean_up(void) {
	assert_false(poop_x11_home_answers(&home, "X0"));
	poop_x11_home_destroy(&home);
	poop_services_forget_log();
}

static void log_out(const struct poop_process *session, const char *text) {
	poop_log_out(session, text);
	clean_up();
}

// Whatever ended has ended as it should, so nobody may complain.
static void log_out_quietly(const struct poop_process *session) {
	assert_int_equal(kill(session->pid, SIGTERM), 0);
	char said[4096];
	poop_read_text(session->err, said, sizeof(said), false);
	assert_int_equal(poop_process_finish(session), 0);
	if (strstr(said, "poopwm-x11") != NULL)
		fail_msg("it said: %s", said);
	clean_up();
}

static void expect_app(const char *part) {
	assert_true(poop_services_wait_for("app start ", 1));
	char line[512];
	poop_services_read("app start ", line, sizeof(line));
	if (strstr(line, part) == NULL)
		fail_msg("\"%s\" is missing in: %s", part, line);
}

POOP_TEST(session_x11, normal, apps_find_the_display) {
	poop_x11_home_create(&home, fake);
	struct poop_process session = log_in();
	expect_app(" display=wayland-0 x11=:0 ");
	assert_true(poop_services_wait_for("helper start ", 1));
	char line[256];
	poop_services_read("helper start ", line, sizeof(line));
	assert_non_null(strstr(line, " --display :0 "));
	assert_non_null(strstr(line, " for=wayland-0 "));
	assert_true(poop_x11_home_answers(&home, "X0"));
	log_out_quietly(&session);
}

// Otherwise, they would lose what they have not saved.
POOP_TEST(session_x11, edge, the_helper_outlives_the_apps) {
	poop_x11_home_create(&home, fake);
	struct poop_process session = log_in();
	assert_true(poop_services_wait_for("app start ", 1));
	assert_true(poop_services_wait_for("helper start ", 1));
	poop_log_out(&session, "");
	int app = poop_services_line("app end\n");
	int compositor = poop_services_line("ended\n");
	int helper = poop_services_line("helper end\n");
	assert_int_in_range(app, 1, compositor - 1);
	assert_int_in_range(compositor, 1, helper - 1);
	clean_up();
}

POOP_TEST(session_x11, edge, works_after_a_crash_of_poopwm) {
	poop_x11_home_create(&home, fake);
	struct poop_process session = log_in();
	assert_true(poop_services_wait_for("helper start ", 1));
	pid_t helper = poop_services_read_pid("helper start ");
	assert_int_equal(kill(poop_services_read_pid("ready "), SIGKILL), 0);
	assert_true(poop_services_wait_for("ready ", 2));
	assert_int_equal(kill(helper, SIGTERM), 0); // as if it had noticed
	assert_true(poop_services_wait_for("helper start ", 2));
	char line[256];
	poop_services_read_last("helper start ", line, sizeof(line));
	assert_non_null(strstr(line, " --display :0 "));
	assert_true(poop_x11_home_answers(&home, "X0"));
	log_out_quietly(&session);
}

// A variable can stay behind, for example in a terminal multiplexer.
POOP_TEST(session_x11, edge, our_own_name_is_no_other_session) {
	poop_x11_home_create(&home, fake);
	static const char *const without[] = {"WAYLAND_DISPLAY", NULL};
	setenv("DISPLAY", ":0", 1);
	poop_prepare_fake("run");
	struct poop_process session = poop_start_session(home.compositor, without);
	poop_wait_for_starts(&session, 1);
	poop_expect_logged(" X11=(unset) ");
	poop_log_out(&session, "");
	setenv("DISPLAY", ":7", 1);
	poop_prepare_fake("run");
	session = poop_start_session(home.compositor, without);
	unsetenv("DISPLAY");
	poop_wait_for_starts(&session, 1);
	poop_expect_logged(" X11=:7 ");
	poop_services_prepare_log();
	log_out(&session, "");
}

POOP_TEST(session_x11, failure, says_what_is_missing) {
	poop_x11_home_create(&home, fake);
	poop_x11_home_forget(&home, "Xwayland");
	struct poop_process session = log_in();
	expect_app(" display=wayland-0 x11=(unset) ");
	assert_int_equal(poop_services_count("helper start "), 0);
	log_out(&session, "X11 apps will not start: Xwayland is not installed");
}

POOP_TEST(session_x11, failure, a_crashed_helper_starts_again) {
	poop_x11_home_create(&home, fake);
	struct poop_process session = log_in();
	assert_true(poop_services_wait_for("helper start ", 1));
	pid_t helper = poop_services_read_pid("helper start ");
	assert_int_equal(kill(helper, SIGKILL), 0);
	assert_true(poop_services_wait_for("helper start ", 2));
	log_out(&session, "poopwm-x11 was ended by signal 9 (Killed); starting it");
}

// As soon as the display is there. Then it waits for Xwayland.
static xcb_connection_t *connect_app(const char *display) {
	int fd = -1;
	for (int waited = 0; fd < 0 && waited < POOP_TIMEOUT_MS; waited += 5) {
		fd = poop_client_connect(display);
		if (fd < 0)
			poll(NULL, 0, 5);
	}
	assert_true(fd >= 0);
	return xcb_connect_to_fd(fd, NULL);
}

// The window that a window manager has to show.
static xcb_window_t find_window_manager(xcb_connection_t *app) {
	static const char name[] = "_NET_SUPPORTING_WM_CHECK";
	xcb_intern_atom_reply_t *atom = xcb_intern_atom_reply(
		app, xcb_intern_atom(app, 0, sizeof(name) - 1, name), NULL);
	assert_non_null(atom);
	xcb_window_t root = xcb_setup_roots_iterator(xcb_get_setup(app)).data->root;
	xcb_get_property_reply_t *reply = xcb_get_property_reply(app,
		xcb_get_property(app, 0, root, atom->atom, XCB_ATOM_WINDOW, 0, 1),
		NULL);
	free(atom);
	assert_non_null(reply);
	xcb_window_t window = XCB_WINDOW_NONE;
	if (xcb_get_property_value_length(reply) == sizeof(window))
		memcpy(&window, xcb_get_property_value(reply), sizeof(window));
	free(reply);
	return window;
}

// This time with the real programs, which have to find each other.
POOP_TEST(session_x11, normal, an_app_meets_the_window_manager) {
	poop_process_stop_all();
	struct sockaddr_un folder = poop_socket_address("real");
	struct sockaddr_un sockets = poop_socket_address("real/.X11-unix");
	struct sockaddr_un display = poop_socket_address("real/.X11-unix/X0");
	assert_int_equal(mkdir(folder.sun_path, S_IRWXU), 0);
	char nowhere[256];
	(void)snprintf(
		nowhere, sizeof(nowhere), "%s", poop_require_env("POOPWM_X11_SOCKETS"));
	setenv("POOPWM_X11_SOCKETS", sockets.sun_path, 1);
	const char *const arguments[] = {
		"--compositor", poop_require_env("POOPWM_BINARY"), NULL};
	static const char *const without[] = {"WAYLAND_DISPLAY", "DISPLAY", NULL};
	struct poop_process session =
		poop_process_start("POOPWM_SESSION_BINARY", arguments, without);
	setenv("POOPWM_X11_SOCKETS", nowhere, 1);
	xcb_connection_t *app = connect_app(display.sun_path);
	assert_int_equal(xcb_connection_has_error(app), 0);
	assert_int_not_equal(find_window_manager(app), XCB_WINDOW_NONE);
	poop_log_out(&session, "");
	free(xcb_wait_for_event(app));
	assert_int_not_equal(xcb_connection_has_error(app), 0);
	xcb_disconnect(app);
	assert_int_equal(access(display.sun_path, F_OK), -1);
	assert_int_equal(rmdir(sockets.sun_path), 0);
	assert_int_equal(rmdir(folder.sun_path), 0);
}

int main(void) {
	if (!poop_session_tests_begin())
		return EXIT_FAILURE;
	(void)snprintf(
		fake, sizeof(fake), "%s", poop_require_env("FAKE_COMPOSITOR"));
	const struct CMUnitTest cases[] = {
		POOP_CASE(session_x11, normal, apps_find_the_display),
		POOP_CASE(session_x11, normal, an_app_meets_the_window_manager),
		POOP_CASE(session_x11, edge, the_helper_outlives_the_apps),
		POOP_CASE(session_x11, edge, works_after_a_crash_of_poopwm),
		POOP_CASE(session_x11, edge, our_own_name_is_no_other_session),
		POOP_CASE(session_x11, failure, says_what_is_missing),
		POOP_CASE(session_x11, failure, a_crashed_helper_starts_again),
	};
	int failed = POOP_RUN(cases);
	poop_session_tests_end();
	return failed;
}
