// An app with windows, in the same process as the compositor, so that a test
// decides who does what when.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_APP_H
#define POOP_APP_H

#include "exchange.h"
#include "extras.h"
#include "scaling.h"

#include <stdbool.h>
#include <stdint.h>

struct wl_buffer;
struct wl_client;
struct wl_compositor;
struct wl_display;
struct wl_interface;
struct wl_keyboard;
struct wl_output;
struct wl_pointer;
struct wl_proxy;
struct wl_registry;
struct wl_seat;
struct wl_shm;
struct wl_surface;
struct xdg_dialog_v1;
struct xdg_popup;
struct xdg_surface;
struct xdg_toplevel;
struct xdg_wm_base;
struct zxdg_decoration_manager_v1;
struct zxdg_toplevel_decoration_v1;

struct poop_app {
	struct wl_display *server; // the compositor's display
	struct wl_client *client; // how the compositor sees the app, or NULL
	struct wl_display *display; // how the app sees the compositor
	bool is_broken; // the compositor has ended the connection
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct xdg_wm_base *shell;
	struct zxdg_decoration_manager_v1 *decorations;
	struct wl_proxy *older_decorations; // the same from KDE
	struct wl_pointer *pointer; // NULL without a mouse
	struct wl_keyboard *keyboard; // NULL without one
	struct wl_surface *pointed; // has the pointer, or NULL
	int x; // of the pointer in it
	int y;
	struct wl_surface *focused; // has the keyboard, or NULL
	int entries; // how often it got the keyboard
	uint32_t serial; // of the last input
	char keys[128]; // such as "+30 -30 "
	char typed[32]; // the text that these keys make
	char *layout; // of the keyboard, or NULL if it has none
	uint32_t depressed; // modifiers, as the compositor reports them
	uint32_t latched;
	uint32_t locked;
	uint32_t group;
	int repetitions; // of a held key, per second
	char clicks[128]; // such as "+272 -272 "
	int frames; // how often the pointer has done something
	struct wl_surface *cursor; // its picture of the cursor, or NULL
	struct wl_buffer *cursor_buffer;
	uint32_t older_mode; // what KDE's protocol says about title bars
	struct poop_exchange exchange;
	struct poop_scaling scaling;
	struct poop_extras extras;
	struct poop_app_window *windows; // all that are open, newest first
};

// A window or a menu.
struct poop_app_window {
	struct poop_app *app;
	struct poop_app_window *next; // in app->windows, or NULL
	struct wl_surface *surface;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel; // NULL for a menu
	struct xdg_popup *popup; // NULL for a window
	struct zxdg_toplevel_decoration_v1 *decoration; // or NULL
	struct xdg_dialog_v1 *dialog; // or NULL, see poop_app_block_owner()
	struct wl_buffer *buffer;
	uint32_t color; // what it draws: 0xRRGGBB
	int x; // of a menu, where the compositor wants it
	int y;
	int width; // what the compositor wants
	int height;
	int configures; // how often it has said so
	int bounds_width; // the most that makes sense, or 0
	int bounds_height;
	bool is_active;
	bool is_tiled;
	bool is_fullscreen;
	bool is_resizing; // the user is doing it now
	bool can_be_fullscreen; // if it asks for that
	bool is_asked_to_close;
	int capability_count; // how much else the compositor could do
	uint32_t decoration_mode; // 0 if the compositor said nothing
	struct poop_window_scaling scaling;
};

// Connects an app to the compositor.
void poop_app_start(struct poop_app *app, struct wl_display *server);

// The same through a socket that leads there. The app closes it.
void poop_app_start_at(
	struct poop_app *app, struct wl_display *server, int socket);

// Loses the connection without a word. The test still has to stop the app.
void poop_app_crash(struct poop_app *app);

// Closes all windows and ends the connection.
void poop_app_stop(struct poop_app *app);

// Until both have read all that the other one has said.
void poop_app_sync(struct poop_app *app);

// Something else that the compositor offers, in exactly this version. The
// caller destroys it.
void *poop_app_bind(struct poop_app *app, const struct wl_interface *interface,
	uint32_t version);

// A picture of one color. The caller destroys it.
struct wl_buffer *poop_app_paint(
	struct poop_app *app, int width, int height, uint32_t color);

// The same with columns of one pixel, in turn in this color and in black.
struct wl_buffer *poop_app_paint_columns(
	struct poop_app *app, int width, int height, uint32_t color);

// Shows it in the window, and destroys the one before.
void poop_app_show_picture(
	struct poop_app_window *window, struct wl_buffer *buffer);

// Uses a square of this size as the cursor.
void poop_app_set_cursor(struct poop_app *app, int size);

// Creates a window, but draws nothing yet.
void poop_app_prepare(struct poop_app *app, struct poop_app_window *window);

// Creates a window, and draws it in the size that the compositor wants.
void poop_app_open(
	struct poop_app *app, struct poop_app_window *window, uint32_t color);

// Creates a window that belongs to another one of the app, or to none if owner
// is NULL. If the compositor leaves the size to the app, it draws it in this
// one.
void poop_app_open_dialog(struct poop_app *app, struct poop_app_window *owner,
	struct poop_app_window *dialog, uint32_t color, int width, int height);

// The same for the shared window of another app, see poop_app_share().
void poop_app_open_foreign_dialog(struct poop_app *app, const char *handle,
	int version, struct poop_app_window *dialog, uint32_t color, int width,
	int height);

// Creates a window that can't be resized. A length of 0 is free.
void poop_app_open_fixed(struct poop_app *app, struct poop_app_window *window,
	uint32_t color, int width, int height);

// Creates a menu of this size below the point at x and y of its parent. grab
// means that it closes with a click elsewhere. If the compositor does not say
// where the menu goes, it stays empty.
void poop_app_open_menu(struct poop_app_window *parent,
	struct poop_app_window *menu, int x, int y, int width, int height,
	bool grab);

// Wants a menu to be elsewhere, below the point at x and y of its parent.
void poop_app_move_menu(struct poop_app_window *menu, int x, int y);

// Draws one color in this size.
void poop_app_draw(struct poop_app_window *window, int width, int height);

// Draws the window in this size, and around it a black shadow.
void poop_app_draw_with_shadow(
	struct poop_app_window *window, int width, int height, int shadow);

// Asks for a title bar of its own.
void poop_app_ask_for_title_bar(struct poop_app_window *window);

// Asks for all of the space that windows can have.
void poop_app_maximize(struct poop_app_window *window);

// Lets the window follow the mouse, because of the event with this serial.
void poop_app_move(struct poop_app_window *window, uint32_t serial);

// The same for some of its sides, a value of xdg_toplevel_resize_edge.
void poop_app_resize(
	struct poop_app_window *window, uint32_t serial, uint32_t sides);

// Tells how small and how large it can be. The next picture brings that along.
void poop_app_set_limits(struct poop_app_window *window, int min_width,
	int min_height, int max_width, int max_height);

// Asks to cover the monitor, or to do so no longer.
void poop_app_set_fullscreen(
	struct poop_app_window *window, bool is_fullscreen);

// Creates a window that asks for that from the start.
void poop_app_open_fullscreen(
	struct poop_app *app, struct poop_app_window *window, uint32_t color);

// The same as the two above, but for the monitor that the app names.
void poop_app_cover(struct poop_app_window *window, struct wl_output *monitor);
void poop_app_open_covering(struct poop_app *app,
	struct poop_app_window *window, uint32_t color, struct wl_output *monitor);

// Creates a window that shows this token before its first picture, as an app
// does that another one has started.
void poop_app_open_with_token(struct poop_app *app,
	struct poop_app_window *window, uint32_t color, const char *token);

// Draws nothing any more, so that the window disappears.
void poop_app_hide(struct poop_app_window *window);

// Announces a hidden window again. It still has to be drawn.
void poop_app_show(struct poop_app_window *window);

// Destroys the window, but not its menus, which is a mistake.
void poop_app_forget_menus(struct poop_app_window *window);

// Destroys the window or menu.
void poop_app_close(struct poop_app_window *window);

#endif
