// Part of a poopwm-x11 for tests, which loses patience ten times as fast.
#include <wayland-server-core.h>

enum { TIMES = 10 };

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
int __real_wl_event_source_timer_update(
	struct wl_event_source *source, int delay_ms);
int __wrap_wl_event_source_timer_update(
	struct wl_event_source *source, int delay_ms);
int __wrap_wl_event_source_timer_update(
	struct wl_event_source *source, int delay_ms) {
	return __real_wl_event_source_timer_update(source, delay_ms / TIMES);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names
