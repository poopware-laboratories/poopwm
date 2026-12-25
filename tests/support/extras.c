#include "extras.h"

#include "app.h"
#include "poop_test.h"

#include <wayland-client-protocol.h>

#include <alpha-modifier-v1-client-protocol.h>
#include <presentation-time-client-protocol.h>
#include <single-pixel-buffer-v1-client-protocol.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <viewporter-client-protocol.h>
#include <xdg-activation-v1-client-protocol.h>
#include <xdg-dialog-v1-client-protocol.h>
#include <xdg-foreign-unstable-v1-client-protocol.h>
#include <xdg-foreign-unstable-v2-client-protocol.h>
#include <xdg-output-unstable-v1-client-protocol.h>

static void handle_clock(
	void *data, struct wp_presentation *presentation, uint32_t clock) {
	(void)presentation;
	struct poop_extras *extras = data;
	extras->clock = clock;
}

static const struct wp_presentation_listener presentation_listener = {
	.clock_id = handle_clock,
};

static void bind_foreign(struct poop_foreign *foreign,
	struct wl_registry *registry, uint32_t name, const char *interface) {
	if (strcmp(interface, "zxdg_exporter_v1") == 0)
		foreign->older_exporter =
			wl_registry_bind(registry, name, &zxdg_exporter_v1_interface, 1);
	if (strcmp(interface, "zxdg_exporter_v2") == 0)
		foreign->exporter =
			wl_registry_bind(registry, name, &zxdg_exporter_v2_interface, 1);
	if (strcmp(interface, "zxdg_importer_v1") == 0)
		foreign->older_importer =
			wl_registry_bind(registry, name, &zxdg_importer_v1_interface, 1);
	if (strcmp(interface, "zxdg_importer_v2") == 0)
		foreign->importer =
			wl_registry_bind(registry, name, &zxdg_importer_v2_interface, 1);
}

static void finish_foreign(const struct poop_foreign *foreign) {
	if (foreign->older_imported != NULL)
		zxdg_imported_v1_destroy(foreign->older_imported);
	if (foreign->imported != NULL)
		zxdg_imported_v2_destroy(foreign->imported);
	if (foreign->older_exported != NULL)
		zxdg_exported_v1_destroy(foreign->older_exported);
	if (foreign->exported != NULL)
		zxdg_exported_v2_destroy(foreign->exported);
	if (foreign->older_importer != NULL)
		zxdg_importer_v1_destroy(foreign->older_importer);
	if (foreign->importer != NULL)
		zxdg_importer_v2_destroy(foreign->importer);
	if (foreign->older_exporter != NULL)
		zxdg_exporter_v1_destroy(foreign->older_exporter);
	if (foreign->exporter != NULL)
		zxdg_exporter_v2_destroy(foreign->exporter);
}

void poop_extras_bind(struct poop_extras *extras, struct wl_registry *registry,
	uint32_t name, const char *interface) {
	bind_foreign(&extras->foreign, registry, name, interface);
	if (strcmp(interface, "wp_single_pixel_buffer_manager_v1") == 0)
		extras->pixels = wl_registry_bind(
			registry, name, &wp_single_pixel_buffer_manager_v1_interface, 1);
	if (strcmp(interface, "wp_alpha_modifier_v1") == 0)
		extras->transparency = wl_registry_bind(
			registry, name, &wp_alpha_modifier_v1_interface, 1);
	if (strcmp(interface, "wp_presentation") == 0) {
		extras->presentation =
			wl_registry_bind(registry, name, &wp_presentation_interface, 2);
		(void)wp_presentation_add_listener(
			extras->presentation, &presentation_listener, extras);
	}
	if (strcmp(interface, "zxdg_output_manager_v1") == 0)
		extras->places = wl_registry_bind(
			registry, name, &zxdg_output_manager_v1_interface, 3);
	if (strcmp(interface, "wl_fixes") == 0)
		extras->fixes =
			wl_registry_bind(registry, name, &wl_fixes_interface, 1);
	if (strcmp(interface, "xdg_activation_v1") == 0)
		extras->activation =
			wl_registry_bind(registry, name, &xdg_activation_v1_interface, 1);
	if (strcmp(interface, "xdg_wm_dialog_v1") == 0)
		extras->dialogs =
			wl_registry_bind(registry, name, &xdg_wm_dialog_v1_interface, 1);
	if (strcmp(interface, "wl_output") == 0 && extras->monitor_count < 4)
		extras->monitors[extras->monitor_count++] =
			wl_registry_bind(registry, name, &wl_output_interface, 4);
}

void poop_extras_finish(struct poop_extras *extras) {
	finish_foreign(&extras->foreign);
	for (int i = 0; i < extras->monitor_count; i++)
		wl_output_release(extras->monitors[i]);
	if (extras->dialogs != NULL)
		xdg_wm_dialog_v1_destroy(extras->dialogs);
	if (extras->activation != NULL)
		xdg_activation_v1_destroy(extras->activation);
	if (extras->fixes != NULL)
		wl_fixes_destroy(extras->fixes);
	if (extras->places != NULL)
		zxdg_output_manager_v1_destroy(extras->places);
	if (extras->presentation != NULL)
		wp_presentation_destroy(extras->presentation);
	if (extras->transparency != NULL)
		wp_alpha_modifier_v1_destroy(extras->transparency);
	if (extras->pixels != NULL)
		wp_single_pixel_buffer_manager_v1_destroy(extras->pixels);
	*extras = (struct poop_extras){0};
}

// One of the three parts of color, as the protocol wants it.
static uint32_t scale_part(uint32_t color, unsigned shift, double opacity) {
	return (uint32_t)((color >> shift & 0xffU) / 255.0 * opacity * UINT32_MAX);
}

void poop_app_fill(struct poop_app_window *window, int width, int height,
	uint32_t color, double opacity) {
	struct poop_app *app = window->app;
	assert_non_null(app->extras.pixels);
	assert_non_null(app->scaling.viewporter);
	if (window->scaling.viewport == NULL)
		window->scaling.viewport = wp_viewporter_get_viewport(
			app->scaling.viewporter, window->surface);
	assert_non_null(window->scaling.viewport);
	wp_viewport_set_destination(window->scaling.viewport, width, height);
	poop_app_show_picture(window,
		wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(
			app->extras.pixels, scale_part(color, 16, opacity),
			scale_part(color, 8, opacity), scale_part(color, 0, opacity),
			(uint32_t)(opacity * UINT32_MAX)));
}

struct wp_alpha_modifier_surface_v1 *poop_app_watch_opacity(
	struct poop_app_window *window) {
	assert_non_null(window->app->extras.transparency);
	struct wp_alpha_modifier_surface_v1 *opacity =
		wp_alpha_modifier_v1_get_surface(
			window->app->extras.transparency, window->surface);
	assert_non_null(opacity);
	return opacity;
}

static void ignore_sync_output(void *data,
	struct wp_presentation_feedback *feedback, struct wl_output *monitor) {
	(void)data;
	(void)feedback;
	(void)monitor;
}

static void handle_shown(void *data, struct wp_presentation_feedback *feedback,
	uint32_t seconds_high, uint32_t seconds_low, uint32_t nanoseconds,
	uint32_t refresh, uint32_t sequence_high, uint32_t sequence_low,
	uint32_t flags) {
	(void)refresh;
	(void)sequence_high;
	(void)sequence_low;
	(void)flags;
	struct poop_showing *showing = data;
	showing->shown++;
	uint64_t seconds = (uint64_t)seconds_high << 32U | seconds_low;
	showing->nanoseconds = seconds * 1000000000U + nanoseconds;
	wp_presentation_feedback_destroy(feedback);
}

static void handle_discarded(
	void *data, struct wp_presentation_feedback *feedback) {
	struct poop_showing *showing = data;
	showing->discarded++;
	wp_presentation_feedback_destroy(feedback);
}

static const struct wp_presentation_feedback_listener feedback_listener = {
	.sync_output = ignore_sync_output,
	.presented = handle_shown,
	.discarded = handle_discarded,
};

void poop_app_draw_and_watch(
	struct poop_app_window *window, struct poop_showing *showing) {
	*showing = (struct poop_showing){0};
	assert_non_null(window->app->extras.presentation);
	struct wp_presentation_feedback *feedback = wp_presentation_feedback(
		window->app->extras.presentation, window->surface);
	assert_non_null(feedback);
	(void)wp_presentation_feedback_add_listener(
		feedback, &feedback_listener, showing);
	poop_app_draw(window, window->width, window->height);
}

static void handle_position(
	void *data, struct zxdg_output_v1 *watch, int32_t x, int32_t y) {
	(void)watch;
	struct poop_place *place = data;
	place->x = x;
	place->y = y;
}

static void handle_size(
	void *data, struct zxdg_output_v1 *watch, int32_t width, int32_t height) {
	(void)watch;
	struct poop_place *place = data;
	place->width = width;
	place->height = height;
}

static void ignore_done(void *data, struct zxdg_output_v1 *watch) {
	(void)data;
	(void)watch;
}

static void handle_name(
	void *data, struct zxdg_output_v1 *watch, const char *name) {
	(void)watch;
	struct poop_place *place = data;
	int length = snprintf(place->name, sizeof(place->name), "%s", name);
	assert_int_in_range(length, 1, sizeof(place->name) - 1);
}

static void ignore_description(
	void *data, struct zxdg_output_v1 *watch, const char *description) {
	(void)data;
	(void)watch;
	(void)description;
}

static const struct zxdg_output_v1_listener place_listener = {
	.logical_position = handle_position,
	.logical_size = handle_size,
	.done = ignore_done,
	.name = handle_name,
	.description = ignore_description,
};

void poop_app_find_monitor(
	struct poop_app *app, struct wl_output *monitor, struct poop_place *place) {
	*place = (struct poop_place){0};
	assert_non_null(app->extras.places);
	place->watch =
		zxdg_output_manager_v1_get_xdg_output(app->extras.places, monitor);
	assert_non_null(place->watch);
	(void)zxdg_output_v1_add_listener(place->watch, &place_listener, place);
	poop_app_sync(app);
}

void poop_app_forget_monitor(struct poop_place *place) {
	zxdg_output_v1_destroy(place->watch);
	*place = (struct poop_place){0};
}

static void handle_token(
	void *data, struct xdg_activation_token_v1 *request, const char *token) {
	(void)request;
	assert_true(strlen(token) < POOP_TOKEN_SIZE);
	(void)snprintf(data, POOP_TOKEN_SIZE, "%s", token);
}

static const struct xdg_activation_token_v1_listener token_listener = {
	.done = handle_token,
};

void poop_app_ask_for_token(
	struct poop_app *app, uint32_t serial, char *token) {
	token[0] = '\0';
	struct xdg_activation_token_v1 *request =
		xdg_activation_v1_get_activation_token(app->extras.activation);
	assert_non_null(request);
	(void)xdg_activation_token_v1_add_listener(request, &token_listener, token);
	if (serial != 0)
		xdg_activation_token_v1_set_serial(request, serial, app->seat);
	if (app->windows != NULL)
		xdg_activation_token_v1_set_surface(request, app->windows->surface);
	xdg_activation_token_v1_set_app_id(request, "test");
	xdg_activation_token_v1_commit(request);
	poop_app_sync(app);
	assert_true(app->is_broken || token[0] != '\0');
	xdg_activation_token_v1_destroy(request);
}

void poop_app_ask_for_focus(struct poop_app_window *window, const char *token) {
	xdg_activation_v1_activate(
		window->app->extras.activation, token, window->surface);
}

static void save_handle(struct poop_foreign *foreign, const char *handle) {
	(void)snprintf(foreign->handle, sizeof(foreign->handle), "%s", handle);
}

static void handle_older_handle(
	void *data, struct zxdg_exported_v1 *exported, const char *handle) {
	(void)exported;
	save_handle(data, handle);
}

static void handle_handle(
	void *data, struct zxdg_exported_v2 *exported, const char *handle) {
	(void)exported;
	save_handle(data, handle);
}

static const struct zxdg_exported_v1_listener older_exported_listener = {
	.handle = handle_older_handle,
};

static const struct zxdg_exported_v2_listener exported_listener = {
	.handle = handle_handle,
};

void poop_app_share(struct poop_app_window *window, int version) {
	struct poop_foreign *foreign = &window->app->extras.foreign;
	if (version == 1) {
		assert_non_null(foreign->older_exporter);
		foreign->older_exported =
			zxdg_exporter_v1_export(foreign->older_exporter, window->surface);
		(void)zxdg_exported_v1_add_listener(
			foreign->older_exported, &older_exported_listener, foreign);
	} else {
		assert_non_null(foreign->exporter);
		foreign->exported = zxdg_exporter_v2_export_toplevel(
			foreign->exporter, window->surface);
		(void)zxdg_exported_v2_add_listener(
			foreign->exported, &exported_listener, foreign);
	}
	poop_app_sync(window->app);
	assert_int_not_equal(strlen(foreign->handle), 0);
}

static void handle_older_end(void *data, struct zxdg_imported_v1 *imported) {
	(void)imported;
	struct poop_foreign *foreign = data;
	foreign->is_gone = true;
}

static void handle_end(void *data, struct zxdg_imported_v2 *imported) {
	(void)imported;
	struct poop_foreign *foreign = data;
	foreign->is_gone = true;
}

static const struct zxdg_imported_v1_listener older_imported_listener = {
	.destroyed = handle_older_end,
};

static const struct zxdg_imported_v2_listener imported_listener = {
	.destroyed = handle_end,
};

void poop_app_belong_to(
	struct poop_app_window *window, const char *handle, int version) {
	struct poop_foreign *foreign = &window->app->extras.foreign;
	if (version == 1) {
		assert_non_null(foreign->older_importer);
		foreign->older_imported =
			zxdg_importer_v1_import(foreign->older_importer, handle);
		(void)zxdg_imported_v1_add_listener(
			foreign->older_imported, &older_imported_listener, foreign);
		zxdg_imported_v1_set_parent_of(
			foreign->older_imported, window->surface);
		return;
	}
	assert_non_null(foreign->importer);
	foreign->imported =
		zxdg_importer_v2_import_toplevel(foreign->importer, handle);
	(void)zxdg_imported_v2_add_listener(
		foreign->imported, &imported_listener, foreign);
	zxdg_imported_v2_set_parent_of(foreign->imported, window->surface);
}

void poop_app_block_owner(struct poop_app_window *dialog) {
	assert_non_null(dialog->app->extras.dialogs);
	if (dialog->dialog == NULL)
		dialog->dialog = xdg_wm_dialog_v1_get_xdg_dialog(
			dialog->app->extras.dialogs, dialog->toplevel);
	xdg_dialog_v1_set_modal(dialog->dialog);
	poop_app_sync(dialog->app);
}

void poop_app_unblock_owner(struct poop_app_window *dialog) {
	xdg_dialog_v1_unset_modal(dialog->dialog);
	poop_app_sync(dialog->app);
}
