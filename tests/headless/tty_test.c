// After a switch back to our TTY, logind first says so and then gives us the
// GPU. Without a GPU, a pretended one shows when wlroots looks for monitors.
#include "poop_test.h"

#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/backend.h>
#include <wlr/backend/drm.h>
#include <wlr/backend/session.h>

#include <drm.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

struct libseat;

static struct {
	int refusals; // how often it is not ours yet, or -1 for never
	int scans; // for monitors
} gpu;

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
int __wrap_drmIsMaster(int fd);
int __wrap_drmIsMaster(int fd) {
	(void)fd;
	if (gpu.refusals == 0)
		return 1;
	if (gpu.refusals > 0)
		gpu.refusals--;
	return 0;
}

drmModeResPtr __wrap_drmModeGetResources(int fd);
drmModeResPtr __wrap_drmModeGetResources(int fd) {
	(void)fd;
	static drmModeRes none;
	gpu.scans++;
	return &none;
}

void __wrap_drmModeFreeResources(drmModeResPtr resources);
void __wrap_drmModeFreeResources(drmModeResPtr resources) { (void)resources; }

char *__wrap_drmGetDeviceNameFromFd2(int fd);
char *__wrap_drmGetDeviceNameFromFd2(int fd) {
	(void)fd;
	return strdup("/dev/dri/pretended");
}

drmVersionPtr __wrap_drmGetVersion(int fd);
drmVersionPtr __wrap_drmGetVersion(int fd) {
	(void)fd;
	static char name[] = "pretended";
	static drmVersion version = {.name = name};
	return &version;
}

void __wrap_drmFreeVersion(drmVersionPtr version);
void __wrap_drmFreeVersion(drmVersionPtr version) { (void)version; }

int __wrap_drmGetCap(int fd, uint64_t capability, uint64_t *value);
int __wrap_drmGetCap(int fd, uint64_t capability, uint64_t *value) {
	(void)fd;
	*value = capability == DRM_CAP_PRIME
		? DRM_PRIME_CAP_IMPORT | DRM_PRIME_CAP_EXPORT
		: 1;
	return 0;
}

int __wrap_drmSetClientCap(int fd, uint64_t capability, uint64_t value);
int __wrap_drmSetClientCap(int fd, uint64_t capability, uint64_t value) {
	(void)fd;
	(void)capability;
	(void)value;
	return 0;
}

int __wrap_libseat_close_device(struct libseat *seat, int device);
int __wrap_libseat_close_device(struct libseat *seat, int device) {
	(void)seat;
	(void)device;
	return 0;
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

struct tty {
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wlr_session session;
	struct wlr_device *device;
	struct wlr_backend *backend;
	int pipe_end; // The device has the other one, on which nothing arrives.
};

static void begin(struct tty *tty) {
	gpu.refusals = 0;
	*tty = (struct tty){.display = wl_display_create()};
	assert_non_null(tty->display);
	tty->loop = wl_display_get_event_loop(tty->display);
	tty->session.event_loop = tty->loop;
	tty->session.active = true;
	wl_list_init(&tty->session.devices);
	wl_signal_init(&tty->session.events.active);
	wl_signal_init(&tty->session.events.add_drm_card);
	wl_signal_init(&tty->session.events.destroy);
	int ends[2] = {-1, -1};
	assert_int_equal(pipe(ends), 0);
	tty->pipe_end = ends[1];
	tty->device = calloc(1, sizeof(*tty->device));
	assert_non_null(tty->device);
	tty->device->fd = ends[0];
	wl_signal_init(&tty->device->events.change);
	wl_signal_init(&tty->device->events.remove);
	wl_list_insert(&tty->session.devices, &tty->device->link);
	tty->backend = wlr_drm_backend_create(&tty->session, tty->device, NULL);
	assert_non_null(tty->backend);
}

static void finish(struct tty *tty) {
	wlr_backend_destroy(tty->backend);
	close(tty->pipe_end);
	wl_display_destroy(tty->display);
}

static void show(struct tty *tty, bool is_ours) {
	tty->session.active = is_ours;
	wl_signal_emit_mutable(&tty->session.events.active, NULL);
}

static void switch_back(struct tty *tty, int refusals) {
	show(tty, false);
	gpu.refusals = refusals;
	gpu.scans = 0;
	show(tty, true);
}

// The limit is only for a mistake. It has to be much longer than wlroots waits.
static void wait_for_a_scan(const struct tty *tty) {
	for (int i = 0; i < 2000 && gpu.scans == 0; i++)
		(void)wl_event_loop_dispatch(tty->loop, 10);
}

// Before that, the kernel refuses every mode, and we would take a wrong one.
POOP_TEST(tty_back, normal, monitors_wait_until_the_gpu_is_ours) {
	struct tty tty;
	begin(&tty);
	switch_back(&tty, 3);
	assert_int_equal(gpu.scans, 0);
	wait_for_a_scan(&tty);
	assert_int_equal(gpu.scans, 1);
	assert_int_equal(gpu.refusals, 0);
	finish(&tty);
}

POOP_TEST(tty_back, edge, leaving_again_ends_the_wait) {
	struct tty tty;
	begin(&tty);
	switch_back(&tty, 1);
	assert_int_equal(gpu.scans, 0);
	show(&tty, false);
	for (int i = 0; i < 5; i++)
		(void)wl_event_loop_dispatch(tty.loop, 10);
	assert_int_equal(gpu.scans, 0);
	gpu.refusals = 0;
	show(&tty, true);
	assert_int_equal(gpu.scans, 1);
	finish(&tty);
}

// The kernel tells about them at any time.
POOP_TEST(tty_back, edge, a_new_monitor_waits_too) {
	struct tty tty;
	begin(&tty);
	switch_back(&tty, 3);
	struct wlr_device_change_event event = {.type = WLR_DEVICE_HOTPLUG};
	wl_signal_emit_mutable(&tty.device->events.change, &event);
	assert_int_equal(gpu.scans, 0);
	wait_for_a_scan(&tty);
	assert_int_equal(gpu.scans, 1);
	wl_signal_emit_mutable(&tty.device->events.change, &event);
	assert_int_equal(gpu.scans, 2);
	finish(&tty);
}

// Whoever has the GPU instead may keep it. Trying is better than a black
// screen.
POOP_TEST(tty_back, failure, the_wait_has_an_end) {
	struct tty tty;
	begin(&tty);
	switch_back(&tty, -1);
	assert_int_equal(gpu.scans, 0);
	wait_for_a_scan(&tty);
	assert_int_equal(gpu.scans, 1);
	finish(&tty);
}

// The timer must not outlive the GPU.
POOP_TEST(tty_back, failure, the_gpu_may_be_gone_meanwhile) {
	struct tty tty;
	begin(&tty);
	switch_back(&tty, -1);
	assert_int_equal(gpu.scans, 0);
	wl_signal_emit_mutable(&tty.device->events.remove, NULL);
	for (int i = 0; i < 5; i++)
		(void)wl_event_loop_dispatch(tty.loop, 10);
	assert_int_equal(gpu.scans, 0);
	close(tty.pipe_end);
	wl_display_destroy(tty.display);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(tty_back, normal, monitors_wait_until_the_gpu_is_ours),
		POOP_CASE(tty_back, edge, leaving_again_ends_the_wait),
		POOP_CASE(tty_back, edge, a_new_monitor_waits_too),
		POOP_CASE(tty_back, failure, the_wait_has_an_end),
		POOP_CASE(tty_back, failure, the_gpu_may_be_gone_meanwhile),
	};
	return POOP_RUN(cases);
}
