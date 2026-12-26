#include "helper.h"

#include "client.h"
#include "poop_test.h"
#include "process.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/x11_socket.h"

#include <wayland-server-core.h>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum { TURN_MS = 1, PATH_SIZE = 256 };

static void join(
	char out[static PATH_SIZE], const char *folder, const char *name) {
	int length = snprintf(out, PATH_SIZE, "%s/%s", folder, name);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
}

// Says that it runs, and doesn't linger for long. Then it becomes the real one.
static const char script_text[] =
	"#!/bin/sh\n"
	"echo $$ >> \"${0%/*}/starts\"\n"
	"for word; do\n"
	"	shift\n"
	"	[ \"$last\" = -terminate ] && word=1\n"
	"	last=$word\n"
	"	set -- \"$@\" \"$word\"\n"
	"done\n"
	"PATH=$REAL_PATH exec Xwayland \"$@\"\n";

static void write_script(const char *folder) {
	char path[PATH_SIZE];
	join(path, folder, "Xwayland");
	FILE *script = fopen(path, "w");
	assert_non_null(script);
	assert_true(fputs(script_text, script) >= 0);
	assert_int_equal(fclose(script), 0);
	assert_int_equal(chmod(path, 0700), 0);
}

static void make_folder(struct poop_helper *helper) {
	int length = snprintf(helper->folder, sizeof(helper->folder),
		"%s/helper-XXXXXX", poop_require_env("XDG_RUNTIME_DIR"));
	assert_int_in_range(length, 1, sizeof(helper->folder) - 1);
	assert_non_null(mkdtemp(helper->folder));
}

static void remove_folder(struct poop_helper *helper) {
	static const char *const names[] = {"Xwayland", "starts"};
	char path[PATH_SIZE];
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		join(path, helper->folder, names[i]);
		(void)unlink(path);
	}
	poop_x11_socket_close(&helper->listener);
	join(path, helper->folder, ".X11-unix");
	assert_int_equal(rmdir(path), 0);
	assert_int_equal(rmdir(helper->folder), 0);
}

void poop_helper_start(
	struct poop_helper *helper, struct wl_display *display, bool has_xwayland) {
	*helper = (struct poop_helper){
		.display = display, .patience_ms = POOP_TIMEOUT_MS};
	make_folder(helper);
	char path[PATH_SIZE];
	join(path, helper->folder, ".X11-unix");
	assert_int_equal(poop_x11_socket_open(path, &helper->listener), POOP_OK);
	int ends[2];
	assert_int_equal(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
	assert_int_equal(fcntl(ends[0], F_SETFD, FD_CLOEXEC), 0);
	helper->client = wl_client_create(display, ends[0]);
	assert_non_null(helper->client);

	char wayland[16];
	char listen_fd[16];
	(void)snprintf(wayland, sizeof(wayland), "%d", ends[1]);
	(void)snprintf(listen_fd, sizeof(listen_fd), "%d", helper->listener.fd);
	if (has_xwayland)
		write_script(helper->folder);
	char *old_path = strdup(poop_require_env("PATH"));
	assert_non_null(old_path);
	assert_int_equal(setenv("REAL_PATH", old_path, 1), 0);
	assert_int_equal(setenv("PATH", helper->folder, 1), 0);
	assert_int_equal(setenv("WAYLAND_SOCKET", wayland, 1), 0);
	assert_int_equal(fcntl(helper->listener.fd, F_SETFD, 0), 0);
	const char *const arguments[] = {
		"--display", helper->listener.name, "--listen-fd", listen_fd, NULL};
	const char *const none[] = {NULL};
	helper->process = poop_process_start("POOPWM_X11_BINARY", arguments, none);
	assert_int_equal(fcntl(helper->listener.fd, F_SETFD, FD_CLOEXEC), 0);
	assert_int_equal(unsetenv("WAYLAND_SOCKET"), 0);
	assert_int_equal(setenv("PATH", old_path, 1), 0);
	free(old_path);
	close(ends[1]);
}

void poop_helper_stop(struct poop_helper *helper) {
	assert_false(poop_helper_has_ended(helper));
	wl_client_destroy(helper->client);
	char said[4096];
	poop_read_text(helper->process.err, said, sizeof(said), false);
	int status = poop_process_finish(&helper->process);
	if (status != 0)
		fail_msg("it ended with status %d, and said: %s", status, said);
	remove_folder(helper);
}

void poop_helper_expect_failure(struct poop_helper *helper, const char *text) {
	assert_true(poop_helper_has_ended(helper));
	char said[1024];
	poop_read_text(helper->process.err, said, sizeof(said), false);
	if (strstr(said, text) == NULL)
		fail_msg("it said: %s", said);
	assert_int_equal(poop_process_finish(&helper->process), EXIT_FAILURE);
	remove_folder(helper);
}

void poop_helper_turn(struct poop_helper *helper, int turn) {
	if (turn >= helper->patience_ms / TURN_MS)
		fail_msg("nothing has happened for %d ms", helper->patience_ms);
	wl_display_flush_clients(helper->display);
	(void)wl_event_loop_dispatch(
		wl_display_get_event_loop(helper->display), TURN_MS);
	wl_display_flush_clients(helper->display);
}

bool poop_helper_has_ended(const struct poop_helper *helper) {
	siginfo_t info = {.si_pid = 0};
	const int options = WEXITED | WNOHANG | WNOWAIT;
	int result = waitid(P_PID, (id_t)helper->process.pid, &info, options);
	return result == 0 && info.si_pid != 0;
}

static int count_starts(const struct poop_helper *helper, pid_t *last) {
	char path[PATH_SIZE];
	join(path, helper->folder, "starts");
	FILE *starts = fopen(path, "r");
	if (starts == NULL)
		return 0;
	int count = 0;
	char line[32];
	while (fgets(line, sizeof(line), starts) != NULL) {
		*last = (pid_t)strtol(line, NULL, 10);
		count++;
	}
	(void)fclose(starts);
	return count;
}

int poop_helper_starts(const struct poop_helper *helper) {
	pid_t last = 0;
	return count_starts(helper, &last);
}

pid_t poop_helper_xwayland(const struct poop_helper *helper) {
	pid_t last = 0;
	(void)count_starts(helper, &last);
	return last;
}

struct connector {
	int fd;
	xcb_connection_t *x11;
	xcb_window_t owner;
	atomic_bool is_done;
};

static void *connect_app(void *data) {
	struct connector *connector = data;
	connector->x11 = xcb_connect_to_fd(connector->fd, NULL);
	// At once, so that it is still as every app finds it.
	xcb_get_selection_owner_reply_t *reply =
		xcb_get_selection_owner_reply(connector->x11,
			xcb_get_selection_owner(connector->x11, XCB_ATOM_PRIMARY), NULL);
	connector->owner = reply != NULL ? reply->owner : XCB_WINDOW_NONE;
	free(reply);
	atomic_store(&connector->is_done, true);
	return NULL;
}

// The server needs the compositor before it answers.
xcb_connection_t *poop_helper_connect(struct poop_helper *helper) {
	struct connector connector = {
		.fd = poop_client_connect(helper->listener.address.sun_path)};
	assert_true(connector.fd >= 0);
	atomic_init(&connector.is_done, false);
	pthread_t thread = 0;
	assert_int_equal(pthread_create(&thread, NULL, connect_app, &connector), 0);
	for (int turn = 0; !atomic_load(&connector.is_done); turn++) {
		(void)poll(NULL, 0, helper->break_ms);
		if (poop_helper_has_ended(helper) || turn > POOP_TIMEOUT_MS / TURN_MS)
			(void)shutdown(connector.fd, SHUT_RDWR);
		(void)wl_event_loop_dispatch(
			wl_display_get_event_loop(helper->display), TURN_MS);
		wl_display_flush_clients(helper->display);
	}
	assert_int_equal(pthread_join(thread, NULL), 0);
	helper->first_owner = connector.owner;
	if (xcb_connection_has_error(connector.x11) == 0)
		return connector.x11;
	xcb_disconnect(connector.x11);
	return NULL;
}
