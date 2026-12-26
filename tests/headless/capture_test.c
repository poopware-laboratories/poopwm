// A program that takes pictures of the screen, such as grim, or shares it, such
// as OBS. It works the same with the newer and the older protocol for that.
#include "poopwm/platform/capture.h"

#include "app.h"
#include "devices.h"
#include "poop_test.h"
#include "stage.h"

#include <wayland-client-protocol.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <wlr/types/wlr_output.h>

#include <drm_fourcc.h>
#include <ext-image-capture-source-v1-client-protocol.h>
#include <ext-image-copy-capture-v1-client-protocol.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>
#include <wlr-export-dmabuf-unstable-v1-client-protocol.h>
#include <wlr-screencopy-unstable-v1-client-protocol.h>

enum { RED = 0xcc2222, GREEN = 0x22cc22, CURSOR = 0xffffff };

enum protocol { NEWER, OLDER, PROTOCOLS };

enum { MOST_FORMATS = 8 };

struct program {
	struct poop_app app;
	struct ext_output_image_capture_source_manager_v1 *sources;
	struct ext_image_copy_capture_manager_v1 *newer;
	struct zwlr_screencopy_manager_v1 *older;
	struct zwlr_export_dmabuf_manager_v1 *exporter;
};

// The part of a picture between two corners. The second one is outside.
struct part {
	int left;
	int top;
	int right;
	int bottom;
};

// What a program sees of a monitor, again and again if it wants to.
struct view {
	struct program *program;
	struct wl_output *monitor;
	struct ext_image_capture_source_v1 *source; // these three: NEWER only
	struct ext_image_copy_capture_session_v1 *session;
	struct ext_image_copy_capture_frame_v1 *frame;
	struct zwlr_screencopy_frame_v1 *older_frame; // OLDER only
	struct wl_buffer *buffer; // the last picture, or NULL
	uint32_t *pixels;
	size_t size; // of pixels, in bytes
	enum protocol protocol;
	int width; // that a picture has to have
	int height;
	uint32_t format; // of the next picture
	uint32_t formats[MOST_FORMATS]; // that the program can choose from
	int format_count;
	struct part changes; // around all that is new in the last picture
	bool has_cursor;
	bool is_asked; // for a picture, which may not be there yet
	bool is_ready;
	bool has_failed;
	bool is_over; // there won't be any more pictures
};

static struct poop_stage stage;
static struct wlr_output *monitor;
static struct poop_app app;
static struct poop_app_window window; // of app
static struct program program;
static int calls_until_failure; // of calloc, or 0 for never

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
void *__real_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_calloc(size_t count, size_t size) {
	bool fails = calls_until_failure == 1;
	if (calls_until_failure > 0)
		calls_until_failure--;
	return fails ? NULL : __real_calloc(count, size);
}
// NOLINTEND(bugprone-reserved-identifier): ld --wrap dictates these names

static void start_program(struct program *started) {
	*started = (struct program){0};
	struct poop_app *by = &started->app;
	poop_app_start(by, stage.display);
	started->sources = poop_app_bind(
		by, &ext_output_image_capture_source_manager_v1_interface, 1);
	started->newer =
		poop_app_bind(by, &ext_image_copy_capture_manager_v1_interface, 1);
	started->older =
		poop_app_bind(by, &zwlr_screencopy_manager_v1_interface, 3);
	started->exporter =
		poop_app_bind(by, &zwlr_export_dmabuf_manager_v1_interface, 1);
}

static void stop_program(struct program *stopped) {
	zwlr_export_dmabuf_manager_v1_destroy(stopped->exporter);
	zwlr_screencopy_manager_v1_destroy(stopped->older);
	ext_image_copy_capture_manager_v1_destroy(stopped->newer);
	ext_output_image_capture_source_manager_v1_destroy(stopped->sources);
	poop_app_stop(&stopped->app);
}

static void log_in(void) {
	poop_stage_open(&stage);
	monitor = poop_stage_add_monitor(&stage, 200, 100);
	poop_plug_mouse(stage.backend, 0);
	start_program(&program);
	poop_app_start(&app, stage.display);
	poop_app_open(&app, &window, RED);
}

static void log_out(void) {
	poop_app_stop(&app);
	stop_program(&program);
	poop_stage_close(&stage);
}

static void handle_size(void *data,
	struct ext_image_copy_capture_session_v1 *session, uint32_t width,
	uint32_t height) {
	(void)session;
	struct view *view = data;
	view->width = (int)width;
	view->height = (int)height;
}

static void handle_format(void *data,
	struct ext_image_copy_capture_session_v1 *session, uint32_t format) {
	(void)session;
	struct view *view = data;
	assert_int_in_range(view->format_count, 0, MOST_FORMATS - 1);
	view->formats[view->format_count++] = format;
	view->format = format;
}

static void ignore_device(void *data,
	struct ext_image_copy_capture_session_v1 *session,
	struct wl_array *device) {
	(void)data;
	(void)session;
	(void)device;
}

static void ignore_gpu_format(void *data,
	struct ext_image_copy_capture_session_v1 *session, uint32_t format,
	struct wl_array *modifiers) {
	(void)data;
	(void)session;
	(void)format;
	(void)modifiers;
}

static void ignore_done(
	void *data, struct ext_image_copy_capture_session_v1 *session) {
	(void)data;
	(void)session;
}

static void handle_stopped(
	void *data, struct ext_image_copy_capture_session_v1 *session) {
	(void)session;
	struct view *view = data;
	view->is_over = true;
}

static const struct ext_image_copy_capture_session_v1_listener
	session_listener = {
		.buffer_size = handle_size,
		.shm_format = handle_format,
		.dmabuf_device = ignore_device,
		.dmabuf_format = ignore_gpu_format,
		.done = ignore_done,
		.stopped = handle_stopped,
};

static int least(int one, int other) { return one < other ? one : other; }

static int most(int one, int other) { return one > other ? one : other; }

static void add_change(struct view *view, int x, int y, int width, int height) {
	struct part *changes = &view->changes;
	if (changes->right == 0)
		*changes = (struct part){.left = x, .top = y};
	changes->left = least(changes->left, x);
	changes->top = least(changes->top, y);
	changes->right = most(changes->right, x + width);
	changes->bottom = most(changes->bottom, y + height);
}

static void end(struct view *view, bool is_ready) {
	assert_true(view->is_asked);
	assert_false(view->is_ready);
	assert_false(view->has_failed);
	view->is_asked = false;
	view->is_ready = is_ready;
	view->has_failed = !is_ready;
}

static void ignore_transform(void *data,
	struct ext_image_copy_capture_frame_v1 *frame, uint32_t transform) {
	(void)data;
	(void)frame;
	assert_int_equal(transform, WL_OUTPUT_TRANSFORM_NORMAL);
}

static void handle_damage(void *data,
	struct ext_image_copy_capture_frame_v1 *frame, int32_t x, int32_t y,
	int32_t width, int32_t height) {
	(void)frame;
	add_change(data, x, y, width, height);
}

static void ignore_time(void *data,
	struct ext_image_copy_capture_frame_v1 *frame, uint32_t seconds_high,
	uint32_t seconds, uint32_t nanoseconds) {
	(void)data;
	(void)frame;
	(void)seconds_high;
	(void)seconds;
	(void)nanoseconds;
}

static void handle_ready(
	void *data, struct ext_image_copy_capture_frame_v1 *frame) {
	(void)frame;
	end(data, true);
}

static void handle_failed(void *data,
	struct ext_image_copy_capture_frame_v1 *frame, uint32_t reason) {
	(void)frame;
	(void)reason;
	end(data, false);
}

static const struct ext_image_copy_capture_frame_v1_listener frame_listener = {
	.transform = ignore_transform,
	.damage = handle_damage,
	.presentation_time = ignore_time,
	.ready = handle_ready,
	.failed = handle_failed,
};

static void handle_older_buffer(void *data,
	struct zwlr_screencopy_frame_v1 *frame, uint32_t format, uint32_t width,
	uint32_t height, uint32_t stride) {
	(void)frame;
	assert_int_equal(stride, width * sizeof(uint32_t));
	struct view *view = data;
	view->formats[0] = format;
	view->format_count = 1;
	view->format = format;
	view->width = (int)width;
	view->height = (int)height;
}

static void ignore_flags(
	void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags) {
	(void)data;
	(void)frame;
	assert_int_equal(flags, 0);
}

static void handle_older_ready(void *data,
	struct zwlr_screencopy_frame_v1 *frame, uint32_t seconds_high,
	uint32_t seconds, uint32_t nanoseconds) {
	(void)frame;
	(void)seconds_high;
	(void)seconds;
	(void)nanoseconds;
	end(data, true);
}

// Before we ask for a picture, it means that there can't be any.
static void handle_older_failed(
	void *data, struct zwlr_screencopy_frame_v1 *frame) {
	(void)frame;
	struct view *view = data;
	if (view->is_asked)
		end(view, false);
	else
		view->is_over = true;
}

static void handle_older_damage(void *data,
	struct zwlr_screencopy_frame_v1 *frame, uint32_t x, uint32_t y,
	uint32_t width, uint32_t height) {
	(void)frame;
	add_change(data, (int)x, (int)y, (int)width, (int)height);
}

static void ignore_older_gpu_format(void *data,
	struct zwlr_screencopy_frame_v1 *frame, uint32_t format, uint32_t width,
	uint32_t height) {
	(void)data;
	(void)frame;
	(void)format;
	(void)width;
	(void)height;
}

static void ignore_older_done(
	void *data, struct zwlr_screencopy_frame_v1 *frame) {
	(void)data;
	(void)frame;
}

static const struct zwlr_screencopy_frame_v1_listener older_listener = {
	.buffer = handle_older_buffer,
	.flags = ignore_flags,
	.ready = handle_older_ready,
	.failed = handle_older_failed,
	.damage = handle_older_damage,
	.linux_dmabuf = ignore_older_gpu_format,
	.buffer_done = ignore_older_done,
};

static void start_older_frame(struct view *view) {
	view->older_frame = zwlr_screencopy_manager_v1_capture_output(
		view->program->older, view->has_cursor, view->monitor);
	assert_non_null(view->older_frame);
	(void)zwlr_screencopy_frame_v1_add_listener(
		view->older_frame, &older_listener, view);
	poop_app_sync(&view->program->app);
}

// Finds out how large a picture of this monitor is, but takes none yet.
static void aim(struct view *view, struct program *by, enum protocol protocol,
	int which, bool has_cursor) {
	assert_int_in_range(which, 0, by->app.extras.monitor_count - 1);
	*view = (struct view){.program = by,
		.protocol = protocol,
		.monitor = by->app.extras.monitors[which],
		.has_cursor = has_cursor};
	if (protocol == OLDER) {
		start_older_frame(view);
		return;
	}
	view->source = ext_output_image_capture_source_manager_v1_create_source(
		by->sources, view->monitor);
	assert_non_null(view->source);
	uint32_t options = has_cursor
		? EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS
		: 0;
	view->session = ext_image_copy_capture_manager_v1_create_session(
		by->newer, view->source, options);
	assert_non_null(view->session);
	(void)ext_image_copy_capture_session_v1_add_listener(
		view->session, &session_listener, view);
	poop_app_sync(&by->app);
}

static void forget_picture(struct view *view) {
	if (view->buffer == NULL)
		return;
	wl_buffer_destroy(view->buffer);
	view->buffer = NULL;
	assert_int_equal(munmap(view->pixels, view->size), 0);
}

static void make_picture(struct view *view) {
	forget_picture(view);
	assert_int_in_range(view->width, 1, 1000);
	assert_int_in_range(view->height, 1, 1000);
	if (view->format != WL_SHM_FORMAT_ARGB8888)
		assert_int_equal(view->format, WL_SHM_FORMAT_XRGB8888);
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	assert_non_null(runtime_dir);
	char path[256];
	(void)snprintf(path, sizeof(path), "%s/capture-XXXXXX", runtime_dir);
	int file = mkstemp(path);
	assert_true(file >= 0);
	assert_int_equal(unlink(path), 0);
	int row = view->width * (int)sizeof(uint32_t);
	view->size = (size_t)row * (size_t)view->height;
	assert_int_equal(ftruncate(file, (off_t)view->size), 0);
	view->pixels =
		mmap(NULL, view->size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
	if (view->pixels == MAP_FAILED)
		fail_msg("could not map a picture");
	struct wl_shm_pool *pool =
		wl_shm_create_pool(view->program->app.shm, file, (int32_t)view->size);
	(void)close(file);
	view->buffer = wl_shm_pool_create_buffer(
		pool, 0, view->width, view->height, row, view->format);
	wl_shm_pool_destroy(pool);
}

static void ask_newer(struct view *view) {
	if (view->frame != NULL)
		ext_image_copy_capture_frame_v1_destroy(view->frame);
	view->frame = ext_image_copy_capture_session_v1_create_frame(view->session);
	assert_non_null(view->frame);
	(void)ext_image_copy_capture_frame_v1_add_listener(
		view->frame, &frame_listener, view);
	ext_image_copy_capture_frame_v1_attach_buffer(view->frame, view->buffer);
	ext_image_copy_capture_frame_v1_damage_buffer(
		view->frame, 0, 0, view->width, view->height);
	ext_image_copy_capture_frame_v1_capture(view->frame);
}

// Asks for a picture. A program that shares the screen wants only_news: after
// the first picture, the next one comes once there is something new. The newer
// protocol always works like that.
static void ask(struct view *view, bool only_news) {
	if (view->protocol == OLDER && view->buffer != NULL) {
		zwlr_screencopy_frame_v1_destroy(view->older_frame);
		start_older_frame(view);
	}
	make_picture(view);
	view->is_asked = true;
	view->is_ready = false;
	view->has_failed = false;
	view->changes = (struct part){0};
	if (view->protocol == NEWER)
		ask_newer(view);
	else if (only_news)
		zwlr_screencopy_frame_v1_copy_with_damage(
			view->older_frame, view->buffer);
	else
		zwlr_screencopy_frame_v1_copy(view->older_frame, view->buffer);
	poop_app_sync(&view->program->app);
}

static void draw(void) {
	poop_stage_draw(&stage);
	poop_app_sync(&program.app);
}

// Asks for a picture that has to come with the next frame.
static void get(struct view *view, bool only_news) {
	ask(view, only_news);
	assert_true(view->is_asked);
	draw();
	poop_app_sync(&view->program->app);
	assert_true(view->is_ready);
}

static void look_away(struct view *view) {
	forget_picture(view);
	if (view->protocol == OLDER) {
		zwlr_screencopy_frame_v1_destroy(view->older_frame);
	} else {
		if (view->frame != NULL)
			ext_image_copy_capture_frame_v1_destroy(view->frame);
		ext_image_copy_capture_session_v1_destroy(view->session);
		ext_image_capture_source_v1_destroy(view->source);
	}
	poop_app_sync(&view->program->app);
}

// What the picture shows there: 0xRRGGBB.
static uint32_t color(const struct view *view, int x, int y) {
	assert_int_in_range(x, 0, view->width - 1);
	assert_int_in_range(y, 0, view->height - 1);
	return view->pixels[y * view->width + x] & 0xffffffU;
}

static void check_size(const struct view *view, int width, int height) {
	assert_int_equal(view->width, width);
	assert_int_equal(view->height, height);
}

// Whether the picture shows the monitor as it is now, looking at some pixels.
static void compare(const struct view *view, struct wlr_output *with) {
	assert_int_in_range(view->width, 1, with->width);
	assert_int_in_range(view->height, 1, with->height);
	uint32_t *pixels = poop_stage_look(&stage, with);
	for (int y = 0; y < view->height; y += 7)
		for (int x = 0; x < view->width; x += 7)
			assert_int_equal(
				color(view, x, y), pixels[y * with->width + x] & 0xffffffU);
	free(pixels);
}

POOP_TEST(screenshot, normal, it_shows_one_monitor) {
	log_in();
	struct wlr_output *other = poop_stage_add_monitor(&stage, 60, 40);
	poop_app_sync(&program.app);
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		check_size(&view, 200, 100);
		get(&view, false);
		assert_int_equal(color(&view, 100, 50), RED);
		compare(&view, monitor);
		look_away(&view);

		aim(&view, &program, protocol, 1, false);
		check_size(&view, 60, 40);
		get(&view, false);
		assert_int_not_equal(color(&view, 30, 20), RED);
		compare(&view, other);
		look_away(&view);
	}
	log_out();
}

// A monitor can show the cursor by itself, which costs less. After a picture
// with the cursor, wlroots goes back to that once the cursor changes. Until
// then, it is on every picture.
POOP_TEST(screenshot, normal, the_program_decides_about_the_cursor) {
	log_in();
	poop_move_mouse_home(0);
	poop_move_mouse(0, 50, 50);
	poop_app_sync(&app);
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		poop_app_set_cursor(&app, 10);
		struct view view;
		aim(&view, &program, protocol, 0, false);
		get(&view, false);
		assert_int_equal(color(&view, 55, 55), RED);
		look_away(&view);

		aim(&view, &program, protocol, 0, true);
		get(&view, false);
		assert_int_equal(color(&view, 55, 55), CURSOR);
		assert_int_equal(color(&view, 70, 70), RED);
		look_away(&view);
	}
	log_out();
}

POOP_TEST(screenshot, edge, it_is_sharp_at_any_scale) {
	log_in();
	poop_stage_scale_monitor(monitor, 2);
	poop_app_sync(&app);
	poop_app_draw(&window, window.width, window.height);
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		check_size(&view, 200, 100);
		get(&view, false);
		assert_int_equal(color(&view, 190, 90), RED);
		compare(&view, monitor);
		look_away(&view);
	}
	log_out();
}

static void handle_cancel(
	void *data, struct zwlr_export_dmabuf_frame_v1 *frame, uint32_t reason) {
	(void)frame;
	uint32_t *answer = data;
	*answer = reason;
}

static void refuse_frame(void *data, struct zwlr_export_dmabuf_frame_v1 *frame,
	uint32_t width, uint32_t height, uint32_t x, uint32_t y, uint32_t flags,
	uint32_t frame_flags, uint32_t format, uint32_t modifier_high,
	uint32_t modifier_low, uint32_t objects) {
	(void)data;
	(void)frame;
	(void)width;
	(void)height;
	(void)x;
	(void)y;
	(void)flags;
	(void)frame_flags;
	(void)format;
	(void)modifier_high;
	(void)modifier_low;
	(void)objects;
	fail_msg("there is no GPU here");
}

static const struct zwlr_export_dmabuf_frame_v1_listener export_listener = {
	.frame = refuse_frame,
	.cancel = handle_cancel,
};

// The program has to learn that, or it would wait forever.
POOP_TEST(screenshot, edge, without_a_gpu_there_is_none_in_its_memory) {
	log_in();
	enum { NO_ANSWER = 99 };
	uint32_t answer = NO_ANSWER;
	struct zwlr_export_dmabuf_frame_v1 *frame =
		zwlr_export_dmabuf_manager_v1_capture_output(
			program.exporter, 0, program.app.extras.monitors[0]);
	assert_non_null(frame);
	(void)zwlr_export_dmabuf_frame_v1_add_listener(
		frame, &export_listener, &answer);
	poop_app_sync(&program.app);
	assert_int_equal(answer, NO_ANSWER);
	draw();
	assert_int_equal(
		answer, ZWLR_EXPORT_DMABUF_FRAME_V1_CANCEL_REASON_TEMPORARY);
	zwlr_export_dmabuf_frame_v1_destroy(frame);
	log_out();
}

POOP_TEST(screenshot, failure, the_monitor_goes) {
	log_in();
	int which = 0;
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, which, true);
		ask(&view, false);
		wlr_output_destroy(monitor);
		poop_app_sync(&program.app);
		assert_true(view.has_failed);
		assert_int_equal(view.is_over, protocol == NEWER);
		look_away(&view);

		// The program may ask before it has heard of that.
		aim(&view, &program, protocol, which, false);
		assert_true(view.is_over);
		look_away(&view);

		monitor = poop_stage_add_monitor(&stage, 200, 100);
		poop_app_sync(&program.app);
		aim(&view, &program, protocol, ++which, false);
		get(&view, false);
		assert_int_equal(color(&view, 100, 50), RED);
		look_away(&view);
	}
	log_out();
}

// Otherwise, the monitor would never again show the cursor by itself, nor the
// picture of a game that covers it.
POOP_TEST(screenshot, failure, a_crash_in_the_middle_harms_nobody) {
	log_in();
	poop_unplug_mouse(0); // because a cursor in the picture forbids it, too
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct program other;
		start_program(&other);
		struct view view;
		aim(&view, &other, protocol, 0, true);
		ask(&view, false);
		assert_int_equal(monitor->software_cursor_locks, 1);
		assert_false(wlr_output_is_direct_scanout_allowed(monitor));
		poop_app_crash(&other.app);
		draw();
		assert_int_equal(monitor->software_cursor_locks, 0);
		assert_true(wlr_output_is_direct_scanout_allowed(monitor));
		look_away(&view);
		stop_program(&other);

		aim(&view, &program, protocol, 0, false);
		get(&view, false);
		assert_int_equal(color(&view, 100, 50), RED);
		look_away(&view);
	}
	log_out();
}

// Then, there is no picture, but nothing worse.
POOP_TEST(screenshot, failure, a_shortage_ends_at_most_the_program) {
	log_in();
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		int calls = 0;
		bool has_worked = false;
		while (!has_worked && calls < 100) {
			struct program other;
			start_program(&other);
			calls_until_failure = ++calls;
			struct view view;
			aim(&view, &other, protocol, 0, true);
			has_worked = calls_until_failure > 0;
			calls_until_failure = 0;
			if (has_worked)
				check_size(&view, 200, 100);
			look_away(&view);
			stop_program(&other);
			assert_false(app.is_broken);

			aim(&view, &program, protocol, 0, false);
			get(&view, false);
			assert_int_equal(color(&view, 100, 50), RED);
			look_away(&view);
		}
		assert_int_in_range(calls, 2, 99);
	}
	log_out();
}

POOP_TEST(screenshot, failure, a_shortage_at_the_start_is_reported) {
	int calls = 0;
	bool has_worked = false;
	while (!has_worked && calls < 100) {
		struct wl_display *display = wl_display_create();
		assert_non_null(display);
		calls_until_failure = ++calls;
		bool is_offered = poop_capture_offer(display);
		has_worked = calls_until_failure > 0;
		calls_until_failure = 0;
		assert_int_equal(is_offered, has_worked);
		wl_display_destroy(display);
	}
	assert_int_in_range(calls, 5, 99);
}

POOP_TEST(screen_sharing, normal, a_picture_comes_with_each_change) {
	log_in();
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		get(&view, true);
		assert_int_equal(color(&view, 100, 50), RED);
		ask(&view, true);
		draw();
		draw();
		assert_true(view.is_asked);

		window.color = GREEN;
		poop_app_draw(&window, window.width, window.height);
		draw();
		assert_true(view.is_ready);
		assert_int_equal(color(&view, 100, 50), GREEN);

		// Something that changes before the program asks isn't lost either.
		window.color = RED;
		poop_app_draw(&window, window.width, window.height);
		draw();
		get(&view, true);
		assert_int_equal(color(&view, 100, 50), RED);
		look_away(&view);
	}
	log_out();
}

// Of the two windows, the one on the right changes.
POOP_TEST(screen_sharing, edge, the_program_learns_what_has_changed) {
	log_in();
	struct poop_app_window right;
	poop_app_open(&app, &right, RED);
	poop_app_sync(&app);
	poop_app_draw(&window, window.width, window.height);
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		get(&view, true);
		ask(&view, true);
		poop_app_draw(&right, right.width, right.height);
		draw();
		assert_true(view.is_ready);
		assert_int_in_range(view.changes.left, 100, 110);
		assert_int_in_range(view.changes.right, 190, 200);
		assert_int_in_range(view.changes.top, 0, 10);
		assert_int_in_range(view.changes.bottom, 90, 100);
		look_away(&view);
	}
	log_out();
}

POOP_TEST(screen_sharing, edge, several_programs_can_share_it) {
	log_in();
	struct program other;
	start_program(&other);
	struct view views[4];
	for (int i = 0; i < 4; i++) {
		aim(&views[i], i < 2 ? &program : &other, i % 2 == 0 ? NEWER : OLDER, 0,
			false);
		ask(&views[i], true);
	}
	draw();
	poop_app_sync(&other.app);
	for (int i = 0; i < 4; i++) {
		assert_true(views[i].is_ready);
		assert_int_equal(color(&views[i], 100, 50), RED);
	}
	look_away(&views[0]);
	look_away(&views[3]);
	window.color = GREEN;
	poop_app_draw(&window, window.width, window.height);
	for (int i = 1; i < 3; i++) {
		get(&views[i], true);
		assert_int_equal(color(&views[i], 100, 50), GREEN);
		look_away(&views[i]);
	}
	stop_program(&other);
	log_out();
}

// Otherwise, the program would get only a part, or something of others beside
// it.
POOP_TEST(screen_sharing, edge, the_monitor_gets_another_size) {
	log_in();
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		poop_stage_resize_monitor(monitor, 200, 100);
		struct view view;
		aim(&view, &program, protocol, 0, false);
		get(&view, true);
		ask(&view, true);
		poop_stage_resize_monitor(monitor, 120, 60);
		poop_app_sync(&app);
		poop_app_draw(&window, window.width, window.height);
		draw();
		assert_true(view.has_failed);
		get(&view, true);
		check_size(&view, 120, 60);
		assert_int_equal(color(&view, 110, 50), RED);
		look_away(&view);
	}
	log_out();
}

static void switch_monitor(bool is_on) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, is_on);
	assert_true(wlr_output_commit_state(monitor, &state));
	wlr_output_state_finish(&state);
	poop_app_sync(&program.app);
}

// With the newer protocol, the program can wait until it is on again. wlroots
// makes it black then, before anything is drawn.
POOP_TEST(screen_sharing, failure, the_monitor_is_switched_off) {
	log_in();
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		get(&view, true);
		ask(&view, true);
		switch_monitor(false);
		assert_false(view.is_ready);
		assert_int_equal(view.has_failed, protocol == OLDER);
		switch_monitor(true);
		assert_int_equal(view.is_ready, protocol == NEWER);
		get(&view, true);
		assert_int_equal(color(&view, 100, 50), RED);
		look_away(&view);
	}
	log_out();
}

// NOLINTBEGIN(bugprone-signed-bitwise): macros of libdrm
static const uint32_t eight_bits = DRM_FORMAT_XRGB8888;
static const uint32_t ten_bits = DRM_FORMAT_XRGB2101010;
// NOLINTEND(bugprone-signed-bitwise): macros of libdrm

// Changes how many bits the monitor has for each color.
static void change_depth(struct wlr_output *of, uint32_t format) {
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_render_format(&state, format);
	assert_true(wlr_output_commit_state(of, &state));
	wlr_output_state_finish(&state);
	assert_int_equal(of->render_format, format);
	draw();
}

static bool has_8_bits(const struct view *view) {
	for (int i = 0; i < view->format_count; i++)
		if (view->formats[i] == WL_SHM_FORMAT_XRGB8888 ||
			view->formats[i] == WL_SHM_FORMAT_ARGB8888)
			return true;
	return false;
}

// Many programs know no other pictures, such as browsers that share the screen.
POOP_TEST(capture_depth, normal, ten_bits_can_be_had_as_eight) {
	log_in();
	change_depth(monitor, ten_bits);
	for (enum protocol protocol = NEWER; protocol < PROTOCOLS; protocol++) {
		struct view view;
		aim(&view, &program, protocol, 0, false);
		assert_true(has_8_bits(&view));
		view.format = WL_SHM_FORMAT_XRGB8888;
		get(&view, false);
		assert_int_equal(color(&view, 100, 50), RED);
		look_away(&view);
	}
	log_out();
}

// The first format is the one that loses nothing.
POOP_TEST(capture_depth, edge, each_format_is_offered_once) {
	log_in();
	struct view view;
	aim(&view, &program, NEWER, 0, false);
	assert_int_equal(view.format_count, 1);
	assert_true(has_8_bits(&view));
	look_away(&view);
	change_depth(monitor, ten_bits);
	aim(&view, &program, NEWER, 0, false);
	assert_int_equal(view.format_count, 2);
	assert_int_equal(view.formats[0], WL_SHM_FORMAT_XRGB2101010);
	assert_int_equal(view.formats[1], WL_SHM_FORMAT_XRGB8888);
	look_away(&view);
	log_out();
}

// Such as when the monitor refuses ten bits after a change of its mode.
POOP_TEST(capture_depth, failure, sharing_survives_a_change_of_the_depth) {
	log_in();
	struct view view;
	aim(&view, &program, NEWER, 0, false);
	get(&view, true);
	const uint32_t depths[] = {ten_bits, eight_bits};
	for (size_t i = 0; i < sizeof(depths) / sizeof(depths[0]); i++) {
		view.format_count = 0;
		change_depth(monitor, depths[i]);
		poop_app_sync(&program.app);
		assert_false(view.is_over);
		assert_true(has_8_bits(&view));
		view.format = WL_SHM_FORMAT_XRGB8888;
		ask(&view, true);
		window.color = i == 0 ? GREEN : RED;
		poop_app_draw(&window, window.width, window.height);
		draw();
		poop_app_sync(&program.app);
		assert_true(view.is_ready);
		assert_int_equal(color(&view, 100, 50), window.color);
	}
	look_away(&view);
	log_out();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(screenshot, normal, it_shows_one_monitor),
		POOP_CASE(screenshot, normal, the_program_decides_about_the_cursor),
		POOP_CASE(screenshot, edge, it_is_sharp_at_any_scale),
		POOP_CASE(screenshot, edge, without_a_gpu_there_is_none_in_its_memory),
		POOP_CASE(screenshot, failure, the_monitor_goes),
		POOP_CASE(screenshot, failure, a_crash_in_the_middle_harms_nobody),
		POOP_CASE(screenshot, failure, a_shortage_ends_at_most_the_program),
		POOP_CASE(screenshot, failure, a_shortage_at_the_start_is_reported),
		POOP_CASE(screen_sharing, normal, a_picture_comes_with_each_change),
		POOP_CASE(screen_sharing, edge, the_program_learns_what_has_changed),
		POOP_CASE(screen_sharing, edge, several_programs_can_share_it),
		POOP_CASE(screen_sharing, edge, the_monitor_gets_another_size),
		POOP_CASE(screen_sharing, failure, the_monitor_is_switched_off),
		POOP_CASE(capture_depth, normal, ten_bits_can_be_had_as_eight),
		POOP_CASE(capture_depth, edge, each_format_is_offered_once),
		POOP_CASE(
			capture_depth, failure, sharing_survives_a_change_of_the_depth),
	};
	return POOP_RUN(cases);
}
