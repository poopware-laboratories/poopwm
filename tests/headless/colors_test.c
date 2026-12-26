// Apps say in which color space their pictures are, and PoopWM converts them
// for the monitor. Only Vulkan can do that, so these tests use it without a
// GPU.
#include "app.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-protocol.h>
#include <wlr/types/wlr_output.h>

#include <color-management-v1-client-protocol.h>
#include <color-representation-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
	WIDTH = 196, // of a window that has the monitor for itself
	HEIGHT = 96,
	COLOR = 0x996666,
	// The same numbers in BT.2020 are a stronger red.
	CONVERTED = 0xb25d65,
	UNKNOWN = 9999, // nothing has this number
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app_window window;

// What an app finds out about the ways to store colors.
struct codings {
	struct wp_color_representation_manager_v1 *manager;
	int count;
	bool has_rgb;
	bool has_video; // as most videos have it: BT.709, limited
	bool is_done;
};

// Whether the compositor has this protocol.
struct question {
	const char *interface;
	bool is_offered;
};

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, COLOR);
	poop_app_draw(&window, WIDTH, HEIGHT);
}

static void log_out(void) {
	poop_app_stop(&app);
	poop_stage_close(&stage);
}

static void log_in_without_vulkan(void) {
	setenv("WLR_RENDERER", "pixman", 1);
	log_in();
	setenv("WLR_RENDERER", "vulkan", 1);
}

static uint32_t look(void) {
	return poop_stage_color(&stage, monitor, 100, 50);
}

// Give or take two in each part of the color, for rounding.
static void assert_looks_like(uint32_t color) {
	uint32_t seen = look();
	for (unsigned shift = 0; shift < 24; shift += 8) {
		int part = (int)(color >> shift & 0xffU);
		assert_int_in_range((int)(seen >> shift & 0xffU) + 2, part, part + 4);
	}
}

static void compare_name(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	(void)registry;
	(void)name;
	(void)version;
	struct question *question = data;
	if (strcmp(interface, question->interface) == 0)
		question->is_offered = true;
}

static void ignore_removal(
	void *data, struct wl_registry *registry, uint32_t name) {
	(void)data;
	(void)registry;
	(void)name;
}

static bool is_offered(const char *interface) {
	static const struct wl_registry_listener listener = {
		.global = compare_name,
		.global_remove = ignore_removal,
	};
	struct question question = {.interface = interface};
	struct wl_registry *registry = wl_display_get_registry(app.display);
	assert_non_null(registry);
	(void)wl_registry_add_listener(registry, &listener, &question);
	poop_app_sync(&app);
	wl_registry_destroy(registry);
	return question.is_offered;
}

// Says that the window has these primaries, and gamma 2.2 as sRGB does. That
// counts from the next picture on.
static void describe(struct wp_color_manager_v1 *manager,
	struct wp_color_management_surface_v1 *surface, uint32_t primaries) {
	struct wp_image_description_creator_params_v1 *creator =
		wp_color_manager_v1_create_parametric_creator(manager);
	wp_image_description_creator_params_v1_set_tf_named(
		creator, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22);
	wp_image_description_creator_params_v1_set_primaries_named(
		creator, primaries);
	struct wp_image_description_v1 *description =
		wp_image_description_creator_params_v1_create(creator);
	poop_app_sync(&app);
	if (!app.is_broken)
		wp_color_management_surface_v1_set_image_description(
			surface, description, WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL);
	wp_image_description_v1_destroy(description);
}

POOP_TEST(color_space, normal, wide_colors_are_converted) {
	log_in();
	assert_int_equal(look(), COLOR);
	struct wp_color_manager_v1 *manager =
		poop_app_bind(&app, &wp_color_manager_v1_interface, 2);
	struct wp_color_management_surface_v1 *surface =
		wp_color_manager_v1_get_surface(manager, window.surface);
	describe(manager, surface, WP_COLOR_MANAGER_V1_PRIMARIES_BT2020);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_false(app.is_broken);
	assert_looks_like(CONVERTED);
	wp_color_management_surface_v1_destroy(surface);
	wp_color_manager_v1_destroy(manager);
	log_out();
}

POOP_TEST(color_space, edge, those_of_the_monitor_stay) {
	log_in();
	struct wp_color_manager_v1 *manager =
		poop_app_bind(&app, &wp_color_manager_v1_interface, 2);
	struct wp_color_management_surface_v1 *surface =
		wp_color_manager_v1_get_surface(manager, window.surface);
	describe(manager, surface, WP_COLOR_MANAGER_V1_PRIMARIES_SRGB);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look(), COLOR);
	// Gray is the same in both.
	describe(manager, surface, WP_COLOR_MANAGER_V1_PRIMARIES_BT2020);
	window.color = 0x808080;
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_looks_like(0x808080);
	// The app takes it back.
	wp_color_management_surface_v1_unset_image_description(surface);
	window.color = COLOR;
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_int_equal(look(), COLOR);
	assert_false(app.is_broken);
	wp_color_management_surface_v1_destroy(surface);
	wp_color_manager_v1_destroy(manager);
	log_out();
}

// Otherwise an app would leave the conversion to us, and the colors would be
// wrong.
POOP_TEST(color_space, edge, offered_only_if_we_can_convert) {
	log_in();
	bool with_vulkan = is_offered("wp_color_manager_v1");
	log_out();
	log_in_without_vulkan();
	bool without = is_offered("wp_color_manager_v1");
	log_out();
	assert_true(with_vulkan);
	assert_false(without);
}

POOP_TEST(color_space, failure, an_unknown_one_ends_only_the_app) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct wp_color_manager_v1 *manager =
		poop_app_bind(&app, &wp_color_manager_v1_interface, 2);
	struct wp_color_management_surface_v1 *surface =
		wp_color_manager_v1_get_surface(manager, window.surface);
	poop_app_sync(&app);
	assert_false(app.is_broken);
	describe(manager, surface, UNKNOWN);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	wp_color_management_surface_v1_destroy(surface);
	wp_color_manager_v1_destroy(manager);
	poop_app_stop(&other);
	log_out();
}

static void ignore_transparency(void *data,
	struct wp_color_representation_manager_v1 *manager, uint32_t mode) {
	(void)data;
	(void)manager;
	(void)mode;
}

static void count_coding(void *data,
	struct wp_color_representation_manager_v1 *manager, uint32_t coefficients,
	uint32_t range) {
	(void)manager;
	struct codings *codings = data;
	codings->count++;
	if (coefficients ==
			WP_COLOR_REPRESENTATION_SURFACE_V1_COEFFICIENTS_IDENTITY &&
		range == WP_COLOR_REPRESENTATION_SURFACE_V1_RANGE_FULL)
		codings->has_rgb = true;
	if (coefficients == WP_COLOR_REPRESENTATION_SURFACE_V1_COEFFICIENTS_BT709 &&
		range == WP_COLOR_REPRESENTATION_SURFACE_V1_RANGE_LIMITED)
		codings->has_video = true;
}

static void finish_codings(
	void *data, struct wp_color_representation_manager_v1 *manager) {
	(void)manager;
	struct codings *codings = data;
	codings->is_done = true;
}

// The answers follow at once, so it has to listen from the start.
static void bind_codings(void *data, struct wl_registry *registry,
	uint32_t name, const char *interface, uint32_t version) {
	static const struct wp_color_representation_manager_v1_listener listener = {
		.supported_alpha_mode = ignore_transparency,
		.supported_coefficients_and_ranges = count_coding,
		.done = finish_codings,
	};
	(void)version;
	struct codings *codings = data;
	if (strcmp(interface, "wp_color_representation_manager_v1") != 0)
		return;
	codings->manager = wl_registry_bind(
		registry, name, &wp_color_representation_manager_v1_interface, 1);
	(void)wp_color_representation_manager_v1_add_listener(
		codings->manager, &listener, codings);
}

static struct codings ask_for_codings(void) {
	static const struct wl_registry_listener listener = {
		.global = bind_codings,
		.global_remove = ignore_removal,
	};
	struct codings codings = {0};
	struct wl_registry *registry = wl_display_get_registry(app.display);
	assert_non_null(registry);
	(void)wl_registry_add_listener(registry, &listener, &codings);
	poop_app_sync(&app);
	wl_registry_destroy(registry);
	assert_non_null(codings.manager);
	wp_color_representation_manager_v1_destroy(codings.manager);
	return codings;
}

POOP_TEST(color_coding, normal, a_player_learns_what_works) {
	log_in();
	struct codings codings = ask_for_codings();
	assert_true(codings.is_done);
	assert_true(codings.has_rgb);
	assert_true(codings.has_video);
	log_out();
}

// Then a player has to convert its pictures itself.
POOP_TEST(color_coding, edge, without_vulkan_only_rgb_does) {
	log_in_without_vulkan();
	struct codings codings = ask_for_codings();
	assert_true(codings.is_done);
	assert_true(codings.has_rgb);
	assert_int_equal(codings.count, 1);
	assert_int_equal(look(), COLOR);
	log_out();
}

POOP_TEST(color_coding, failure, an_unknown_one_ends_only_the_app) {
	log_in();
	struct poop_app other;
	poop_app_start(&other, stage.display);
	struct wp_color_representation_manager_v1 *manager =
		poop_app_bind(&app, &wp_color_representation_manager_v1_interface, 1);
	struct wp_color_representation_surface_v1 *surface =
		wp_color_representation_manager_v1_get_surface(manager, window.surface);
	wp_color_representation_surface_v1_set_coefficients_and_range(surface,
		WP_COLOR_REPRESENTATION_SURFACE_V1_COEFFICIENTS_IDENTITY,
		WP_COLOR_REPRESENTATION_SURFACE_V1_RANGE_FULL);
	poop_app_draw(&window, WIDTH, HEIGHT);
	assert_false(app.is_broken);
	assert_int_equal(look(), COLOR);
	wp_color_representation_surface_v1_set_coefficients_and_range(
		surface, UNKNOWN, WP_COLOR_REPRESENTATION_SURFACE_V1_RANGE_FULL);
	poop_app_sync(&app);
	assert_true(app.is_broken);
	poop_app_sync(&other);
	assert_false(other.is_broken);
	wp_color_representation_surface_v1_destroy(surface);
	wp_color_representation_manager_v1_destroy(manager);
	poop_app_stop(&other);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(color_space, normal, wide_colors_are_converted),
		POOP_CASE(color_space, edge, those_of_the_monitor_stay),
		POOP_CASE(color_space, edge, offered_only_if_we_can_convert),
		POOP_CASE(color_space, failure, an_unknown_one_ends_only_the_app),
		POOP_CASE(color_coding, normal, a_player_learns_what_works),
		POOP_CASE(color_coding, edge, without_vulkan_only_rgb_does),
		POOP_CASE(color_coding, failure, an_unknown_one_ends_only_the_app),
	};
	return POOP_RUN(cases);
}
