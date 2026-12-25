// Smaller protocols, for the apps in tests: areas of one color, transparency,
// when a picture was visible, where monitors are, additions to Wayland, asking
// for the focus, and dialogs that belong to another app's window.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_EXTRAS_H
#define POOP_EXTRAS_H

#include <stdbool.h>
#include <stdint.h>

struct poop_app;
struct poop_app_window;
struct wl_fixes;
struct wl_output;
struct wl_registry;
struct wp_alpha_modifier_surface_v1;
struct wp_alpha_modifier_v1;
struct wp_presentation;
struct wp_single_pixel_buffer_manager_v1;
struct xdg_activation_v1;
struct xdg_wm_dialog_v1;
struct zxdg_exported_v1;
struct zxdg_exported_v2;
struct zxdg_exporter_v1;
struct zxdg_exporter_v2;
struct zxdg_imported_v1;
struct zxdg_imported_v2;
struct zxdg_importer_v1;
struct zxdg_importer_v2;
struct zxdg_output_manager_v1;
struct zxdg_output_v1;

enum { POOP_TOKEN_SIZE = 64 };

// Both versions of the protocol for dialogs that belong to another app's
// window. An app shares one window and uses one of another app.
struct poop_foreign {
	struct zxdg_exporter_v1 *older_exporter;
	struct zxdg_exporter_v2 *exporter;
	struct zxdg_importer_v1 *older_importer;
	struct zxdg_importer_v2 *importer;
	struct zxdg_exported_v1 *older_exported;
	struct zxdg_exported_v2 *exported;
	struct zxdg_imported_v1 *older_imported;
	struct zxdg_imported_v2 *imported;
	char handle[POOP_TOKEN_SIZE]; // of the shared window
	bool is_gone; // the window of the other app
};

struct poop_extras {
	struct wp_single_pixel_buffer_manager_v1 *pixels;
	struct wp_alpha_modifier_v1 *transparency;
	struct wp_presentation *presentation;
	uint32_t clock; // which one the times are from
	struct zxdg_output_manager_v1 *places;
	struct wl_fixes *fixes;
	struct xdg_activation_v1 *activation;
	struct poop_foreign foreign;
	struct xdg_wm_dialog_v1 *dialogs;
	struct wl_output *monitors[4]; // in the order in which they came
	int monitor_count;
};

// What happened to a picture.
struct poop_showing {
	int shown; // how often it became visible: 0 or 1
	int discarded; // how often it did not: 0 or 1
	uint64_t nanoseconds; // when, on the clock of the compositor
};

// Where a monitor is, and how much fits on it.
struct poop_place {
	struct zxdg_output_v1 *watch;
	int x;
	int y;
	int width;
	int height;
	char name[32];
};

// Connects it to a protocol, if it is one of these.
void poop_extras_bind(struct poop_extras *extras, struct wl_registry *registry,
	uint32_t name, const char *interface);

void poop_extras_finish(struct poop_extras *extras);

// Fills the window with one color that is this opaque, from 0 to 1.
void poop_app_fill(struct poop_app_window *window, int width, int height,
	uint32_t color, double opacity);

// Lets the caller change how opaque a window is. The caller destroys it.
struct wp_alpha_modifier_surface_v1 *poop_app_watch_opacity(
	struct poop_app_window *window);

// Draws the window again, and finds out when that is visible.
void poop_app_draw_and_watch(
	struct poop_app_window *window, struct poop_showing *showing);

// Finds out where a monitor is, and then whenever that changes.
void poop_app_find_monitor(
	struct poop_app *app, struct wl_output *monitor, struct poop_place *place);

void poop_app_forget_monitor(struct poop_place *place);

// Gets a text of up to POOP_TOKEN_SIZE that lets another app ask for the focus.
// The reason is the event with this serial, or none if that is 0.
void poop_app_ask_for_token(struct poop_app *app, uint32_t serial, char *token);

void poop_app_ask_for_focus(struct poop_app_window *window, const char *token);

// Lets other apps open dialogs over this window, through version 1 or 2 of the
// protocol. app->extras.foreign.handle is what they need for that.
void poop_app_share(struct poop_app_window *window, int version);

// Lets a window belong to the shared one with this handle.
void poop_app_belong_to(
	struct poop_app_window *window, const char *handle, int version);

// Lets this dialog block the window that it belongs to.
void poop_app_block_owner(struct poop_app_window *dialog);

// Lets it no longer do that.
void poop_app_unblock_owner(struct poop_app_window *dialog);

#endif
