#include "poopwm/x11/helper.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/spawn.h"
#include "poopwm/x11/access.h"
#include "poopwm/x11/manager.h"

#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wayland-server-core.h>

#include <errno.h>
#include <ext-data-control-v1-client-protocol.h>
#include <fcntl.h>
#include <poll.h>
#include <poopwm-x11-v1-client-protocol.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
	NUMBER_SIZE = 12,
	END_MS = 5000, // how long Xwayland may take to end
	DRAGS_VERSION = 3, // the first one that knows of moving instead of copying
};

// How many seconds Xwayland stays after the last app. Scripts often start one
// short program after another.
#define LINGER_S "10"

struct helper {
	int listen_fd;
	const char *display_name;
	struct wl_event_loop *loop;
	struct wl_event_source *children;
	struct wl_event_source *messages; // of poopwm
	struct wl_event_source *listener; // NULL while Xwayland listens itself
	struct wl_event_source *deadline; // for the end of Xwayland
	struct wl_display *poopwm;
	struct poopwm_x11_v1 *windows;
	struct ext_data_control_manager_v1 *clipboards;
	struct wl_compositor *compositor;
	struct wl_data_device_manager *drags;
	struct wl_seat *seat;
	struct poopwm_x11_server_v1 *server; // only while Xwayland runs
	pid_t xwayland; // or 0
	struct poop_manager *manager; // only while Xwayland answers
	struct wl_event_source *x11; // the same
	bool is_over;
	enum poop_error error;
};

static void end(struct helper *helper, enum poop_error error) {
	helper->is_over = true;
	helper->error = error;
}

// There are two ends of everything. Both are only for us, except that a child
// may keep one.
struct pair {
	int ours;
	int theirs;
};

static bool connect_pair(struct pair *pair) {
	int ends[2] = {-1, -1};
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0)
		return false;
	(void)fcntl(ends[0], F_SETFD, FD_CLOEXEC);
	(void)fcntl(ends[1], F_SETFD, FD_CLOEXEC);
	*pair = (struct pair){.ours = ends[0], .theirs = ends[1]};
	return true;
}

static int spawn_xwayland(struct helper *helper, int wayland, int manager) {
	char wayland_text[NUMBER_SIZE];
	char manager_text[NUMBER_SIZE];
	char listen_text[NUMBER_SIZE];
	(void)snprintf(wayland_text, sizeof(wayland_text), "%d", wayland);
	(void)snprintf(manager_text, sizeof(manager_text), "%d", manager);
	(void)snprintf(listen_text, sizeof(listen_text), "%d", helper->listen_fd);
	char *const arguments[] = {
		(char *)"Xwayland",
		(char *)helper->display_name,
		(char *)"-rootless", // each window for itself
		(char *)"-core", // a crash shall leave a record
		(char *)"-terminate",
		(char *)LINGER_S,
		(char *)"-listenfd",
		listen_text,
		(char *)"-wm",
		manager_text,
		NULL,
	};
	const int keep[] = {wayland, manager, helper->listen_fd};
	if (setenv("WAYLAND_SOCKET", wayland_text, 1) != 0)
		return ENOMEM;
	int error = poop_spawn_program(arguments[0], arguments, keep,
		sizeof(keep) / sizeof(keep[0]), -1, &helper->xwayland);
	(void)unsetenv("WAYLAND_SOCKET");
	return error;
}

static int handle_x11(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	(void)data;
	return 0; // the loop looks at it anyway
}

static void stop_watching(struct wl_event_source **source) {
	if (*source != NULL)
		wl_event_source_remove(*source);
	*source = NULL;
}

static void stop_managing(struct helper *helper) {
	stop_watching(&helper->x11);
	poop_manager_destroy(helper->manager);
	helper->manager = NULL;
}

// Xwayland closes everything when it ends, so there is not long to wait.
static void expect_end(struct helper *helper) {
	stop_managing(helper);
	wl_event_source_timer_update(helper->deadline, END_MS);
}

// Sends everything. poopwm always reads, so this doesn't take long.
static bool flush(struct wl_display *display) {
	while (wl_display_flush(display) < 0) {
		struct pollfd full = {
			.fd = wl_display_get_fd(display), .events = POLLOUT};
		if (errno != EAGAIN || (poll(&full, 1, -1) < 0 && errno != EINTR))
			return false;
	}
	return true;
}

static void manage(struct helper *helper, int fd) {
	// Xwayland needs poopwm to get ready.
	(void)flush(helper->poopwm);
	const struct poop_access access = {
		.loop = helper->loop,
		.poopwm = helper->poopwm,
		.seat = helper->seat,
		.clipboards = helper->clipboards,
		.compositor = helper->compositor,
		.drags = helper->drags,
	};
	helper->manager = poop_manager_create(fd, helper->server, &access);
	if (helper->manager != NULL)
		helper->x11 =
			wl_event_loop_add_fd(helper->loop, poop_manager_fd(helper->manager),
				WL_EVENT_READABLE, handle_x11, helper);
	if (helper->x11 == NULL)
		expect_end(helper);
}

static void start_xwayland(struct helper *helper) {
	struct pair wayland = {-1, -1};
	struct pair manager = {-1, -1};
	int error = ENOMEM;
	if (connect_pair(&wayland) && connect_pair(&manager)) {
		helper->server =
			poopwm_x11_v1_create_server(helper->windows, wayland.ours);
		error = spawn_xwayland(helper, wayland.theirs, manager.theirs);
	}
	const int done[] = {wayland.ours, wayland.theirs, manager.theirs};
	for (size_t i = 0; i < sizeof(done) / sizeof(done[0]); i++)
		if (done[i] >= 0)
			close(done[i]);
	if (error == 0) {
		manage(helper, manager.ours);
		return;
	}
	if (manager.ours >= 0)
		close(manager.ours);
	(void)fprintf(stderr, "poopwm-x11: could not start Xwayland: %s\n",
		strerror(error)); // NOLINT(concurrency-mt-unsafe): one thread
	end(helper, POOP_ERR_XWAYLAND);
}

static int handle_app(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	struct helper *helper = data;
	stop_watching(&helper->listener);
	start_xwayland(helper);
	return 0;
}

static bool listen_for_apps(struct helper *helper) {
	helper->listener = wl_event_loop_add_fd(
		helper->loop, helper->listen_fd, WL_EVENT_READABLE, handle_app, helper);
	return helper->listener != NULL;
}

static int handle_deadline(void *data) {
	const struct helper *helper = data;
	if (helper->xwayland > 0)
		kill(helper->xwayland, SIGKILL);
	return 0;
}

// If poopwm is gone, that says more than what Xwayland thinks about it.
static bool has_poopwm(struct helper *helper) {
	return wl_display_roundtrip(helper->poopwm) >= 0;
}

static int handle_child(int number, void *data) {
	(void)number;
	struct helper *helper = data;
	int status = 0;
	if (helper->xwayland == 0 ||
		waitpid(helper->xwayland, &status, WNOHANG) != helper->xwayland)
		return 0;
	helper->xwayland = 0;
	stop_managing(helper);
	wl_event_source_timer_update(helper->deadline, 0);
	poopwm_x11_server_v1_destroy(helper->server);
	helper->server = NULL;
	if (!has_poopwm(helper))
		return 0; // the loop notices, too
	if (poop_spawn_is_clean_end(status)) {
		if (!listen_for_apps(helper))
			end(helper, POOP_ERR_MEMORY);
		return 0;
	}
	char description[128];
	poop_spawn_describe_end(status, description, sizeof(description));
	(void)fprintf(stderr, "poopwm-x11: Xwayland %s\n", description);
	end(helper, POOP_ERR_XWAYLAND);
	return 0;
}

static int handle_poopwm(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	const struct helper *helper = data;
	// Another event may have led to an answer of poopwm, and with that,
	// everything was read. wl_display_dispatch() would wait for more.
	while (wl_display_prepare_read(helper->poopwm) != 0)
		if (wl_display_dispatch_pending(helper->poopwm) < 0)
			return 0; // run() asks for errors
	(void)wl_display_read_events(helper->poopwm);
	return 0;
}

static void handle_global(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	(void)version;
	struct helper *helper = data;
	if (strcmp(interface, poopwm_x11_v1_interface.name) == 0)
		helper->windows =
			wl_registry_bind(registry, name, &poopwm_x11_v1_interface, 1);
	if (strcmp(interface, ext_data_control_manager_v1_interface.name) == 0)
		helper->clipboards = wl_registry_bind(
			registry, name, &ext_data_control_manager_v1_interface, 1);
	if (strcmp(interface, wl_compositor_interface.name) == 0)
		helper->compositor =
			wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	if (strcmp(interface, wl_data_device_manager_interface.name) == 0)
		helper->drags = wl_registry_bind(
			registry, name, &wl_data_device_manager_interface, DRAGS_VERSION);
	if (strcmp(interface, wl_seat_interface.name) == 0 && helper->seat == NULL)
		helper->seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
}

static void handle_global_remove(
	void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static bool find_poopwm(struct helper *helper) {
	helper->poopwm = wl_display_connect(NULL);
	if (helper->poopwm == NULL)
		return false;
	struct wl_registry *registry = wl_display_get_registry(helper->poopwm);
	if (registry == NULL)
		return false;
	static const struct wl_registry_listener listener = {
		.global = handle_global, .global_remove = handle_global_remove};
	wl_registry_add_listener(registry, &listener, helper);
	(void)wl_display_roundtrip(helper->poopwm);
	wl_registry_destroy(registry);
	return helper->windows != NULL;
}

static bool watch(struct helper *helper) {
	struct wl_event_loop *loop = helper->loop;
	int poopwm = wl_display_get_fd(helper->poopwm);
	helper->deadline = wl_event_loop_add_timer(loop, handle_deadline, helper);
	helper->children =
		wl_event_loop_add_signal(loop, SIGCHLD, handle_child, helper);
	helper->messages = wl_event_loop_add_fd(
		loop, poopwm, WL_EVENT_READABLE, handle_poopwm, helper);
	return listen_for_apps(helper) && helper->deadline != NULL &&
		helper->children != NULL && helper->messages != NULL;
}

static void run(struct helper *helper) {
	while (!helper->is_over) {
		(void)wl_display_dispatch_pending(helper->poopwm);
		if (helper->manager != NULL && !poop_manager_work(helper->manager))
			expect_end(helper);
		if (wl_display_get_error(helper->poopwm) != 0 ||
			!flush(helper->poopwm)) {
			bool is_our_mistake =
				wl_display_get_error(helper->poopwm) == EPROTO;
			end(helper, is_our_mistake ? POOP_ERR_NO_POOPWM : POOP_OK);
			return;
		}
		(void)wl_event_loop_dispatch(helper->loop, -1);
	}
}

enum poop_error poop_helper_run(int listen_fd, const char *display_name) {
	// An app or Xwayland can go away while we write to it.
	(void)signal(SIGPIPE, SIG_IGN);
	struct helper helper = {
		.listen_fd = listen_fd,
		.display_name = display_name,
		.loop = wl_event_loop_create(),
	};
	if (helper.loop == NULL)
		return POOP_ERR_MEMORY;
	if (!find_poopwm(&helper))
		helper.error = POOP_ERR_NO_POOPWM;
	else if (!watch(&helper))
		helper.error = POOP_ERR_MEMORY;
	else
		run(&helper);
	stop_managing(&helper);
	stop_watching(&helper.children);
	stop_watching(&helper.messages);
	stop_watching(&helper.listener);
	stop_watching(&helper.deadline);
	// Without us, poopwm disconnects Xwayland, which then ends.
	if (helper.server != NULL)
		poopwm_x11_server_v1_destroy(helper.server);
	if (helper.windows != NULL)
		poopwm_x11_v1_destroy(helper.windows);
	if (helper.clipboards != NULL)
		ext_data_control_manager_v1_destroy(helper.clipboards);
	if (helper.compositor != NULL)
		wl_compositor_destroy(helper.compositor);
	if (helper.drags != NULL)
		wl_data_device_manager_destroy(helper.drags);
	if (helper.seat != NULL)
		wl_seat_destroy(helper.seat);
	if (helper.poopwm != NULL)
		wl_display_disconnect(helper.poopwm);
	wl_event_loop_destroy(helper.loop);
	return helper.error;
}
