#include "poopwm/platform/sandbox.h"

#include "poopwm/core/protocol.h"
#include "poopwm/platform/xwayland.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_security_context_v1.h>

#include <stdbool.h>
#include <stddef.h>
#include <xwayland-shell-v1-protocol.h>

// libwayland asks this before it tells an app about something, and again when
// the app takes it.
static bool may_see(const struct wl_client *client,
	const struct wl_global *global, void *data) {
	struct wlr_security_context_manager_v1 *manager = data;
	if (wl_global_get_interface(global) == &xwayland_shell_v1_interface)
		return poop_xwayland_is_server(client);
	return poop_protocol_is_harmless(wl_global_get_interface(global)->name) ||
		wlr_security_context_manager_v1_lookup_client(manager, client) == NULL;
}

bool poop_sandbox_offer(struct wl_display *display) {
	struct wlr_security_context_manager_v1 *manager =
		wlr_security_context_manager_v1_create(display);
	if (manager == NULL)
		return false;
	wl_display_set_global_filter(display, may_see, manager);
	return true;
}
