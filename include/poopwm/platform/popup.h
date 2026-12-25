#ifndef POOPWM_PLATFORM_POPUP_H
#define POOPWM_PLATFORM_POPUP_H

struct wlr_output_layout;
struct wlr_scene_tree;
struct wlr_xdg_popup;

// Shows a menu, a tooltip or the like of an app, and those that it opens in
// turn. The origin of tree is that of the window it belongs to. It stays on the
// monitor of that window if the app allows it. It is gone as soon as the app or
// tree is.
void poop_popup_show(struct wlr_xdg_popup *popup, struct wlr_scene_tree *tree,
	struct wlr_output_layout *layout);

#endif
