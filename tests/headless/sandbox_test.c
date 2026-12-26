// What apps in a sandbox, such as one of Flatpak, get to see of the compositor.
#include "poopwm/platform/sandbox.h"

#include "app.h"
#include "poop_test.h"
#include "x11.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/server.h"

#include <wayland-client-core.h>
#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wayland-util.h>

#include <security-context-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

enum { MOST_OFFERS = 100, NAME_SIZE = 64 };

static const char maker_protocol[] = "wp_security_context_manager_v1";

static struct poop_server *server;
static struct wl_display *display; // of the server
static bool is_out_of_memory;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	return is_out_of_memory ? NULL : __real_calloc(count, size);
}

struct wl_display *__real_wl_display_create(void);
struct wl_display *__wrap_wl_display_create(void);
struct wl_display *__wrap_wl_display_create(void) {
	display = __real_wl_display_create();
	return display;
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

// What an app gets to see, also of what comes later.
struct offers {
	struct wl_registry *registry;
	int count;
	uint32_t ids[MOST_OFFERS];
	char names[MOST_OFFERS][NAME_SIZE];
};

static void handle_global(void *data, struct wl_registry *registry, uint32_t id,
	const char *interface, uint32_t version) {
	(void)registry;
	(void)version;
	struct offers *offers = data;
	assert_int_in_range(offers->count, 0, MOST_OFFERS - 1);
	assert_int_in_range(strlen(interface), 1, NAME_SIZE - 1);
	offers->ids[offers->count] = id;
	(void)snprintf(offers->names[offers->count], NAME_SIZE, "%s", interface);
	offers->count++;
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

static void look(struct poop_app *app, struct offers *offers) {
	offers->count = 0;
	offers->registry = wl_display_get_registry(app->display);
	assert_non_null(offers->registry);
	(void)wl_registry_add_listener(
		offers->registry, &registry_listener, offers);
	poop_app_sync(app);
}

// The number to take it with, or 0.
static uint32_t find(const struct offers *offers, const char *name) {
	for (int i = 0; i < offers->count; i++)
		if (strcmp(offers->names[i], name) == 0)
			return offers->ids[i];
	return 0;
}

static int open_socket(void) {
	int opened = socket(AF_UNIX, SOCK_STREAM, 0);
	if (opened < 0)
		fail_msg("could not create a socket");
	return opened;
}

// A socket of its own for the apps in it. The compositor listens there until
// the other end of lifeline closes.
struct sandbox {
	struct sockaddr_un address;
	int lifeline;
};

static struct poop_app outside;
static struct poop_app inside;
static struct sandbox sandbox;

// What Flatpak does before it starts an app.
static void make_sandbox(void) {
	struct offers offers;
	look(&outside, &offers);
	uint32_t id = find(&offers, maker_protocol);
	assert_int_not_equal(id, 0);
	struct wp_security_context_manager_v1 *manager = wl_registry_bind(
		offers.registry, id, &wp_security_context_manager_v1_interface, 1);
	assert_non_null(manager);

	sandbox = (struct sandbox){.address = {.sun_family = AF_UNIX}};
	int length =
		snprintf(sandbox.address.sun_path, sizeof(sandbox.address.sun_path),
			"%s/sandbox-%ld", getenv("XDG_RUNTIME_DIR"), (long)getpid());
	assert_int_in_range(length, 1, sizeof(sandbox.address.sun_path) - 1);
	int listener = open_socket();
	(void)unlink(sandbox.address.sun_path); // after a test that failed
	const struct sockaddr *address = (const struct sockaddr *)&sandbox.address;
	assert_int_equal(bind(listener, address, sizeof(sandbox.address)), 0);
	assert_int_equal(listen(listener, 1), 0);
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	sandbox.lifeline = ends[1];

	struct wp_security_context_v1 *context =
		wp_security_context_manager_v1_create_listener(
			manager, listener, ends[0]);
	assert_non_null(context);
	wp_security_context_v1_set_sandbox_engine(context, "org.flatpak");
	wp_security_context_v1_set_app_id(context, "org.example.App");
	wp_security_context_v1_set_instance_id(context, "1");
	wp_security_context_v1_commit(context);
	poop_app_sync(&outside);
	assert_false(outside.is_broken);
	wp_security_context_v1_destroy(context);
	wp_security_context_manager_v1_destroy(manager);
	wl_registry_destroy(offers.registry);
	close(ends[0]);
	close(listener);
}

static void remove_sandbox(void) {
	close(sandbox.lifeline);
	assert_int_equal(unlink(sandbox.address.sun_path), 0);
}

static void start_inside(struct poop_app *app) {
	int client = open_socket();
	const struct sockaddr *address = (const struct sockaddr *)&sandbox.address;
	assert_int_equal(connect(client, address, sizeof(sandbox.address)), 0);
	poop_app_start_at(app, display, client);
}

// A monitor, an app that has made a sandbox, and one inside.
static void log_in(void) {
	setenv("WLR_HEADLESS_OUTPUTS", "1", 1);
	assert_int_equal(poop_server_create(&server), POOP_OK);
	assert_int_equal(poop_server_start(server, -1), POOP_OK);
	poop_app_start(&outside, display);
	make_sandbox();
	start_inside(&inside);
}

static void log_out(void) {
	poop_app_stop(&inside);
	poop_app_stop(&outside);
	remove_sandbox();
	poop_server_destroy(server);
}

// They can watch or control other apps, so they have to be hidden.
static const char *const powerful[] = {
	"ext_data_control_manager_v1",
	"ext_idle_notifier_v1",
	"ext_image_copy_capture_manager_v1",
	"ext_output_image_capture_source_manager_v1",
	"poopwm_x11_v1",
	"wp_security_context_manager_v1",
	"zwlr_data_control_manager_v1",
	"zwlr_export_dmabuf_manager_v1",
	"zwlr_gamma_control_manager_v1",
	"zwlr_output_power_manager_v1",
	"zwlr_screencopy_manager_v1",
	"zwlr_virtual_pointer_manager_v1",
	"zwp_virtual_keyboard_manager_v1",
};

static bool is_powerful(const char *name) {
	for (size_t i = 0; i < sizeof(powerful) / sizeof(powerful[0]); i++)
		if (strcmp(powerful[i], name) == 0)
			return true;
	return false;
}

// If this fails after you have added a protocol, decide: if apps in a sandbox
// may use it, add it to src/core/protocol.c, or else to the list above.
POOP_TEST(sandbox, normal, only_powerful_protocols_are_hidden) {
	log_in();
	struct offers all;
	struct offers some;
	look(&outside, &all);
	look(&inside, &some);
	assert_int_not_equal(find(&all, maker_protocol), 0);
	int hidden = 0;
	for (int i = 0; i < all.count; i++) {
		bool is_hidden = find(&some, all.names[i]) == 0;
		if (is_hidden != is_powerful(all.names[i]))
			fail_msg("%s is %s", all.names[i], is_hidden ? "hidden" : "shown");
		hidden += is_hidden ? 1 : 0;
	}
	assert_int_equal(some.count, all.count - hidden);
	wl_registry_destroy(all.registry);
	wl_registry_destroy(some.registry);
	log_out();
}

POOP_TEST(sandbox, normal, an_app_inside_gets_a_window) {
	log_in();
	struct poop_app_window window;
	poop_app_open(&inside, &window, 0xcc2222);
	poop_app_sync(&inside);
	assert_false(inside.is_broken);
	assert_true(window.is_active);
	log_out();
}

// Everybody else could take the pictures of X11 apps for their own.
POOP_TEST(sandbox, normal, only_an_x_server_learns_about_its_protocol) {
	log_in();
	struct poop_x11 x11;
	poop_x11_start(&x11, display);
	struct poop_app *const others[] = {&outside, &inside, &x11.helper};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
		struct offers offers;
		look(others[i], &offers);
		assert_int_not_equal(find(&offers, "wl_compositor"), 0);
		assert_int_equal(find(&offers, "xwayland_shell_v1"), 0);
		wl_registry_destroy(offers.registry);
	}
	struct offers offers;
	look(&x11.xwayland, &offers);
	assert_int_not_equal(find(&offers, "xwayland_shell_v1"), 0);
	wl_registry_destroy(offers.registry);
	poop_x11_stop(&x11);
	log_out();
}

// Flatpak leaves as soon as it has made the sandbox.
POOP_TEST(sandbox, edge, it_outlives_its_maker) {
	log_in();
	poop_app_stop(&outside);
	struct poop_app late;
	start_inside(&late);
	poop_app_start(&outside, display);
	struct offers all;
	struct offers some;
	look(&outside, &all);
	look(&late, &some);
	assert_int_not_equal(find(&all, maker_protocol), 0);
	assert_int_equal(find(&some, maker_protocol), 0);
	assert_int_not_equal(find(&some, "wl_compositor"), 0);
	wl_registry_destroy(all.registry);
	wl_registry_destroy(some.registry);
	poop_app_stop(&late);
	log_out();
}

static void ignore_bind(
	struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	(void)client;
	(void)data;
	(void)version;
	(void)id;
}

POOP_TEST(sandbox, edge, an_unknown_protocol_that_comes_later_is_hidden) {
	static const struct wl_interface unknown = {
		.name = "poop_unheard_of_v1", .version = 1};
	log_in();
	struct offers all;
	struct offers some;
	look(&outside, &all);
	look(&inside, &some);
	assert_non_null(wl_global_create(display, &unknown, 1, NULL, ignore_bind));
	poop_app_sync(&outside);
	poop_app_sync(&inside);
	assert_int_not_equal(find(&all, unknown.name), 0);
	assert_int_equal(find(&some, unknown.name), 0);
	wl_registry_destroy(all.registry);
	wl_registry_destroy(some.registry);
	log_out();
}

// The numbers of protocols are the same for all apps, so they can be guessed.
POOP_TEST(sandbox, failure, taking_a_hidden_one_ends_only_that_app) {
	log_in();
	struct offers offers;
	look(&outside, &offers);
	uint32_t id = find(&offers, maker_protocol);
	assert_int_not_equal(id, 0);
	struct wp_security_context_manager_v1 *guessed = wl_registry_bind(
		inside.registry, id, &wp_security_context_manager_v1_interface, 1);
	assert_non_null(guessed);
	poop_app_sync(&inside);
	assert_true(inside.is_broken);
	poop_app_sync(&outside);
	assert_false(outside.is_broken);
	wp_security_context_manager_v1_destroy(guessed);
	wl_registry_destroy(offers.registry);
	log_out();
}

// Apps in a sandbox would otherwise see everything.
POOP_TEST(sandbox, failure, without_memory_the_caller_knows) {
	struct wl_display *own = wl_display_create();
	assert_non_null(own);
	is_out_of_memory = true;
	bool is_offered = poop_sandbox_offer(own);
	is_out_of_memory = false;
	assert_false(is_offered);
	assert_true(poop_sandbox_offer(own));
	wl_display_destroy(own);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(sandbox, normal, only_powerful_protocols_are_hidden),
		POOP_CASE(sandbox, normal, an_app_inside_gets_a_window),
		POOP_CASE(sandbox, normal, only_an_x_server_learns_about_its_protocol),
		POOP_CASE(sandbox, edge, it_outlives_its_maker),
		POOP_CASE(
			sandbox, edge, an_unknown_protocol_that_comes_later_is_hidden),
		POOP_CASE(sandbox, failure, taking_a_hidden_one_ends_only_that_app),
		POOP_CASE(sandbox, failure, without_memory_the_caller_knows),
	};
	return POOP_RUN(cases);
}
