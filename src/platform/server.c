#include "poopwm/platform/server.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/core/sync.h"
#include "poopwm/platform/capture.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/decorations.h"
#include "poopwm/platform/gamma.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/launcher.h"
#include "poopwm/platform/monitor.h"
#include "poopwm/platform/sandbox.h"
#include "poopwm/platform/surfaces.h"
#include "poopwm/platform/windows.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/config.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_fixes.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/util/log.h>

#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

enum {
	BACKLOG = 128, // as in libwayland
	FIXES_VERSION = 1,
	SYNCOBJ_VERSION = 1,
};

struct poop_server {
	struct wl_display *display;
	struct wl_event_source *sigint;
	struct wl_event_source *sigterm;
	struct wl_event_source *parent; // or NULL
	struct wlr_backend *backend; // NULL once lost
	struct wlr_session *session; // of the TTY, or NULL. Goes with the display
	struct wl_listener backend_destroy;
	struct wl_list parts; // backend_part.link
	bool parts_incomplete; // out of memory while filling parts
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_output_layout *layout;
	struct wlr_scene_output_layout *scene_layout;
	struct poop_input *input;
	struct poop_windows *windows;
	struct poop_shortcut_guard guard;
	int launch_fd; // or -1
	struct wl_listener new_output;
	bool watching_outputs;
	struct wl_list outputs; // poop_output.link
	const char *socket; // owned by the display, or given.sun_path
	struct sockaddr_un given; // address of a socket passed to us
	int received_signal; // 0 until one arrives
};

// One monitor of the backend, and what we watch of it.
struct poop_output {
	struct wl_list link;
	struct poop_server *server;
	struct wlr_output *output;
	struct wlr_scene_output *scene_output;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener destroy;
};

// One of the backends inside server->backend, such as a parent session.
struct backend_part {
	struct wl_list link;
	struct wl_listener destroy;
	struct poop_server *server;
};

static int handle_signal(int number, void *data) {
	struct poop_server *server = data;
	server->received_signal = number;
	wl_display_terminate(server->display);
	return 0;
}

static void launch_terminal(const struct poop_server *server) {
	static const char *const terminal[] = {"poopterm", NULL};
	if (server->launch_fd < 0) {
		wlr_log(
			WLR_ERROR, "Cannot start %s without poopwm-session", terminal[0]);
		return;
	}
	const char *token = poop_windows_note_start(server->windows, terminal[0]);
	if (token != NULL)
		(void)poop_launcher_send_token(server->launch_fd, token);
	if (!poop_launcher_send(server->launch_fd, terminal))
		wlr_log(WLR_ERROR, "Cannot start %s: the session does not answer",
			terminal[0]);
}

// Inside another desktop, there is no session, and that one switches.
static void show_tty(const struct poop_server *server, unsigned number) {
	if (server->session == NULL)
		return;
	bool has_worked = false;
	// The build for the memory sanitizer has no sessions.
#if WLR_HAS_SESSION
	has_worked = wlr_session_change_vt(server->session, number);
#endif
	if (!has_worked)
		wlr_log(WLR_ERROR, "Cannot switch to TTY %u", number);
}

static void handle_shortcut(void *data, enum poop_shortcut shortcut) {
	struct poop_server *server = data;
	if (!poop_shortcut_is_meant(&server->guard, shortcut, poop_now_ms())) {
		wlr_log(WLR_INFO, "Press the same keys again to log out");
		return;
	}
	if (shortcut >= POOP_SHORTCUT_TTY_1 && shortcut <= POOP_SHORTCUT_TTY_12) {
		show_tty(server, shortcut - POOP_SHORTCUT_TTY_1 + 1U);
		return;
	}
	switch (shortcut) {
	case POOP_SHORTCUT_TERMINAL:
		launch_terminal(server);
		return;
	case POOP_SHORTCUT_QUIT:
		(void)handle_signal(SIGTERM, server);
		return;
	default:
		(void)poop_windows_handle(server->windows, shortcut);
		return;
	}
}

static void handle_click(void *data, double x, double y) {
	const struct poop_server *server = data;
	poop_windows_click(server->windows, x, y);
}

static bool handle_grip(void *data, enum poop_grip grip, double x, double y) {
	const struct poop_server *server = data;
	return poop_windows_grip(server->windows, grip, x, y);
}

static void forget_part(struct backend_part *part) {
	wl_list_remove(&part->destroy.link);
	wl_list_remove(&part->link);
	free(part);
}

// wlroots destroys the backend by itself when a parent session it detected
// ends. It asserts that nobody listens to it any more, so forget both
// listeners here, not only in poop_server_destroy.
static void handle_backend_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_server *server =
		wl_container_of(listener, server, backend_destroy);
	wl_list_remove(&server->backend_destroy.link);
	if (server->watching_outputs) {
		wl_list_remove(&server->new_output.link);
		server->watching_outputs = false;
	}
	server->backend = NULL;
	wl_display_terminate(server->display);
}

// With an explicit WLR_BACKENDS, it leaves an empty backend behind instead.
static void handle_part_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct backend_part *part = wl_container_of(listener, part, destroy);
	struct poop_server *server = part->server;
	forget_part(part);
	if (wl_list_empty(&server->parts))
		wl_display_terminate(server->display);
}

static void watch_part(struct wlr_backend *backend, void *data) {
	struct poop_server *server = data;
	struct backend_part *part = calloc(1, sizeof(*part));
	if (part == NULL) {
		server->parts_incomplete = true;
		return;
	}
	part->server = server;
	part->destroy.notify = handle_part_destroy;
	wl_signal_add(&backend->events.destroy, &part->destroy);
	wl_list_insert(&server->parts, &part->link);
}

static bool watch_backend(struct poop_server *server) {
	server->backend_destroy.notify = handle_backend_destroy;
	wl_signal_add(&server->backend->events.destroy, &server->backend_destroy);
	wlr_multi_for_each_backend(server->backend, watch_part, server);
	return !server->parts_incomplete;
}

static void destroy_backend(struct poop_server *server) {
	struct backend_part *part = NULL;
	struct backend_part *next = NULL;
	wl_list_for_each_safe(part, next, &server->parts, link) forget_part(part);
	if (server->backend != NULL) {
		wl_list_remove(&server->backend_destroy.link);
		wlr_backend_destroy(server->backend);
	}
}

// Vulkan if possible, because no other renderer of wlroots converts colors. A
// choice of the user in WLR_RENDERER counts more. wlroots reads only that, so
// this is also how we tell it ours.
static struct wlr_renderer *create_renderer(struct wlr_backend *backend) {
	static const char variable[] = "WLR_RENDERER";
	const char *chosen = getenv(variable);
	if ((chosen != NULL && chosen[0] != '\0') ||
		setenv(variable, "vulkan", 1) != 0)
		return wlr_renderer_autocreate(backend);
	struct wlr_renderer *renderer = wlr_renderer_autocreate(backend);
	// Apps must not inherit it.
	unsetenv(variable);
	if (renderer != NULL)
		return renderer;
	wlr_log(WLR_INFO, "Vulkan does not work here, trying other renderers");
	return wlr_renderer_autocreate(backend);
}

// Lets clients say when a buffer is ready, instead of the driver guessing. The
// scene graph honors it. Everything also works without, so this cannot fail.
static void offer_explicit_sync(const struct poop_server *server) {
	const struct poop_sync_caps caps = {
		.renderer = server->renderer->features.timeline,
		.backend = server->backend->features.timeline,
		.drm_fd = wlr_renderer_get_drm_fd(server->renderer),
	};
	// The display owns the global.
	bool offered = poop_sync_supported(&caps) &&
		wlr_linux_drm_syncobj_manager_v1_create(
			server->display, SYNCOBJ_VERSION, caps.drm_fd) != NULL;
	wlr_log(WLR_INFO, "Explicit sync: %s", offered ? "on" : "not available");
}

static void handle_output_frame(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_output *output = wl_container_of(listener, output, frame);
	enum poop_pace pace = POOP_PACE_STEADY;
	if (poop_windows_cover(output->server->windows, output->output))
		pace = POOP_PACE_VARYING;
	if (poop_windows_tear(output->server->windows, output->output))
		pace = POOP_PACE_TEARING;
	(void)poop_monitor_draw(output->scene_output, pace);
	// What has changed may be below the cursor.
	poop_input_look_again(output->server->input);
	struct timespec now;
	if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
		wlr_scene_output_send_frame_done(output->scene_output, &now);
}

static void handle_output_request_state(
	struct wl_listener *listener, void *data) {
	struct poop_output *output =
		wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	if (!wlr_output_commit_state(output->output, event->state))
		wlr_log(WLR_ERROR, "Output %s: could not apply a requested state",
			output->output->name);
}

static void forget_output(struct poop_output *output) {
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->destroy.link);
	wl_list_remove(&output->link);
	free(output);
}

// The backend destroys its outputs with itself, or earlier if a monitor goes.
static void handle_output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_output *output = wl_container_of(listener, output, destroy);
	forget_output(output);
}

// Switches a monitor on and gives it a place on the scene. A monitor that
// cannot be set up costs one line, and the others still work.
static void handle_new_output(struct wl_listener *listener, void *data) {
	struct poop_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;
	struct poop_output *output = calloc(1, sizeof(*output));
	if (output == NULL) {
		wlr_log(WLR_ERROR, "Output %s: out of memory", wlr_output->name);
		return;
	}
	output->server = server;
	output->output = wlr_output;

	if (!wlr_output_init_render(
			wlr_output, server->allocator, server->renderer)) {
		wlr_log(
			WLR_ERROR, "Output %s: cannot be rendered on", wlr_output->name);
		free(output);
		return;
	}

	if (!poop_monitor_switch_on(wlr_output)) {
		wlr_log(
			WLR_ERROR, "Output %s: cannot be switched on", wlr_output->name);
		free(output);
		return;
	}

	// Left to right, in the order they arrive. The scene takes the scale of
	// each output from the output itself.
	struct wlr_output_layout_output *layout_output =
		wlr_output_layout_add_auto(server->layout, wlr_output);
	if (layout_output == NULL) {
		wlr_log(WLR_ERROR, "Output %s: out of memory", wlr_output->name);
		free(output);
		return;
	}
	output->scene_output = wlr_scene_output_create(server->scene, wlr_output);
	if (output->scene_output == NULL) {
		wlr_log(WLR_ERROR, "Output %s: out of memory", wlr_output->name);
		wlr_output_layout_remove(server->layout, wlr_output);
		free(output);
		return;
	}
	wlr_scene_output_layout_add_output(
		server->scene_layout, layout_output, output->scene_output);

	output->frame.notify = handle_output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);
	output->request_state.notify = handle_output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);
	output->destroy.notify = handle_output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);
	wl_list_insert(&server->outputs, &output->link);
}

// Fills in an empty server. On error, the caller releases what exists so far.
static enum poop_error init(struct poop_server *server) {
	wl_list_init(&server->parts);
	wl_list_init(&server->outputs);
	server->launch_fd = -1;
	server->display = wl_display_create();
	if (server->display == NULL)
		return POOP_ERR_DISPLAY;

	// Before the slow steps, so that a signal during startup is kept for later.
	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	server->sigint =
		wl_event_loop_add_signal(loop, SIGINT, handle_signal, server);
	if (server->sigint == NULL)
		return POOP_ERR_SIGNAL;
	server->sigterm =
		wl_event_loop_add_signal(loop, SIGTERM, handle_signal, server);
	if (server->sigterm == NULL)
		return POOP_ERR_SIGNAL;

	server->backend = wlr_backend_autocreate(loop, &server->session);
	if (server->backend == NULL)
		return POOP_ERR_BACKEND;
	if (!watch_backend(server))
		return POOP_ERR_MEMORY;
	server->renderer = create_renderer(server->backend);
	if (server->renderer == NULL)
		return POOP_ERR_RENDERER;
	offer_explicit_sync(server);
	server->allocator =
		wlr_allocator_autocreate(server->backend, server->renderer);
	if (server->allocator == NULL)
		return POOP_ERR_ALLOCATOR;
	server->scene = wlr_scene_create();
	if (server->scene == NULL)
		return POOP_ERR_SCENE;
	server->layout = wlr_output_layout_create(server->display);
	if (server->layout == NULL)
		return POOP_ERR_MEMORY;
	server->scene_layout =
		wlr_scene_attach_output_layout(server->scene, server->layout);
	if (server->scene_layout == NULL)
		return POOP_ERR_MEMORY;
	// The display owns both. Apps learn where monitors are, and can tell us
	// that they are done with some objects of Wayland itself.
	if (wlr_xdg_output_manager_v1_create(server->display, server->layout) ==
			NULL ||
		wlr_fixes_create(server->display, FIXES_VERSION) == NULL)
		return POOP_ERR_MEMORY;
	// Before the backend starts, which is when it reports its devices.
	const struct poop_input_handler handler = {.shortcut = handle_shortcut,
		.click = handle_click,
		.grip = handle_grip,
		.data = server};
	enum poop_error error = poop_input_create(&server->input, server->display,
		server->backend, server->layout, server->scene, &handler);
	if (error != POOP_OK)
		return error;
	if (!poop_surfaces_offer(server->display, server->backend, server->renderer,
			server->scene) ||
		!poop_decorations_offer(server->display) ||
		!poop_sandbox_offer(server->display) ||
		!poop_capture_offer(server->display) ||
		!poop_gamma_offer(server->display, server->scene))
		return POOP_ERR_MEMORY;
	error = poop_windows_create(&server->windows, server->display,
		server->scene, server->layout, server->input);
	if (error != POOP_OK)
		return error;
	server->new_output.notify = handle_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);
	server->watching_outputs = true;
	return POOP_OK;
}

enum poop_error poop_server_create(struct poop_server **out) {
	*out = NULL;
	struct poop_server *server = calloc(1, sizeof(*server));
	if (server == NULL)
		return POOP_ERR_MEMORY;
	enum poop_error error = init(server);
	if (error != POOP_OK) {
		poop_server_destroy(server);
		return error;
	}
	*out = server;
	return POOP_OK;
}

// Serves clients on a socket that is already bound. Returns its name, or NULL.
static const char *take_socket(struct poop_server *server, int fd) {
	struct sockaddr_un *address = &server->given;
	socklen_t size = sizeof(*address);
	// Listening again makes us the owner that clients see.
	if (getsockname(fd, (struct sockaddr *)address, &size) != 0 ||
		address->sun_family != AF_UNIX || address->sun_path[0] == '\0' ||
		memchr(address->sun_path, '\0', sizeof(address->sun_path)) == NULL ||
		fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 || listen(fd, BACKLOG) != 0 ||
		wl_display_add_socket_fd(server->display, fd) != 0) {
		close(fd);
		return NULL;
	}
	const char *slash = strrchr(address->sun_path, '/');
	return slash != NULL ? slash + 1 : address->sun_path;
}

enum poop_error poop_server_start(struct poop_server *server, int socket_fd) {
	const char *socket = socket_fd < 0
		? wl_display_add_socket_auto(server->display)
		: take_socket(server, socket_fd);
	if (socket == NULL)
		return socket_fd < 0 ? POOP_ERR_SOCKET : POOP_ERR_SOCKET_FD;
	if (!wlr_backend_start(server->backend))
		return POOP_ERR_START;
	server->socket = socket;
	return POOP_OK;
}

static int handle_parent_gone(int fd, uint32_t mask, void *data) {
	(void)fd;
	(void)mask;
	wlr_log(WLR_ERROR, "The session program is gone, logging out");
	return handle_signal(SIGHUP, data);
}

enum poop_error poop_server_watch_parent(
	struct poop_server *server, int parent_fd) {
	// Without any events asked for, only the end of the pipe is reported.
	server->parent =
		wl_event_loop_add_fd(wl_display_get_event_loop(server->display),
			parent_fd, 0, handle_parent_gone, server);
	return server->parent != NULL ? POOP_OK : POOP_ERR_PARENT_FD;
}

void poop_server_set_launch_fd(struct poop_server *server, int launch_fd) {
	server->launch_fd = launch_fd;
}

const char *poop_server_socket(const struct poop_server *server) {
	return server->socket;
}

int poop_server_run(struct poop_server *server) {
	// wl_display_run forgets an earlier wl_display_terminate, so check whether
	// a signal was already handled or the backend is already gone.
	if (server->received_signal == 0 && !wl_list_empty(&server->parts))
		wl_display_run(server->display);
	return server->received_signal;
}

void poop_server_destroy(struct poop_server *server) {
	if (server == NULL)
		return;
	// Reverse order of creation. Any of these may be missing after a failed
	// create.
	if (server->display != NULL)
		wl_display_destroy_clients(server->display);
	if (server->watching_outputs)
		wl_list_remove(&server->new_output.link);
	poop_windows_destroy(server->windows);
	poop_input_destroy(server->input);
	if (server->scene != NULL)
		wlr_scene_node_destroy(&server->scene->tree.node);
	if (server->layout != NULL)
		wlr_output_layout_destroy(server->layout);
	if (server->allocator != NULL)
		wlr_allocator_destroy(server->allocator);
	if (server->renderer != NULL)
		wlr_renderer_destroy(server->renderer);
	destroy_backend(server);
	if (server->parent != NULL)
		wl_event_source_remove(server->parent);
	if (server->sigterm != NULL)
		wl_event_source_remove(server->sigterm);
	if (server->sigint != NULL)
		wl_event_source_remove(server->sigint);
	if (server->display != NULL)
		wl_display_destroy(server->display);
	free(server);
}
