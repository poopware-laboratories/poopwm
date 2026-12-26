#ifndef POOPWM_PLATFORM_WINDOWS_H
#define POOPWM_PLATFORM_WINDOWS_H

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"

#include <stdbool.h>

struct poop_input;
struct wl_display;
struct wlr_output;
struct wlr_output_layout;
struct wlr_scene;

// The windows of apps: where they are, which one has the focus, and their
// borders.
struct poop_windows;

// Offers windows to apps, and shows them in scene, on the monitors in layout.
// The one with the focus gets the keys of input. On error, *out is NULL.
enum poop_error poop_windows_create(struct poop_windows **out,
	struct wl_display *display, struct wlr_scene *scene,
	struct wlr_output_layout *layout, struct poop_input *input);

// The user starts this program now. Its first window will open on the workspace
// where they are, even if they go on to another one. Returns the token that it
// needs for that, see activation.h. It is valid until the next call. NULL if
// there is no randomness, and then the program opens where the user is.
const char *poop_windows_note_start(
	struct poop_windows *windows, const char *program);

// Does what a shortcut stands for. False if that is not about windows.
bool poop_windows_handle(
	struct poop_windows *windows, enum poop_shortcut shortcut);

// The user has clicked there. Gives the focus to that window, or to an empty
// monitor.
void poop_windows_click(struct poop_windows *windows, double x, double y);

// The user has pressed a button there to move or resize a window. That gets the
// focus. If it floats, it follows the mouse until they release the button. A
// tile goes to its new place then, and an area shows that before. False if
// there is nothing to move or resize, and nothing has happened.
bool poop_windows_grip(
	struct poop_windows *windows, enum poop_grip grip, double x, double y);

// Whether this monitor shows a fullscreen window now.
bool poop_windows_cover(
	const struct poop_windows *windows, const struct wlr_output *output);

// Whether that window wants its pictures shown at once, even if they tear.
bool poop_windows_tear(
	const struct poop_windows *windows, const struct wlr_output *output);

// Call this when all apps are disconnected, before anything that the windows
// were created with is destroyed. NULL is allowed.
void poop_windows_destroy(struct poop_windows *windows);

#endif
