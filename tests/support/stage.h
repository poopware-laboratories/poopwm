// A compositor without its server: monitors, keyboards and mice that exist only
// here, and the windows that apps open there.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_STAGE_H
#define POOP_STAGE_H

#include "poopwm/core/shortcut.h"

#include <stdint.h>

struct poop_input;
struct poop_windows;
struct wl_display;
struct wlr_allocator;
struct wlr_backend;
struct wlr_output;
struct wlr_output_layout;
struct wlr_renderer;
struct wlr_scene;
struct wlr_scene_output_layout;

struct poop_stage {
	struct wl_display *display;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_output_layout *layout;
	struct wlr_scene *scene;
	struct wlr_scene_output_layout *scene_layout;
	struct poop_input *input;
	struct poop_windows *windows; // NULL before poop_stage_open()
	enum poop_shortcut unhandled; // the last one that is not about windows
};

// Everything that windows need, but not the windows.
void poop_stage_prepare(struct poop_stage *stage);

// Also creates the windows.
void poop_stage_open(struct poop_stage *stage);

// Apps have to be gone. Unplugs all devices.
void poop_stage_close(struct poop_stage *stage);

// To the right of the others.
struct wlr_output *poop_stage_add_monitor(
	struct poop_stage *stage, int width, int height);

void poop_stage_resize_monitor(
	struct wlr_output *monitor, int width, int height);

void poop_stage_scale_monitor(struct wlr_output *monitor, float scale);

// Shows what has changed on all monitors that are on, as the server does at
// each frame, and tells the apps that they can draw the next one.
void poop_stage_draw(struct poop_stage *stage);

// What can be seen on this monitor, without the cursor, row by row. The last
// three bytes are the color: 0x..RRGGBB. The caller frees it. It draws
// everything again, so look once if you need many pixels.
uint32_t *poop_stage_look(struct poop_stage *stage, struct wlr_output *monitor);

// What can be seen in this pixel, without the cursor: 0xRRGGBB.
uint32_t poop_stage_color(
	struct poop_stage *stage, struct wlr_output *monitor, int x, int y);

// How wide the cursor is there. 0 if it can't be seen.
int poop_stage_cursor_width(const struct wlr_output *monitor);

#endif
