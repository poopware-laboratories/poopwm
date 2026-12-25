#include "poopwm/platform/popup.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>

#include <stddef.h>
#include <stdlib.h>

// wlroots destroys it together with what it belongs to. So both trees are there
// for as long as it can do anything.
struct popup {
	struct wlr_xdg_popup *popup;
	struct wlr_output_layout *layout;
	struct wlr_scene_tree *parent;
	struct wlr_scene_tree *tree;
	struct wl_listener commit;
	struct wl_listener reposition;
	struct wl_listener new_popup;
	struct wl_listener destroy;
};

// Moves, flips or shrinks it until the monitor has room for it, as far as the
// app allows that. This also tells the app.
static void keep_on_monitor(struct popup *popup) {
	int x = 0;
	int y = 0;
	(void)wlr_scene_node_coords(&popup->parent->node, &x, &y);
	struct wlr_output *output =
		wlr_output_layout_output_at(popup->layout, x, y);
	if (output != NULL) {
		struct wlr_box room = {0, 0, 0, 0};
		wlr_output_layout_get_box(popup->layout, output, &room);
		room.x -= x;
		room.y -= y;
		wlr_xdg_positioner_rules_unconstrain_box(&popup->popup->scheduled.rules,
			&room, &popup->popup->scheduled.geometry);
	}
	wlr_xdg_surface_schedule_configure(popup->popup->base);
}

static void handle_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct popup *popup = wl_container_of(listener, popup, commit);
	if (popup->popup->base->initial_commit)
		keep_on_monitor(popup);
}

static void handle_reposition(struct wl_listener *listener, void *data) {
	(void)data;
	struct popup *popup = wl_container_of(listener, popup, reposition);
	if (popup->popup->base->initialized)
		keep_on_monitor(popup);
}

static void handle_new_popup(struct wl_listener *listener, void *data) {
	struct popup *popup = wl_container_of(listener, popup, new_popup);
	poop_popup_show(data, popup->tree, popup->layout);
}

// The tree goes later, together with the surface.
static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->reposition.link);
	wl_list_remove(&popup->new_popup.link);
	wl_list_remove(&popup->destroy.link);
	free(popup);
}

void poop_popup_show(struct wlr_xdg_popup *xdg_popup,
	struct wlr_scene_tree *tree, struct wlr_output_layout *layout) {
	struct wlr_xdg_surface *base = xdg_popup->base;
	struct popup *popup = calloc(1, sizeof(*popup));
	if (popup != NULL)
		popup->tree = wlr_scene_xdg_surface_create(tree, base);
	if (popup == NULL || popup->tree == NULL) {
		free(popup);
		wl_resource_post_no_memory(xdg_popup->resource);
		return;
	}
	popup->popup = xdg_popup;
	popup->layout = layout;
	popup->parent = tree;
	popup->commit.notify = handle_commit;
	wl_signal_add(&base->surface->events.commit, &popup->commit);
	popup->reposition.notify = handle_reposition;
	wl_signal_add(&xdg_popup->events.reposition, &popup->reposition);
	popup->new_popup.notify = handle_new_popup;
	wl_signal_add(&base->events.new_popup, &popup->new_popup);
	popup->destroy.notify = handle_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}
