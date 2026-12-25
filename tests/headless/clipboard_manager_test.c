// A program without a window that keeps what the user has copied, such as
// cliphist or wl-paste. It works the same with both versions of the protocol.
#include "app.h"
#include "devices.h"
#include "exchange.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-protocol.h>
#include <wayland-util.h>

#include <ext-data-control-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

// wlroots has the older version, but no header of it for apps. Only the names
// differ, so the functions of the newer one work for both.
extern const struct wl_interface zwlr_data_control_manager_v1_interface;

static const struct {
	const struct wl_interface *interface;
	uint32_t version;
} protocols[] = {
	{&ext_data_control_manager_v1_interface, 1},
	{&zwlr_data_control_manager_v1_interface, 2},
};

enum { PROTOCOLS = sizeof(protocols) / sizeof(protocols[0]) };

static const char TEXT[] = "text/plain";

// What the user has copied, or selected for the middle button.
struct slot {
	struct ext_data_control_offer_v1 *offer; // of any app, or NULL
	struct ext_data_control_source_v1 *source; // the manager's own, or NULL
	const char *text; // of source
};

struct manager {
	struct poop_app app;
	struct wl_registry *registry;
	int protocol;
	struct ext_data_control_manager_v1 *global;
	struct ext_data_control_device_v1 *device;
	struct slot copied;
	struct slot selected;
	int refusals; // how often something of its own was replaced
};

static struct poop_stage stage;
static struct poop_app app; // has the focus
static struct poop_app_window window;
static struct manager manager;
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
	struct manager *self = data;
	const struct wl_interface *wanted = protocols[self->protocol].interface;
	if (strcmp(interface, wanted->name) != 0)
		return;
	assert_int_equal(version, protocols[self->protocol].version);
	self->global = wl_registry_bind(registry, id, wanted, version);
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

static void ignore_offer(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)data;
	(void)device;
	(void)offer;
}

static void replace_offer(
	struct slot *slot, struct ext_data_control_offer_v1 *offer) {
	if (slot->offer != NULL)
		ext_data_control_offer_v1_destroy(slot->offer);
	slot->offer = offer;
}

static void handle_copied(void *data, struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)device;
	struct manager *self = data;
	replace_offer(&self->copied, offer);
}

static void handle_selected(void *data,
	struct ext_data_control_device_v1 *device,
	struct ext_data_control_offer_v1 *offer) {
	(void)device;
	struct manager *self = data;
	replace_offer(&self->selected, offer);
}

static void ignore_end(void *data, struct ext_data_control_device_v1 *device) {
	(void)data;
	(void)device;
}

static const struct ext_data_control_device_v1_listener device_listener = {
	.data_offer = ignore_offer,
	.selection = handle_copied,
	.finished = ignore_end,
	.primary_selection = handle_selected,
};

static struct slot *slot_of(
	struct manager *self, struct ext_data_control_source_v1 *source) {
	if (source == self->copied.source)
		return &self->copied;
	assert_ptr_equal(source, self->selected.source);
	return &self->selected;
}

static void handle_send(void *data, struct ext_data_control_source_v1 *source,
	const char *type, int32_t fd) {
	const char *text = slot_of(data, source)->text;
	assert_string_equal(type, TEXT);
	assert_int_equal(write(fd, text, strlen(text)), strlen(text));
	close(fd);
}

static void handle_cancelled(
	void *data, struct ext_data_control_source_v1 *source) {
	struct manager *self = data;
	slot_of(self, source)->source = NULL;
	ext_data_control_source_v1_destroy(source);
	self->refusals++;
}

static const struct ext_data_control_source_v1_listener source_listener = {
	.send = handle_send,
	.cancelled = handle_cancelled,
};

static void start_manager(struct manager *self, int protocol) {
	*self = (struct manager){.protocol = protocol};
	poop_app_start(&self->app, stage.display);
	self->registry = wl_display_get_registry(self->app.display);
	assert_non_null(self->registry);
	(void)wl_registry_add_listener(self->registry, &registry_listener, self);
	poop_app_sync(&self->app);
	assert_non_null(self->global);
}

static void watch(struct manager *self) {
	self->device = ext_data_control_manager_v1_get_data_device(
		self->global, self->app.seat);
	assert_non_null(self->device);
	(void)ext_data_control_device_v1_add_listener(
		self->device, &device_listener, self);
	poop_app_sync(&self->app);
}

static struct ext_data_control_source_v1 *create_source(struct manager *self) {
	struct ext_data_control_source_v1 *source =
		ext_data_control_manager_v1_create_data_source(self->global);
	assert_non_null(source);
	(void)ext_data_control_source_v1_add_listener(
		source, &source_listener, self);
	ext_data_control_source_v1_offer(source, TEXT);
	return source;
}

static void copy(struct manager *self, const char *text) {
	self->copied.source = create_source(self);
	self->copied.text = text;
	ext_data_control_device_v1_set_selection(self->device, self->copied.source);
	poop_app_sync(&self->app);
}

static void select_text(struct manager *self, const char *text) {
	self->selected.source = create_source(self);
	self->selected.text = text;
	ext_data_control_device_v1_set_primary_selection(
		self->device, self->selected.source);
	poop_app_sync(&self->app);
}

static const char *paste(const struct slot *slot, struct poop_app *from) {
	assert_non_null(slot->offer);
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	ext_data_control_offer_v1_receive(slot->offer, TEXT, ends[1]);
	return poop_app_receive(&manager.app, from, ends);
}

static void stop_manager(struct manager *self) {
	struct slot *slots[] = {&self->copied, &self->selected};
	for (size_t i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
		replace_offer(slots[i], NULL);
		if (slots[i]->source != NULL)
			ext_data_control_source_v1_destroy(slots[i]->source);
	}
	if (self->device != NULL)
		ext_data_control_device_v1_destroy(self->device);
	ext_data_control_manager_v1_destroy(self->global);
	wl_registry_destroy(self->registry);
	poop_app_stop(&self->app);
}

static void log_in(int protocol) {
	poop_stage_open(&stage);
	(void)poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_keyboard(stage.backend, 0);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, 0xcc2222);
	poop_app_sync(&app);
	assert_ptr_equal(app.focused, window.surface);
	start_manager(&manager, protocol);
}

static void log_out(void) {
	stop_manager(&manager);
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

// Another app that gets the focus.
static void open_next(struct poop_app *next, struct poop_app_window *place) {
	poop_app_start(next, stage.display);
	poop_app_open(next, place, 0x22cc22);
	poop_app_sync(next);
	assert_ptr_equal(next->focused, place->surface);
}

POOP_TEST(clipboard_manager, normal, it_sees_what_the_user_copies) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		watch(&manager);
		assert_null(manager.copied.offer);
		assert_null(manager.selected.offer);
		poop_app_copy(&app, "copied", app.serial);
		poop_app_select(&app, "selected", app.serial);
		poop_app_sync(&manager.app);
		assert_string_equal(paste(&manager.copied, &app), "copied");
		assert_string_equal(paste(&manager.selected, &app), "selected");
		log_out();
	}
}

POOP_TEST(clipboard_manager, normal, it_can_offer_something_older) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		watch(&manager);
		copy(&manager, "copied before");
		select_text(&manager, "selected before");
		poop_app_sync(&app);
		assert_string_equal(
			poop_app_paste(&app, &manager.app), "copied before");
		assert_string_equal(
			poop_app_paste_selected(&app, &manager.app), "selected before");
		assert_int_equal(manager.refusals, 0);
		log_out();
	}
}

// Such as wl-paste, which starts only to print it.
POOP_TEST(clipboard_manager, edge, it_learns_what_is_already_there) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		poop_app_copy(&app, "copied", app.serial);
		poop_app_select(&app, "selected", app.serial);
		watch(&manager);
		assert_string_equal(paste(&manager.copied, &app), "copied");
		assert_string_equal(paste(&manager.selected, &app), "selected");
		log_out();
	}
}

// Without one, what was copied goes with its app.
POOP_TEST(clipboard_manager, edge, it_can_keep_what_an_app_leaves_behind) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		watch(&manager);
		poop_app_copy(&app, "copied", app.serial);
		poop_app_sync(&manager.app);
		assert_string_equal(paste(&manager.copied, &app), "copied");
		poop_app_crash(&app);
		poop_app_sync(&manager.app);
		assert_null(manager.copied.offer);
		copy(&manager, "copied");

		struct poop_app next;
		struct poop_app_window next_window;
		open_next(&next, &next_window);
		assert_string_equal(poop_app_paste(&next, &manager.app), "copied");
		poop_app_stop(&next);
		log_out();
	}
}

POOP_TEST(clipboard_manager, edge, the_user_can_replace_what_it_offers) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		watch(&manager);
		copy(&manager, "older");
		select_text(&manager, "older");
		poop_tap(0, KEY_A);
		poop_app_sync(&app);
		poop_app_copy(&app, "newer", app.serial);
		poop_app_sync(&manager.app);
		assert_int_equal(manager.refusals, 1);
		assert_string_equal(paste(&manager.copied, &app), "newer");
		assert_string_equal(
			poop_app_paste_selected(&app, &manager.app), "older");
		log_out();
	}
}

POOP_TEST(clipboard_manager, failure, its_crash_takes_only_its_own) {
	for (int i = 0; i < PROTOCOLS; i++) {
		log_in(i);
		watch(&manager);
		copy(&manager, "copied before");
		poop_app_select(&app, "selected", app.serial);
		assert_string_equal(
			poop_app_paste(&app, &manager.app), "copied before");
		poop_app_crash(&manager.app);
		poop_app_sync(&app);
		assert_false(app.is_broken);
		assert_null(app.exchange.clipboard);
		assert_string_equal(poop_app_paste_selected(&app, &app), "selected");
		log_out();
	}
}

// It is the manager, or the app with the focus if that cannot be told what the
// manager offers. wlroots does the same if an app copies something.
POOP_TEST(clipboard_manager, failure, a_shortage_ends_only_one_app) {
	for (int i = 0; i < PROTOCOLS; i++) {
		bool has_worked = false;
		int calls = 0;
		while (!has_worked && calls < 100) {
			log_in(i);
			calls_until_failure = ++calls;
			watch(&manager);
			copy(&manager, "older");
			select_text(&manager, "older");
			poop_app_sync(&app);
			has_worked = calls_until_failure > 0;
			calls_until_failure = 0;
			assert_int_equal(
				manager.app.is_broken + app.is_broken, has_worked ? 0 : 1);

			struct poop_app next;
			struct poop_app_window next_window;
			open_next(&next, &next_window);
			poop_app_copy(&next, "newer", next.serial);
			assert_string_equal(poop_app_paste(&next, &next), "newer");
			poop_app_stop(&next);
			log_out();
		}
		assert_int_in_range(calls, 5, 99);
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(clipboard_manager, normal, it_sees_what_the_user_copies),
		POOP_CASE(clipboard_manager, normal, it_can_offer_something_older),
		POOP_CASE(clipboard_manager, edge, it_learns_what_is_already_there),
		POOP_CASE(
			clipboard_manager, edge, it_can_keep_what_an_app_leaves_behind),
		POOP_CASE(clipboard_manager, edge, the_user_can_replace_what_it_offers),
		POOP_CASE(clipboard_manager, failure, its_crash_takes_only_its_own),
		POOP_CASE(clipboard_manager, failure, a_shortage_ends_only_one_app),
	};
	return POOP_RUN(cases);
}
