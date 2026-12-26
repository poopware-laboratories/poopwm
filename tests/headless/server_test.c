#include "poopwm/platform/server.h"

#include "app.h"
#include "client.h"
#include "devices.h"
#include "extras.h"
#include "poop_test.h"
#include "screen.h"

#include "poopwm/core/error.h"
#include "poopwm/core/sync.h"
#include "poopwm/platform/launcher.h"

#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/config.h>
#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wlr-output-power-management-unstable-v1-client-protocol.h>
#include <xkbcommon/xkbcommon.h>

// The step that fails next, or POOP_OK. The linker routes the calls here.
static enum poop_error fault = POOP_OK;
static int calls_until_failure; // of calloc, or 0 for never

// What the server under test uses, for tests that act on it from the inside.
static struct wl_display *last_display;
static struct wl_event_loop *last_loop;
static struct wlr_backend *last_backend;
static struct wlr_scene *last_scene;
static struct wlr_output_layout *last_layout;
static int output_commits;
static bool fail_render_init;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
#define FAULT(error, type, function, parameters, arguments, failed) \
	type __real_##function parameters; \
	type __wrap_##function parameters; \
	type __wrap_##function parameters { \
		return fault == (error) ? (failed) : __real_##function arguments; \
	}

void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = fault == POOP_ERR_MEMORY || calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}

FAULT(POOP_ERR_SIGNAL, struct wl_event_source *, wl_event_loop_add_signal,
	(struct wl_event_loop * loop, int number,
		wl_event_loop_signal_func_t handler, void *data),
	(loop, number, handler, data), NULL)

// What the server has asked wlroots to draw with, through WLR_RENDERER. The
// tests always get the one that needs no GPU.
enum { ATTEMPTS = 4 };
static struct {
	bool has_no_vulkan;
	int count; // the first ones since it was 0
	char names[ATTEMPTS][16]; // empty if wlroots had the choice
} attempts;

struct wlr_renderer *__real_wlr_renderer_autocreate(
	struct wlr_backend *backend);
struct wlr_renderer *__wrap_wlr_renderer_autocreate(
	struct wlr_backend *backend);
struct wlr_renderer *__wrap_wlr_renderer_autocreate(
	struct wlr_backend *backend) {
	const char *given = getenv("WLR_RENDERER");
	char name[16] = "";
	if (given != NULL)
		(void)snprintf(name, sizeof(name), "%s", given);
	if (attempts.count < ATTEMPTS)
		(void)snprintf(
			attempts.names[attempts.count++], sizeof(name), "%s", name);
	if (fault == POOP_ERR_RENDERER ||
		(attempts.has_no_vulkan && strcmp(name, "vulkan") == 0))
		return NULL;
	setenv("WLR_RENDERER", "pixman", 1);
	struct wlr_renderer *renderer = __real_wlr_renderer_autocreate(backend);
	if (given != NULL)
		setenv("WLR_RENDERER", name, 1);
	else
		unsetenv("WLR_RENDERER");
	return renderer;
}

FAULT(POOP_ERR_ALLOCATOR, struct wlr_allocator *, wlr_allocator_autocreate,
	(struct wlr_backend * backend, struct wlr_renderer *renderer),
	(backend, renderer), NULL)
FAULT(POOP_ERR_KEYMAP, struct xkb_keymap *, xkb_keymap_new_from_names,
	(struct xkb_context * context, const struct xkb_rule_names *names,
		enum xkb_keymap_compile_flags flags),
	(context, names, flags), NULL)
FAULT(POOP_ERR_START, bool, wlr_backend_start, (struct wlr_backend * backend),
	(backend), false)

struct wlr_scene *__real_wlr_scene_create(void);
struct wlr_scene *__wrap_wlr_scene_create(void);
struct wlr_scene *__wrap_wlr_scene_create(void) {
	last_scene = fault == POOP_ERR_SCENE ? NULL : __real_wlr_scene_create();
	return last_scene;
}

struct wlr_output_layout *__real_wlr_output_layout_create(
	struct wl_display *display);
struct wlr_output_layout *__wrap_wlr_output_layout_create(
	struct wl_display *display);
struct wlr_output_layout *__wrap_wlr_output_layout_create(
	struct wl_display *display) {
	last_layout = __real_wlr_output_layout_create(display);
	return last_layout;
}

bool __real_wlr_scene_output_commit(struct wlr_scene_output *scene_output,
	const struct wlr_scene_output_state_options *options);
bool __wrap_wlr_scene_output_commit(struct wlr_scene_output *scene_output,
	const struct wlr_scene_output_state_options *options);
bool __wrap_wlr_scene_output_commit(struct wlr_scene_output *scene_output,
	const struct wlr_scene_output_state_options *options) {
	output_commits++;
	return __real_wlr_scene_output_commit(scene_output, options);
}

bool __real_wlr_output_init_render(struct wlr_output *output,
	struct wlr_allocator *allocator, struct wlr_renderer *renderer);
bool __wrap_wlr_output_init_render(struct wlr_output *output,
	struct wlr_allocator *allocator, struct wlr_renderer *renderer);
bool __wrap_wlr_output_init_render(struct wlr_output *output,
	struct wlr_allocator *allocator, struct wlr_renderer *renderer) {
	if (fail_render_init)
		return false;
	return __real_wlr_output_init_render(output, allocator, renderer);
}

struct wl_display *__real_wl_display_create(void);
struct wl_display *__wrap_wl_display_create(void);
struct wl_display *__wrap_wl_display_create(void) {
	last_display =
		fault == POOP_ERR_DISPLAY ? NULL : __real_wl_display_create();
	return last_display;
}

// The tests must not switch the TTY of whoever runs them.
static struct {
	bool pretend; // to run on a TTY
	bool fail; // to switch
	struct wlr_session session;
	int changes;
	unsigned shown;
} tty_fake;

struct wlr_backend *__real_wlr_backend_autocreate(
	struct wl_event_loop *loop, struct wlr_session **session);
struct wlr_backend *__wrap_wlr_backend_autocreate(
	struct wl_event_loop *loop, struct wlr_session **session);
struct wlr_backend *__wrap_wlr_backend_autocreate(
	struct wl_event_loop *loop, struct wlr_session **session) {
	if (fault == POOP_ERR_BACKEND)
		return NULL;
	last_loop = loop;
	last_backend = __real_wlr_backend_autocreate(loop, session);
	if (tty_fake.pretend && session != NULL)
		*session = &tty_fake.session;
	return last_backend;
}

bool __wrap_wlr_session_change_vt(struct wlr_session *session, unsigned vt);
bool __wrap_wlr_session_change_vt(struct wlr_session *session, unsigned vt) {
	assert_ptr_equal(session, &tty_fake.session);
	tty_fake.changes++;
	tty_fake.shown = vt;
	return !tty_fake.fail;
}

// Explicit sync needs a GPU, so tests only pretend to have it.
static struct {
	bool pretend; // to support it
	bool fail; // to create the global
	int created;
	uint32_t version;
} sync_fake;

bool __real_poop_sync_supported(const struct poop_sync_caps *caps);
bool __wrap_poop_sync_supported(const struct poop_sync_caps *caps);
bool __wrap_poop_sync_supported(const struct poop_sync_caps *caps) {
	return sync_fake.pretend || __real_poop_sync_supported(caps);
}

struct wlr_linux_drm_syncobj_manager_v1 *
__wrap_wlr_linux_drm_syncobj_manager_v1_create(
	struct wl_display *display, uint32_t version, int drm_fd);
struct wlr_linux_drm_syncobj_manager_v1 *
__wrap_wlr_linux_drm_syncobj_manager_v1_create(
	struct wl_display *display, uint32_t version, int drm_fd) {
	(void)display;
	(void)drm_fd;
	static struct wlr_linux_drm_syncobj_manager_v1 manager;
	sync_fake.created++;
	sync_fake.version = version;
	return sync_fake.fail ? NULL : &manager;
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static struct poop_server *create_server(void) {
	struct poop_server *server = NULL;
	assert_int_equal(poop_server_create(&server), POOP_OK);
	assert_non_null(server);
	return server;
}

static struct poop_server *start_server(void) {
	struct poop_server *server = create_server();
	assert_int_equal(poop_server_start(server, -1), POOP_OK);
	assert_non_null(poop_server_socket(server));
	return server;
}

// Connects like a client would and returns the socket.
static int connect_to(const struct poop_server *server) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length = snprintf(address.sun_path, sizeof(address.sun_path), "%s/%s",
		getenv("XDG_RUNTIME_DIR"), poop_server_socket(server));
	assert_int_in_range(length, 1, sizeof(address.sun_path) - 1);
	int client = socket(AF_UNIX, SOCK_STREAM, 0);
	if (client < 0)
		fail_msg("could not create a client socket");
	assert_int_equal(
		connect(client, (const struct sockaddr *)&address, sizeof(address)), 0);
	return client;
}

POOP_TEST(server_create, normal, returns_a_server) {
	poop_server_destroy(create_server());
}

POOP_TEST(server_create, edge, can_be_repeated) {
	poop_server_destroy(NULL);
	for (int i = 0; i < 2; i++)
		poop_server_destroy(create_server());
}

POOP_TEST(server_create, failure, each_step_reports_its_own_error) {
	static const enum poop_error steps[] = {
		POOP_ERR_MEMORY,
		POOP_ERR_DISPLAY,
		POOP_ERR_SIGNAL,
		POOP_ERR_BACKEND,
		POOP_ERR_RENDERER,
		POOP_ERR_ALLOCATOR,
		POOP_ERR_SCENE,
	};
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		// Any non-NULL value, to see that it gets cleared.
		struct poop_server *server = (struct poop_server *)&server;
		fault = steps[i];
		attempts.count = 0;
		enum poop_error error = poop_server_create(&server);
		fault = POOP_OK;
		assert_int_equal(error, steps[i]);
		assert_null(server);
	}
}

// Creates a server while WLR_RENDERER is this, or not set.
static enum poop_error create_with(const char *renderer) {
	if (renderer != NULL)
		setenv("WLR_RENDERER", renderer, 1);
	else
		unsetenv("WLR_RENDERER");
	attempts.count = 0;
	struct poop_server *server = NULL;
	enum poop_error error = poop_server_create(&server);
	poop_server_destroy(server);
	return error;
}

// Whether WLR_RENDERER is this now, or not set. Puts it back as the other tests
// need it.
static bool leaves(const char *renderer) {
	const char *now = getenv("WLR_RENDERER");
	bool is_same = renderer == NULL ? now == NULL
									: now != NULL && strcmp(now, renderer) == 0;
	setenv("WLR_RENDERER", "pixman", 1);
	return is_same;
}

// Only Vulkan can convert colors.
POOP_TEST(server_renderer, normal, vulkan_comes_first) {
	enum poop_error error = create_with(NULL);
	bool is_unchanged = leaves(NULL);
	assert_int_equal(error, POOP_OK);
	assert_int_equal(attempts.count, 1);
	assert_string_equal(attempts.names[0], "vulkan");
	assert_true(is_unchanged); // or apps would inherit it
}

POOP_TEST(server_renderer, edge, the_user_can_choose_another_one) {
	enum poop_error error = create_with("gles2");
	bool is_unchanged = leaves("gles2");
	assert_int_equal(error, POOP_OK);
	assert_int_equal(attempts.count, 1);
	assert_string_equal(attempts.names[0], "gles2");
	assert_true(is_unchanged);
	// Empty is no choice.
	error = create_with("");
	(void)leaves("");
	assert_int_equal(error, POOP_OK);
	assert_int_equal(attempts.count, 1);
	assert_string_equal(attempts.names[0], "vulkan");
}

POOP_TEST(server_renderer, failure, without_vulkan_wlroots_chooses) {
	attempts.has_no_vulkan = true;
	enum poop_error error = create_with(NULL);
	bool is_unchanged = leaves(NULL);
	int count = attempts.count;
	// Whoever asks for Vulkan wants to know that it does not work.
	enum poop_error chosen = create_with("vulkan");
	(void)leaves("vulkan");
	attempts.has_no_vulkan = false;
	assert_int_equal(error, POOP_OK);
	assert_int_equal(count, 2);
	assert_true(is_unchanged);
	assert_int_equal(chosen, POOP_ERR_RENDERER);
	assert_int_equal(attempts.count, 1);
	assert_string_equal(attempts.names[0], "vulkan");
}

// Nobody could use it, and the user would not know why.
POOP_TEST(server_create, failure, no_keyboard_layout_is_an_error) {
	struct poop_server *server = NULL;
	fault = POOP_ERR_KEYMAP;
	enum poop_error error = poop_server_create(&server);
	fault = POOP_OK;
	poop_server_destroy(server);
	assert_int_equal(error, POOP_ERR_KEYMAP);
	assert_null(server);
}

POOP_TEST(server_start, normal, accepts_clients) {
	struct poop_server *server = create_server();
	assert_null(poop_server_socket(server));
	assert_int_equal(poop_server_start(server, -1), POOP_OK);
	close(connect_to(server));
	poop_server_destroy(server);
}

POOP_TEST(server_start, edge, second_instance_gets_its_own_socket) {
	struct poop_server *first = start_server();
	struct poop_server *second = start_server();
	assert_string_not_equal(
		poop_server_socket(first), poop_server_socket(second));
	poop_server_destroy(second);
	poop_server_destroy(first);
}

POOP_TEST(server_start, failure, reports_socket_and_backend_errors) {
	struct poop_server *server = create_server();
	const char *inherited = getenv("XDG_RUNTIME_DIR");
	if (inherited == NULL)
		fail_msg("run the tests with tools/dev test");
	char *runtime_dir = strdup(inherited);
	assert_non_null(runtime_dir);
	unsetenv("XDG_RUNTIME_DIR");
	enum poop_error error = poop_server_start(server, -1);
	setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
	free(runtime_dir);
	assert_int_equal(error, POOP_ERR_SOCKET);
	assert_null(poop_server_socket(server));
	poop_server_destroy(server);

	server = create_server();
	fault = POOP_ERR_START;
	error = poop_server_start(server, -1);
	fault = POOP_OK;
	assert_int_equal(error, POOP_ERR_START);
	assert_null(poop_server_socket(server));
	poop_server_destroy(server);
}

// Creates a server and returns how often it offered explicit sync.
static int count_sync_offers(bool pretend, bool fail) {
	sync_fake.pretend = pretend;
	sync_fake.fail = fail;
	sync_fake.created = 0;
	struct poop_server *server = NULL;
	enum poop_error error = poop_server_create(&server);
	sync_fake.pretend = false;
	poop_server_destroy(server);
	assert_int_equal(error, POOP_OK);
	return sync_fake.created;
}

POOP_TEST(server_sync, normal, offered_once_when_supported) {
	assert_int_equal(count_sync_offers(true, false), 1);
	assert_int_equal(sync_fake.version, 1);
}

POOP_TEST(server_sync, edge, offered_only_with_a_gpu) {
	assert_int_equal(count_sync_offers(false, false), 0);
	assert_int_equal(count_sync_offers(true, false), 1);
}

POOP_TEST(server_sync, failure, server_works_without_the_global) {
	assert_int_equal(count_sync_offers(true, true), 1);
}

static void remember_backend(struct wlr_backend *backend, void *data) {
	struct wlr_backend **found = (struct wlr_backend **)data;
	*found = backend;
}

// The one backend inside the multi backend that WLR_BACKENDS asked for.
static struct wlr_backend *only_backend(void) {
	struct wlr_backend *found = NULL;
	wlr_multi_for_each_backend(last_backend, remember_backend, (void *)&found);
	assert_non_null(found);
	return found;
}

static struct wlr_output *add_output(unsigned int width, unsigned int height) {
	struct wlr_output *output =
		wlr_headless_add_output(only_backend(), width, height);
	assert_non_null(output);
	return output;
}

static struct poop_server *start_with_monitors(void) {
	last_scene = NULL;
	last_layout = NULL;
	output_commits = 0;
	fail_render_init = false;
	return start_server();
}

POOP_TEST(server_outputs, normal, a_new_output_is_switched_on_and_drawn) {
	struct poop_server *server = start_with_monitors();
	assert_non_null(last_scene);
	assert_non_null(last_layout);
	struct wlr_output *output = add_output(1920, 1080);
	assert_true(output->enabled);
	assert_int_equal(output->width, 1920);
	assert_int_equal(output->height, 1080);
	assert_ptr_equal(wlr_output_layout_output_at(last_layout, 0, 0), output);
	assert_non_null(wlr_scene_get_scene_output(last_scene, output));
	output_commits = 0;
	wl_signal_emit_mutable(&output->events.frame, output);
	assert_int_equal(output_commits, 1);
	poop_server_destroy(server);
}

POOP_TEST(server_outputs, normal, a_monitor_is_as_fast_as_it_can_be) {
	struct poop_server *server = start_with_monitors();
	struct poop_screen screen;
	poop_screen_init(&screen, only_backend(), last_loop);
	poop_screen_add_mode(&screen, 640, 360, 60000)->preferred = true;
	poop_screen_add_mode(&screen, 640, 360, 180000);
	wl_signal_emit_mutable(&last_backend->events.new_output, &screen.output);
	assert_true(screen.output.enabled);
	assert_int_equal(screen.output.refresh, 180000);
	assert_non_null(wlr_scene_get_scene_output(last_scene, &screen.output));
	wlr_output_destroy(&screen.output);
	poop_server_destroy(server);
}

POOP_TEST(server_outputs, edge, each_output_gets_its_own_place) {
	struct poop_server *server = start_with_monitors();
	assert_non_null(last_layout);
	struct wlr_output *first = add_output(800, 600);
	struct wlr_output *second = add_output(640, 480);
	assert_non_null(wlr_scene_get_scene_output(last_scene, first));
	assert_non_null(wlr_scene_get_scene_output(last_scene, second));
	struct wlr_output_layout_output *first_place =
		wlr_output_layout_get(last_layout, first);
	struct wlr_output_layout_output *second_place =
		wlr_output_layout_get(last_layout, second);
	assert_non_null(first_place);
	assert_non_null(second_place);
	assert_true(second_place->x >= first_place->x + 800);
	assert_int_equal(second_place->y, first_place->y);
	poop_server_destroy(server);
}

POOP_TEST(server_outputs, edge, a_requested_state_is_applied) {
	struct poop_server *server = start_with_monitors();
	struct wlr_output *output = add_output(800, 600);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_custom_mode(&state, 1024, 768, 0);
	wlr_output_state_set_scale(&state, 2);
	struct wlr_output_event_request_state event = {
		.output = output,
		.state = &state,
	};
	wl_signal_emit_mutable(&output->events.request_state, &event);
	wlr_output_state_finish(&state);
	assert_int_equal(output->width, 1024);
	assert_int_equal(output->height, 768);
	assert_true(output->scale == 2);
	int width = 0;
	int height = 0;
	wlr_output_effective_resolution(output, &width, &height);
	assert_int_equal(width, 512);
	assert_int_equal(height, 384);
	poop_server_destroy(server);
}

POOP_TEST(server_outputs, edge, a_removed_output_is_forgotten) {
	struct poop_server *server = start_with_monitors();
	assert_non_null(last_layout);
	struct wlr_output *first = add_output(800, 600);
	struct wlr_output *second = add_output(640, 480);
	wlr_output_destroy(second);
	int outputs = 0;
	struct wlr_output_layout_output *place = NULL;
	wl_list_for_each(place, &last_layout->outputs, link) outputs++;
	assert_int_equal(outputs, 1);
	assert_ptr_equal(wlr_output_layout_output_at(last_layout, 0, 0), first);
	output_commits = 0;
	wl_signal_emit_mutable(&first->events.frame, first);
	assert_int_equal(output_commits, 1);
	poop_server_destroy(server);
}

POOP_TEST(server_outputs, failure, an_output_that_cannot_be_set_up_is_skipped) {
	struct poop_server *server = start_with_monitors();
	assert_non_null(last_layout);
	fail_render_init = true;
	struct wlr_output *bad = add_output(800, 600);
	fail_render_init = false;
	assert_null(wlr_scene_get_scene_output(last_scene, bad));
	assert_null(wlr_output_layout_output_at(last_layout, 0, 0));
	struct wlr_output *good = add_output(640, 480);
	assert_non_null(wlr_scene_get_scene_output(last_scene, good));
	assert_ptr_equal(wlr_output_layout_output_at(last_layout, 0, 0), good);
	poop_server_destroy(server);
}

// A socket as poopwm-session would pass it on.
struct given_socket {
	int fd;
	char name[32];
	struct sockaddr_un address;
};

static struct given_socket bind_socket(const char *name) {
	struct given_socket given = {.address = {.sun_family = AF_UNIX}};
	(void)snprintf(given.name, sizeof(given.name), "%s", name);
	int length =
		snprintf(given.address.sun_path, sizeof(given.address.sun_path),
			"%s/%s", getenv("XDG_RUNTIME_DIR"), name);
	assert_int_in_range(length, 1, sizeof(given.address.sun_path) - 1);
	given.fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (given.fd < 0)
		fail_msg("could not create a socket");
	int bound = bind(given.fd, (const struct sockaddr *)&given.address,
		sizeof(given.address));
	assert_int_equal(bound, 0);
	assert_int_equal(listen(given.fd, 1), 0);
	return given;
}

// Starts a server on fd and checks that it answers a client at given.
static struct poop_server *serve_on(const struct given_socket *given, int fd) {
	struct poop_server *server = create_server();
	assert_int_equal(poop_server_start(server, fd), POOP_OK);
	assert_string_equal(poop_server_socket(server), given->name);
	int client = poop_client_connect(given->address.sun_path);
	assert_true(client >= 0);
	assert_true(poop_client_ask(client));
	// Once to accept the client, once to read its request.
	for (int i = 0; i < 2; i++)
		assert_int_equal(wl_event_loop_dispatch(last_loop, 1000), 0);
	wl_display_flush_clients(last_display);
	assert_true(poop_client_is_answered(client, 1000));
	close(client);
	return server;
}

POOP_TEST(server_socket_fd, normal, serves_clients_on_the_given_socket) {
	struct given_socket given = bind_socket("given-normal");
	struct poop_server *server = serve_on(&given, given.fd);
	assert_int_equal(fcntl(given.fd, F_GETFD), FD_CLOEXEC);
	poop_server_destroy(server);
	assert_int_equal(unlink(given.address.sun_path), 0);
}

// After a crash, a new server has to continue on the same path.
POOP_TEST(server_socket_fd, edge, keeps_the_path_for_a_restart) {
	struct given_socket given = bind_socket("given-restart");
	int kept = dup(given.fd);
	assert_true(kept >= 0);
	poop_server_destroy(serve_on(&given, given.fd));
	assert_int_equal(access(given.address.sun_path, F_OK), 0);
	poop_server_destroy(serve_on(&given, kept));
	assert_int_equal(unlink(given.address.sun_path), 0);
}

static void expect_unusable(int fd) {
	struct poop_server *server = create_server();
	enum poop_error error = poop_server_start(server, fd);
	poop_server_destroy(server);
	assert_int_equal(error, POOP_ERR_SOCKET_FD);
	assert_int_equal(fcntl(fd, F_GETFD), -1);
	assert_int_equal(errno, EBADF);
}

POOP_TEST(server_socket_fd, failure, rejects_anything_but_a_bound_socket) {
	int ends[2];
	assert_int_equal(pipe(ends), 0);
	expect_unusable(ends[0]);
	close(ends[1]);

	int unbound = socket(AF_UNIX, SOCK_STREAM, 0);
	assert_true(unbound >= 0);
	expect_unusable(unbound);
}

static int raise_sigint(void *data) {
	(void)data;
	return raise(SIGINT);
}

// Runs the server. If it hangs, SIGINT ends it, and the result gives it away.
static int run_with_watchdog(struct poop_server *server) {
	struct wl_event_source *watchdog =
		wl_event_loop_add_timer(last_loop, raise_sigint, NULL);
	assert_non_null(watchdog);
	assert_int_equal(wl_event_source_timer_update(watchdog, 1000), 0);
	int result = poop_server_run(server);
	wl_event_source_remove(watchdog);
	return result;
}

static void destroy_backend(void *data) { wlr_backend_destroy(data); }

POOP_TEST(server_run, normal, stops_on_sigterm) {
	struct poop_server *server = start_server();
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(poop_server_run(server), SIGTERM);
	poop_server_destroy(server);
}

POOP_TEST(server_run, edge, signal_during_startup_is_not_lost) {
	struct poop_server *server = create_server();
	assert_int_equal(raise(SIGINT), 0);
	assert_int_equal(poop_server_start(server, -1), POOP_OK);
	assert_int_equal(poop_server_run(server), SIGINT);
	poop_server_destroy(server);
}

// wlroots runs the event loop while it waits for a session or a GPU.
POOP_TEST(server_run, edge, signal_handled_before_run_is_not_lost) {
	struct poop_server *server = start_server();
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(wl_event_loop_dispatch(last_loop, 0), 0);
	assert_int_equal(run_with_watchdog(server), SIGTERM);
	poop_server_destroy(server);
}

// wlroots destroys the whole backend when a detected parent session ends.
POOP_TEST(server_run, failure, stops_when_the_backend_is_destroyed) {
	struct poop_server *server = start_server();
	assert_non_null(
		wl_event_loop_add_idle(last_loop, destroy_backend, last_backend));
	assert_int_equal(run_with_watchdog(server), 0);
	poop_server_destroy(server);
}

// With an explicit WLR_BACKENDS, an empty backend is left behind instead.
POOP_TEST(server_run, failure, stops_when_no_backend_is_left) {
	struct poop_server *server = start_server();
	struct wlr_backend *only = NULL;
	wlr_multi_for_each_backend(last_backend, remember_backend, (void *)&only);
	assert_non_null(only);
	assert_non_null(wl_event_loop_add_idle(last_loop, destroy_backend, only));
	assert_int_equal(run_with_watchdog(server), 0);
	poop_server_destroy(server);
}

POOP_TEST(server_run, failure, connected_clients_do_not_block_shutdown) {
	struct poop_server *server = start_server();
	int client = connect_to(server);
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(poop_server_run(server), SIGTERM);
	poop_server_destroy(server);
	char byte = 0;
	assert_int_equal(read(client, &byte, 1), 0);
	close(client);
}

static struct poop_launcher_request request;

POOP_TEST(server_shortcuts, normal, one_asks_for_a_terminal) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	struct poop_server *server = start_server();
	poop_server_set_launch_fd(server, ends[1]);
	poop_plug_keyboard(last_backend, 0);
	poop_press(0, KEY_LEFTMETA);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_NOTHING);
	poop_press(0, KEY_ENTER);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_REQUEST);
	assert_string_equal(request.argv[0], "poopterm");
	assert_null(request.argv[1]);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_NOTHING);
	poop_unplug_keyboard(0);
	poop_server_destroy(server);
	close(ends[0]);
	close(ends[1]);
}

// So that its window opens where the user was.
POOP_TEST(server_shortcuts, edge, each_terminal_has_its_own_token) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	struct poop_server *server = start_server();
	poop_server_set_launch_fd(server, ends[1]);
	poop_plug_keyboard(last_backend, 0);
	poop_press(0, KEY_LEFTMETA);
	char first[sizeof(request.token)] = "";
	for (int i = 0; i < 2; i++) {
		poop_tap(0, KEY_ENTER);
		assert_int_equal(
			poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_REQUEST);
		assert_int_equal(strlen(request.token), 32);
		assert_string_not_equal(request.token, first);
		memcpy(first, request.token, sizeof(first));
	}
	poop_release(0, KEY_LEFTMETA);
	poop_unplug_keyboard(0);
	poop_server_destroy(server);
	close(ends[0]);
	close(ends[1]);
}

// Which signal ends the server after these presses together with Super and
// Shift: SIGTERM if they log out, or SIGINT from the watchdog.
static int press_and_run(unsigned key, int presses) {
	struct poop_server *server = start_server();
	poop_plug_keyboard(last_backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_LEFTSHIFT);
	for (int i = 0; i < presses; i++)
		poop_tap(0, key);
	int number = run_with_watchdog(server);
	poop_server_destroy(server);
	poop_unplug_keyboard(0); // some devices outlive the server
	return number;
}

POOP_TEST(server_shortcuts, normal, two_presses_log_out) {
	assert_int_equal(press_and_run(KEY_E, 2), SIGTERM);
}

// That ends every app, so a slip must not be enough.
POOP_TEST(server_shortcuts, edge, one_press_does_not_log_out) {
	assert_int_equal(press_and_run(KEY_E, 1), SIGINT);
	assert_int_equal(press_and_run(KEY_E, 2), SIGTERM);
}

// In Sway, these keys close a window.
POOP_TEST(server_shortcuts, edge, closing_with_shift_does_not_log_out) {
	assert_int_equal(press_and_run(KEY_Q, 2), SIGINT);
}

// It would be easy to press by accident.
POOP_TEST(server_shortcuts, edge, closing_nothing_does_not_log_out) {
	struct poop_server *server = start_server();
	poop_plug_keyboard(last_backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_Q);
	poop_release(0, KEY_Q);
	assert_int_equal(run_with_watchdog(server), SIGINT);
	poop_unplug_keyboard(0);
	poop_server_destroy(server);
}

POOP_TEST(server_shortcuts, edge, the_mouse_moves_on_its_monitors) {
	struct poop_server *server = start_with_monitors();
	const struct wlr_output *output = add_output(800, 600);
	poop_plug_mouse(last_backend, 0);
	int cursors = wl_list_length(&output->cursors);
	poop_unplug_mouse(0);
	poop_server_destroy(server);
	assert_int_equal(cursors, 1);
}

// As with plain poopwm, or if its session was killed.
POOP_TEST(server_shortcuts, failure, no_terminal_is_no_reason_to_end) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	struct poop_server *server = start_server();
	poop_plug_keyboard(last_backend, 0);
	poop_press(0, KEY_LEFTMETA);
	poop_press(0, KEY_ENTER);
	poop_release(0, KEY_ENTER);
	poop_server_set_launch_fd(server, ends[1]);
	close(ends[0]);
	poop_press(0, KEY_ENTER);
	poop_release(0, KEY_ENTER);
	assert_int_equal(run_with_watchdog(server), SIGINT);
	poop_unplug_keyboard(0);
	poop_server_destroy(server);
	close(ends[1]);
}

// A monitor, a keyboard, a mouse on its middle, and an app with a window.
static struct poop_server *start_with_app(
	struct poop_app *app, struct poop_app_window *window) {
	struct poop_server *server = start_with_monitors();
	(void)add_output(200, 100);
	poop_plug_keyboard(last_backend, 0);
	poop_plug_mouse(last_backend, 0);
	poop_move_mouse_home(0);
	poop_move_mouse(0, 100, 50);
	poop_app_start(app, last_display);
	poop_app_open(app, window, 0xcc2222);
	poop_app_sync(app);
	return server;
}

static void stop_with_app(struct poop_server *server, struct poop_app *app) {
	poop_app_stop(app);
	poop_server_destroy(server);
	poop_unplug_all();
}

POOP_TEST(server_apps, normal, they_get_windows_and_keys) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_with_app(&app, &window);
	assert_int_equal(window.width, 196);
	assert_int_equal(window.height, 96);
	assert_int_equal(window.decoration_mode, 2); // we draw the border
	assert_ptr_equal(app.focused, window.surface);
	poop_tap(0, KEY_A);
	poop_press(0, KEY_LEFTMETA);
	poop_tap(0, KEY_Q);
	poop_app_sync(&app);
	assert_string_equal(app.keys, "+30 -30 +125 ");
	assert_true(window.is_asked_to_close);
	stop_with_app(server, &app);
}

static struct poop_server *start_on_tty(
	struct poop_app *app, struct poop_app_window *window, bool pretend) {
	tty_fake.changes = 0;
	tty_fake.shown = 0;
	tty_fake.fail = false;
	tty_fake.pretend = pretend;
	struct poop_server *server = start_with_app(app, window);
	tty_fake.pretend = false;
	return server;
}

static void ask_for_tty(struct poop_app *app, uint32_t key) {
	poop_press(0, KEY_LEFTCTRL);
	poop_press(0, KEY_LEFTALT);
	poop_tap(0, key);
	poop_release(0, KEY_LEFTALT);
	poop_release(0, KEY_LEFTCTRL);
	poop_app_sync(app);
}

// The build for the memory sanitizer has no sessions.
#if WLR_HAS_SESSION
POOP_TEST(server_ttys, normal, a_shortcut_shows_another_one) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_on_tty(&app, &window, true);
	ask_for_tty(&app, KEY_F2);
	assert_int_equal(tty_fake.changes, 1);
	assert_int_equal(tty_fake.shown, 2);
	ask_for_tty(&app, KEY_F12);
	assert_int_equal(tty_fake.changes, 2);
	assert_int_equal(tty_fake.shown, 12);
	poop_press(0, KEY_LEFTMETA);
	ask_for_tty(&app, KEY_1);
	poop_release(0, KEY_LEFTMETA);
	assert_int_equal(tty_fake.changes, 3);
	assert_int_equal(tty_fake.shown, 1);
	stop_with_app(server, &app);
}

POOP_TEST(server_ttys, failure, nothing_else_happens_if_it_can_not_switch) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_on_tty(&app, &window, true);
	tty_fake.fail = true;
	ask_for_tty(&app, KEY_F3);
	assert_int_equal(tty_fake.changes, 1);
	assert_ptr_equal(app.focused, window.surface);
	poop_tap(0, KEY_A);
	poop_app_sync(&app);
	assert_non_null(strstr(app.keys, "+30 -30 "));
	stop_with_app(server, &app);
}
#endif

// Inside another desktop, that one has the TTY.
POOP_TEST(server_ttys, edge, a_window_has_none) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_on_tty(&app, &window, false);
	ask_for_tty(&app, KEY_F2);
	assert_int_equal(tty_fake.changes, 0);
	// The app does not learn about the key in either case.
	assert_null(strstr(app.keys, "+60 "));
	stop_with_app(server, &app);
}

POOP_TEST(server_apps, normal, a_click_moves_the_focus) {
	struct poop_app app;
	struct poop_app_window left;
	struct poop_app_window right;
	struct poop_server *server = start_with_app(&app, &left);
	poop_app_open(&app, &right, 0x22cc22);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, right.surface);
	poop_move_mouse(0, -50, 0);
	poop_press_button(0);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, left.surface);
	assert_string_equal(app.clicks, "+272 ");
	stop_with_app(server, &app);
}

// Then it can show each picture when it is ready.
POOP_TEST(server_apps, normal, a_fullscreen_one_sets_the_pace) {
	struct poop_server *server = start_with_monitors();
	struct poop_screen screen;
	poop_screen_init(&screen, only_backend(), last_loop);
	poop_screen_add_mode(&screen, 200, 100, 60000);
	screen.output.adaptive_sync_supported = true;
	wl_signal_emit_mutable(&last_backend->events.new_output, &screen.output);
	struct poop_app app;
	struct poop_app_window window;
	poop_app_start(&app, last_display);
	poop_app_open(&app, &window, 0xcc2222);
	wlr_output_send_frame(&screen.output);
	assert_int_equal(
		screen.output.adaptive_sync_status, WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED);
	poop_app_set_fullscreen(&window, true);
	poop_app_draw(&window, 200, 100);
	wlr_output_send_frame(&screen.output);
	assert_int_equal(
		screen.output.adaptive_sync_status, WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED);
	poop_app_set_fullscreen(&window, false);
	poop_app_draw(&window, window.width, window.height);
	wlr_output_send_frame(&screen.output);
	assert_int_equal(
		screen.output.adaptive_sync_status, WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED);
	poop_app_stop(&app);
	wlr_output_destroy(&screen.output);
	poop_server_destroy(server);
}

static void handle_frame(
	void *data, struct wl_callback *callback, uint32_t time) {
	(void)callback;
	(void)time;
	bool *may_draw = data;
	*may_draw = true;
}

static const struct wl_callback_listener frame_listener = {
	.done = handle_frame,
};

// Makes the monitor so slow that a frame only comes when the test says so. By
// itself, one could come at any time on a busy computer.
static void stop_frames(struct wlr_output *output) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_custom_mode(&state, output->width, output->height, 1);
	bool has_worked = wlr_output_commit_state(output, &state);
	wlr_output_state_finish(&state);
	assert_true(has_worked);
}

// The window came there after the cursor. The app also learns that it may draw
// again.
POOP_TEST(server_apps, edge, each_frame_looks_below_the_cursor) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_with_app(&app, &window);
	struct wlr_output *output =
		wlr_output_layout_output_at(last_layout, 100, 50);
	assert_non_null(output);
	stop_frames(output);
	bool may_draw = false;
	struct wl_callback *frame = wl_surface_frame(window.surface);
	assert_non_null(frame);
	(void)wl_callback_add_listener(frame, &frame_listener, &may_draw);
	poop_app_draw(&window, 196, 96);
	assert_false(may_draw);
	wl_signal_emit_mutable(&output->events.frame, output);
	poop_app_sync(&app);
	assert_true(may_draw);
	wl_callback_destroy(frame);
	assert_ptr_equal(app.pointed, window.surface);
	assert_int_equal(app.x, 98);
	assert_int_equal(app.y, 48);
	stop_with_app(server, &app);
}

// Until the server has drawn something. On a busy computer, that may take its
// time, or be over already: set output_commits to 0 before a change, not after.
static void wait_for_a_frame(struct poop_app *app) {
	for (int i = 0; i < 100 && output_commits == 0; i++) {
		(void)wl_event_loop_dispatch(last_loop, 100);
		poop_app_sync(app);
	}
	assert_true(output_commits > 0);
}

// Meanwhile, apps have nothing to do.
POOP_TEST(server_apps, edge, a_monitor_can_be_off_for_a_while) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_with_app(&app, &window);
	struct zwlr_output_power_manager_v1 *switches =
		poop_app_bind(&app, &zwlr_output_power_manager_v1_interface, 1);
	struct zwlr_output_power_v1 *power =
		zwlr_output_power_manager_v1_get_output_power(
			switches, app.extras.monitors[0]);
	output_commits = 0;
	poop_app_draw(&window, 196, 96);
	wait_for_a_frame(&app);
	zwlr_output_power_v1_set_mode(power, ZWLR_OUTPUT_POWER_V1_MODE_OFF);
	poop_app_sync(&app);
	bool may_draw = false;
	struct wl_callback *frame = wl_surface_frame(window.surface);
	assert_non_null(frame);
	(void)wl_callback_add_listener(frame, &frame_listener, &may_draw);
	poop_app_draw(&window, 196, 96);
	output_commits = 0;
	(void)wl_event_loop_dispatch(last_loop, 50);
	poop_app_sync(&app);
	assert_int_equal(output_commits, 0);
	assert_false(may_draw);

	zwlr_output_power_v1_set_mode(power, ZWLR_OUTPUT_POWER_V1_MODE_ON);
	wait_for_a_frame(&app);
	assert_true(may_draw);
	wl_callback_destroy(frame);
	zwlr_output_power_v1_destroy(power);
	zwlr_output_power_manager_v1_destroy(switches);
	stop_with_app(server, &app);
}

POOP_TEST(server_apps, edge, windows_do_not_block_shutdown) {
	struct poop_app app;
	struct poop_app_window window;
	struct poop_server *server = start_with_app(&app, &window);
	assert_int_equal(raise(SIGTERM), 0);
	assert_int_equal(poop_server_run(server), SIGTERM);
	poop_server_destroy(server);
	app.is_broken = true;
	poop_app_stop(&app);
	poop_unplug_all();
}

POOP_TEST(server_places, normal, apps_learn_where_monitors_are) {
	struct poop_server *server = start_with_monitors();
	(void)add_output(800, 600);
	const struct wlr_output *output = add_output(640, 480);
	struct poop_app app;
	poop_app_start(&app, last_display);
	assert_int_equal(app.extras.monitor_count, 2);
	struct poop_place places[2];
	for (int i = 0; i < 2; i++)
		poop_app_find_monitor(&app, app.extras.monitors[i], &places[i]);
	// Their order is not certain.
	const struct poop_place *second = &places[places[0].x == 0 ? 1 : 0];
	assert_int_equal(second->x, 800);
	assert_int_equal(second->y, 0);
	assert_int_equal(second->width, 640);
	assert_int_equal(second->height, 480);
	assert_string_equal(second->name, output->name);
	for (int i = 0; i < 2; i++)
		poop_app_forget_monitor(&places[i]);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

POOP_TEST(server_places, edge, a_scale_leaves_less_space) {
	struct poop_server *server = start_with_monitors();
	struct wlr_output *output = add_output(800, 600);
	struct poop_app app;
	poop_app_start(&app, last_display);
	struct poop_place place;
	poop_app_find_monitor(&app, app.extras.monitors[0], &place);
	assert_int_equal(place.width, 800);
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, 2);
	assert_true(wlr_output_commit_state(output, &state));
	wlr_output_state_finish(&state);
	poop_app_sync(&app);
	assert_int_equal(place.width, 400);
	assert_int_equal(place.height, 300);
	poop_app_forget_monitor(&place);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

// The app does not know yet that it is gone.
POOP_TEST(server_places, failure, the_monitor_may_be_gone) {
	struct poop_server *server = start_with_monitors();
	struct wlr_output *output = add_output(800, 600);
	struct poop_app app;
	poop_app_start(&app, last_display);
	wlr_output_destroy(output);
	struct poop_place place;
	poop_app_find_monitor(&app, app.extras.monitors[0], &place);
	assert_false(app.is_broken);
	assert_int_equal(place.width, 0);
	assert_string_equal(place.name, "");
	poop_app_forget_monitor(&place);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

static void count_global(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	(void)registry;
	(void)name;
	(void)interface;
	(void)version;
	int *count = data;
	(*count)++;
}

static void ignore_removal(
	void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener counter = {
	.global = count_global,
	.global_remove = ignore_removal,
};

// A second list of what the compositor offers, as each library of an app has.
static struct wl_registry *list_again(struct poop_app *app, int *count) {
	*count = 0;
	assert_non_null(app->extras.fixes);
	struct wl_registry *list = wl_display_get_registry(app->display);
	assert_non_null(list);
	(void)wl_registry_add_listener(list, &counter, count);
	poop_app_sync(app);
	return list;
}

POOP_TEST(server_fixes, normal, an_app_can_end_a_list) {
	struct poop_server *server = start_with_monitors();
	struct poop_app app;
	poop_app_start(&app, last_display);
	int count = 0;
	struct wl_registry *list = list_again(&app, &count);
	int count_before = count;
	assert_int_in_range(count_before, 10, 100);
	(void)add_output(800, 600);
	poop_app_sync(&app);
	assert_int_equal(count, count_before + 1);
	wl_fixes_destroy_registry(app.extras.fixes, list);
	poop_app_sync(&app);
	(void)add_output(640, 480);
	poop_app_sync(&app);
	assert_int_equal(count, count_before + 1);
	wl_registry_destroy(list);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

POOP_TEST(server_fixes, edge, other_lists_stay) {
	struct poop_server *server = start_with_monitors();
	struct poop_app app;
	poop_app_start(&app, last_display);
	int count = 0;
	struct wl_registry *list = list_again(&app, &count);
	wl_fixes_destroy_registry(app.extras.fixes, list);
	poop_app_sync(&app);
	(void)add_output(800, 600);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	assert_int_equal(app.extras.monitor_count, 1);
	wl_registry_destroy(list);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

POOP_TEST(server_fixes, failure, ending_it_twice_ends_only_the_app) {
	struct poop_server *server = start_with_monitors();
	struct poop_app app;
	struct poop_app other;
	poop_app_start(&app, last_display);
	poop_app_start(&other, last_display);
	int count = 0;
	struct wl_registry *list = list_again(&app, &count);
	wl_fixes_destroy_registry(app.extras.fixes, list);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	wl_fixes_destroy_registry(app.extras.fixes, list);
	poop_app_sync(&app);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	wl_registry_destroy(list);
	poop_app_stop(&other);
	poop_app_stop(&app);
	poop_server_destroy(server);
}

// Without one of its parts, the server must not even start.
POOP_TEST(server_apps, failure, every_allocation_is_checked) {
	enum poop_error error = POOP_ERR_MEMORY;
	int calls = 0;
	while (error != POOP_OK && calls < 1000) {
		struct poop_server *server = (struct poop_server *)&server;
		calls_until_failure = ++calls;
		error = poop_server_create(&server);
		bool has_failed = calls_until_failure == 0;
		calls_until_failure = 0;
		if (error != POOP_OK)
			assert_null(server);
		else
			poop_server_destroy(server);
		if (has_failed)
			assert_int_not_equal(error, POOP_OK);
	}
	assert_int_equal(error, POOP_OK);
	assert_int_in_range(calls, 30, 999);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(server_create, normal, returns_a_server),
		POOP_CASE(server_create, edge, can_be_repeated),
		POOP_CASE(server_create, failure, each_step_reports_its_own_error),
		POOP_CASE(server_create, failure, no_keyboard_layout_is_an_error),
		POOP_CASE(server_start, normal, accepts_clients),
		POOP_CASE(server_start, edge, second_instance_gets_its_own_socket),
		POOP_CASE(server_start, failure, reports_socket_and_backend_errors),
		POOP_CASE(server_renderer, normal, vulkan_comes_first),
		POOP_CASE(server_renderer, edge, the_user_can_choose_another_one),
		POOP_CASE(server_renderer, failure, without_vulkan_wlroots_chooses),
		POOP_CASE(server_sync, normal, offered_once_when_supported),
		POOP_CASE(server_sync, edge, offered_only_with_a_gpu),
		POOP_CASE(server_sync, failure, server_works_without_the_global),
		POOP_CASE(
			server_outputs, normal, a_new_output_is_switched_on_and_drawn),
		POOP_CASE(server_outputs, normal, a_monitor_is_as_fast_as_it_can_be),
		POOP_CASE(server_outputs, edge, each_output_gets_its_own_place),
		POOP_CASE(server_outputs, edge, a_requested_state_is_applied),
		POOP_CASE(server_outputs, edge, a_removed_output_is_forgotten),
		POOP_CASE(server_outputs, failure,
			an_output_that_cannot_be_set_up_is_skipped),
		POOP_CASE(server_socket_fd, normal, serves_clients_on_the_given_socket),
		POOP_CASE(server_socket_fd, edge, keeps_the_path_for_a_restart),
		POOP_CASE(
			server_socket_fd, failure, rejects_anything_but_a_bound_socket),
		POOP_CASE(server_run, normal, stops_on_sigterm),
		POOP_CASE(server_run, edge, signal_during_startup_is_not_lost),
		POOP_CASE(server_run, edge, signal_handled_before_run_is_not_lost),
		POOP_CASE(server_run, failure, stops_when_the_backend_is_destroyed),
		POOP_CASE(server_run, failure, stops_when_no_backend_is_left),
		POOP_CASE(server_run, failure, connected_clients_do_not_block_shutdown),
		POOP_CASE(server_shortcuts, normal, one_asks_for_a_terminal),
		POOP_CASE(server_shortcuts, edge, each_terminal_has_its_own_token),
		POOP_CASE(server_shortcuts, normal, two_presses_log_out),
		POOP_CASE(server_shortcuts, edge, one_press_does_not_log_out),
		POOP_CASE(server_shortcuts, edge, closing_with_shift_does_not_log_out),
		POOP_CASE(server_shortcuts, edge, closing_nothing_does_not_log_out),
		POOP_CASE(server_shortcuts, edge, the_mouse_moves_on_its_monitors),
		POOP_CASE(server_shortcuts, failure, no_terminal_is_no_reason_to_end),
		POOP_CASE(server_apps, normal, they_get_windows_and_keys),
		POOP_CASE(server_apps, normal, a_click_moves_the_focus),
		POOP_CASE(server_apps, normal, a_fullscreen_one_sets_the_pace),
#if WLR_HAS_SESSION
		POOP_CASE(server_ttys, normal, a_shortcut_shows_another_one),
		POOP_CASE(
			server_ttys, failure, nothing_else_happens_if_it_can_not_switch),
#endif
		POOP_CASE(server_ttys, edge, a_window_has_none),
		POOP_CASE(server_apps, edge, each_frame_looks_below_the_cursor),
		POOP_CASE(server_apps, edge, a_monitor_can_be_off_for_a_while),
		POOP_CASE(server_apps, edge, windows_do_not_block_shutdown),
		POOP_CASE(server_apps, failure, every_allocation_is_checked),
		POOP_CASE(server_places, normal, apps_learn_where_monitors_are),
		POOP_CASE(server_places, edge, a_scale_leaves_less_space),
		POOP_CASE(server_places, failure, the_monitor_may_be_gone),
		POOP_CASE(server_fixes, normal, an_app_can_end_a_list),
		POOP_CASE(server_fixes, edge, other_lists_stay),
		POOP_CASE(server_fixes, failure, ending_it_twice_ends_only_the_app),
	};
	return POOP_RUN(cases);
}
