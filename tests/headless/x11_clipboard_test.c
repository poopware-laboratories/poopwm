// Copy and paste between X11 and Wayland apps, with the real Xwayland and our
// helper.
#include "clips.h"
#include "helper.h"
#include "poop_test.h"
#include "process.h"
#include "stage.h"
#include "x11_app.h"

#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

enum {
	LARGE = 1000003, // bytes, much more than fits into a pipe
	MANY = 300, // formats
	LONG = 5000, // more than the name of a format can have
	HASTY_MS = 500, // the patience of the hasty helper
};

static const char UTF8[] = "text/plain;charset=utf-8";

static struct poop_stage stage;
static struct poop_helper helper;
static struct poop_clips clips;

static void log_in_without_x11(void) {
	poop_stage_open(&stage);
	(void)poop_stage_add_monitor(&stage, 200, 100);
	poop_helper_start(&helper, stage.display, true);
	poop_clips_start(&clips, &helper);
}

static void log_in(void) {
	log_in_without_x11();
	poop_clips_start_x11(&clips);
}

// With a helper that loses patience much faster.
static void log_in_hastily(void) {
	char *usual = strdup(poop_require_env("POOPWM_X11_BINARY"));
	assert_non_null(usual);
	const char *hasty = poop_require_env("POOPWM_X11_HASTY_BINARY");
	assert_int_equal(setenv("POOPWM_X11_BINARY", hasty, 1), 0);
	log_in();
	assert_int_equal(setenv("POOPWM_X11_BINARY", usual, 1), 0);
	free(usual);
}

static void log_out(void) {
	poop_clips_stop(&clips);
	poop_helper_stop(&helper);
	poop_stage_close(&stage);
}

static void copy_x11(
	enum poop_clip_slot slot, const char *format, const char *text) {
	poop_clips_copy_x11(
		&clips, slot, format, text, text != NULL ? strlen(text) : 0);
}

static void copy_wayland(
	enum poop_clip_slot slot, const char *format, const char *text) {
	poop_clips_copy_wayland(
		&clips, slot, format, text, text != NULL ? strlen(text) : 0);
}

static void expect_text(struct poop_clip clip, const char *text) {
	assert_non_null(clip.format);
	assert_string_equal(clip.data, text);
}

static void expect_wayland(
	enum poop_clip_slot slot, const char *format, const char *text) {
	expect_text(poop_clips_paste_wayland(&clips, slot, format), text);
}

static void expect_x11(
	enum poop_clip_slot slot, const char *format, const char *text) {
	expect_text(poop_clips_paste_x11(&clips, slot, format), text);
}

// A picture in which no two parts look the same.
static char *paint(size_t length) {
	char *picture = malloc(length + 1);
	assert_non_null(picture);
	uint32_t state = 1;
	for (size_t i = 0; i < length; i++) {
		state = state * 1103515245U + 12345U;
		picture[i] = (char)(state >> 16U);
	}
	return picture;
}

static void expect_picture(
	struct poop_clip clip, const char *picture, size_t length) {
	assert_int_equal(clip.length, length);
	if (length > 0)
		assert_memory_equal(clip.data, picture, length);
}

POOP_TEST(x11_copy, normal, wayland_apps_can_paste_text) {
	log_in();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "Grüße");
	const char *types = clips.wayland.slots[POOP_CLIP_COPIED].types;
	assert_string_equal(types, "text/plain;charset=utf-8 text/plain ");
	expect_wayland(POOP_CLIP_COPIED, UTF8, "Grüße");
	expect_wayland(POOP_CLIP_COPIED, "text/plain", "Grüße");
	log_out();
}

POOP_TEST(x11_copy, normal, the_middle_button_has_its_own) {
	log_in();
	copy_x11(POOP_CLIP_SELECTED, "UTF8_STRING", "selected");
	assert_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	expect_wayland(POOP_CLIP_SELECTED, UTF8, "selected");
	expect_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	log_out();
}

// The X11 program sends at most 60000 bytes at once.
POOP_TEST(x11_copy, edge, pictures_of_any_size_arrive_whole) {
	log_in();
	const size_t sizes[] = {0, 1, 60000, 60001, 120000, LARGE};
	char *picture = paint(LARGE);
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		poop_clips_copy_x11(
			&clips, POOP_CLIP_COPIED, "image/png", picture, sizes[i]);
		assert_string_equal(
			clips.wayland.slots[POOP_CLIP_COPIED].types, "image/png ");
		struct poop_clip clip =
			poop_clips_paste_wayland(&clips, POOP_CLIP_COPIED, "image/png");
		expect_picture(clip, picture, sizes[i]);
	}
	free(picture);
	log_out();
}

POOP_TEST(x11_copy, edge, two_can_be_read_at_once) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_x11(&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	poop_clips_copy_x11(
		&clips, POOP_CLIP_SELECTED, "image/png", picture + 1, LARGE - 1);
	int copied = poop_clips_ask_wayland(&clips, POOP_CLIP_COPIED, "image/png");
	int selected =
		poop_clips_ask_wayland(&clips, POOP_CLIP_SELECTED, "image/png");
	expect_picture(
		poop_clips_take_wayland(&clips, selected), picture + 1, LARGE - 1);
	expect_picture(poop_clips_take_wayland(&clips, copied), picture, LARGE);
	free(picture);
	log_out();
}

// Some X11 apps end if the window that they write to is gone.
POOP_TEST(x11_copy, edge, the_reader_can_leave_early) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_x11(&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	int fd = poop_clips_ask_wayland(&clips, POOP_CLIP_COPIED, "image/png");
	size_t *sent = &clips.x11.slots[POOP_CLIP_COPIED].sent;
	POOP_CLIPS_UNTIL(&clips, *sent > 0);
	assert_true(*sent < LARGE);
	close(fd);
	POOP_CLIPS_UNTIL(&clips, *sent == LARGE);
	expect_picture(
		poop_clips_paste_wayland(&clips, POOP_CLIP_COPIED, "image/png"),
		picture, LARGE);
	free(picture);
	log_out();
}

// Such as less, which waits for the user.
POOP_TEST(x11_copy, edge, the_reader_can_take_its_time) {
	log_in_hastily();
	char *picture = paint(LARGE);
	poop_clips_copy_x11(&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	int fd = poop_clips_ask_wayland(&clips, POOP_CLIP_COPIED, "image/png");
	POOP_CLIPS_UNTIL(&clips, clips.x11.slots[POOP_CLIP_COPIED].sent > 0);
	poop_clips_sync(&clips);
	assert_int_equal(poll(NULL, 0, 2 * HASTY_MS), 0);
	expect_picture(poop_clips_take_wayland(&clips, fd), picture, LARGE);
	free(picture);
	log_out();
}

POOP_TEST(x11_copy, failure, it_goes_with_its_app) {
	log_in();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	assert_non_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	poop_x11_app_stop(&clips.observer);
	xcb_destroy_window(clips.x11.app.x11, clips.x11.window);
	POOP_CLIPS_UNTIL(
		&clips, clips.wayland.slots[POOP_CLIP_COPIED].offer == NULL);
	poop_x11_app_start(&clips.observer, &helper);
	log_out();
}

POOP_TEST(x11_copy, failure, what_nobody_else_knows_cannot_be_pasted) {
	log_in();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "older");
	copy_x11(POOP_CLIP_COPIED, "_SOMETHING_INTERNAL", "newer");
	assert_non_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	assert_string_equal(clips.wayland.slots[POOP_CLIP_COPIED].types, "");
	struct poop_clip clip =
		poop_clips_paste_wayland(&clips, POOP_CLIP_COPIED, UTF8);
	assert_null(clip.format);
	log_out();
}

// What is too long for the connection to poopwm would end that.
POOP_TEST(x11_copy, failure, too_many_formats_do_no_harm) {
	log_in();
	xcb_connection_t *x11 = clips.x11.app.x11;
	xcb_atom_t list[MANY];
	char name[LONG + 1];
	for (int i = 0; i < MANY; i++) {
		memset(name, '/', LONG);
		name[LONG] = '\0';
		if (i > 0)
			(void)snprintf(name, sizeof(name), "test/useless-%d", i);
		xcb_intern_atom_reply_t *reply = poop_x11_app_wait(&clips.x11.app,
			xcb_intern_atom(x11, 0, (uint16_t)strlen(name), name).sequence);
		assert_non_null(reply);
		list[i] = reply->atom;
		free(reply);
	}
	list[1] = poop_x11_app_atom(&clips.x11.app, "UTF8_STRING");
	clips.x11.list = list;
	clips.x11.list_length = MANY;
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	expect_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	log_out();
}

POOP_TEST(x11_copy, failure, an_app_can_refuse_to_hand_it_over) {
	log_in();
	helper.patience_ms = 2000; // less than that of the helper
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	clips.x11.refuses = true;
	struct poop_clip clip =
		poop_clips_paste_wayland(&clips, POOP_CLIP_COPIED, UTF8);
	assert_null(clip.format);
	clips.x11.refuses = false;
	expect_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	log_out();
}

// Until the helper has a part that it can't get rid of.
static void wait_for_full_pipe(void) {
	const size_t *sent = &clips.x11.slots[POOP_CLIP_COPIED].sent;
	POOP_CLIPS_UNTIL(&clips, *sent > 0);
	size_t before = 0;
	do {
		before = *sent;
		poop_clips_sync(&clips);
		poop_clips_sync(&clips);
	} while (*sent != before);
	assert_true(before < LARGE);
}

// It says twice that the data is there, and writes the next part too early.
POOP_TEST(x11_copy, failure, breaking_the_rules_does_not_mix_up_the_data) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_x11(&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	int fd = poop_clips_ask_wayland(&clips, POOP_CLIP_COPIED, "image/png");
	wait_for_full_pipe();
	xcb_connection_t *x11 = clips.x11.app.x11;
	const xcb_selection_notify_event_t event = {
		.response_type = XCB_SELECTION_NOTIFY,
		.requestor = clips.x11.slots[POOP_CLIP_COPIED].reader,
		.selection = poop_x11_app_atom(&clips.x11.app, "CLIPBOARD"),
		.target = poop_x11_app_atom(&clips.x11.app, "image/png"),
		.property = clips.x11.slots[POOP_CLIP_COPIED].property,
	};
	char bytes[32] = {0};
	memcpy(bytes, &event, sizeof(event));
	xcb_change_property(x11, XCB_PROP_MODE_REPLACE, event.requestor,
		event.property, event.target, 8, 5, "wrong");
	xcb_send_event(x11, 0, event.requestor, 0, bytes);
	poop_clips_sync(&clips);
	expect_picture(poop_clips_take_wayland(&clips, fd), picture, LARGE);
	free(picture);
	log_out();
}

POOP_TEST(x11_copy, failure, nobody_waits_for_an_app_that_hangs) {
	log_in_hastily();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	clips.x11.is_silent = true;
	int requests = clips.x11.requests;
	struct poop_clip clip =
		poop_clips_paste_wayland(&clips, POOP_CLIP_COPIED, UTF8);
	assert_null(clip.format);
	assert_int_equal(clips.x11.requests, requests + 1);
	clips.x11.is_silent = false;
	expect_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	log_out();
}

POOP_TEST(x11_paste, normal, x11_apps_can_paste_text) {
	log_in();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "Grüße");
	assert_true(poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, "UTF8_STRING"));
	assert_true(poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, UTF8));
	assert_true(poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, "TARGETS"));
	assert_false(poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, "text/html"));
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "Grüße");
	expect_x11(POOP_CLIP_COPIED, UTF8, "Grüße");
	log_out();
}

POOP_TEST(x11_paste, normal, the_middle_button_has_its_own) {
	log_in();
	copy_wayland(POOP_CLIP_SELECTED, "text/plain", "selected");
	assert_int_equal(
		poop_clips_owner(&clips, POOP_CLIP_COPIED), XCB_WINDOW_NONE);
	copy_wayland(POOP_CLIP_COPIED, "text/plain", "copied");
	expect_x11(POOP_CLIP_SELECTED, "UTF8_STRING", "selected");
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	log_out();
}

// The helper sends at most 65536 bytes at once.
POOP_TEST(x11_paste, edge, pictures_of_any_size_arrive_whole) {
	log_in();
	const size_t sizes[] = {0, 1, 65535, 65536, 65537, 131072, LARGE};
	char *picture = paint(LARGE);
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		poop_clips_copy_wayland(
			&clips, POOP_CLIP_COPIED, "image/png", picture, sizes[i]);
		struct poop_clip clip =
			poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, "image/png");
		assert_non_null(clip.format);
		expect_picture(clip, picture, sizes[i]);
	}
	free(picture);
	log_out();
}

// The X server starts only with the first app, such as xclip.
POOP_TEST(x11_paste, edge, the_first_app_finds_what_was_there_before) {
	log_in_without_x11();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	copy_wayland(POOP_CLIP_SELECTED, UTF8, "selected");
	helper.break_ms = 20; // or a helper that is too late could still make it
	xcb_connection_t *first = poop_helper_connect(&helper);
	assert_non_null(first);
	assert_int_not_equal(helper.first_owner, XCB_WINDOW_NONE);
	helper.break_ms = 0;
	xcb_disconnect(first);
	poop_clips_start_x11(&clips);
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	expect_x11(POOP_CLIP_SELECTED, "UTF8_STRING", "selected");
	log_out();
}

// Such as the text field of xterm.
static xcb_window_t add_part(void) {
	const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
	xcb_connection_t *x11 = clips.x11.app.x11;
	xcb_window_t part = xcb_generate_id(x11);
	xcb_create_window(x11, XCB_COPY_FROM_PARENT, part, clips.x11.window, 0, 0,
		1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT,
		XCB_CW_EVENT_MASK, &events);
	return part;
}

POOP_TEST(x11_paste, edge, a_part_of_a_window_can_have_it) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	xcb_window_t part = add_part();
	poop_clips_ask_x11(&clips, POOP_CLIP_COPIED, "image/png", part);
	expect_picture(poop_clips_take_x11(&clips, part), picture, LARGE);
	free(picture);
	log_out();
}

POOP_TEST(x11_paste, edge, an_app_can_change_its_mind) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_SELECTED, "image/png", picture + 1, LARGE - 1);
	poop_clips_ask_x11(&clips, POOP_CLIP_COPIED, "image/png", clips.x11.window);
	POOP_CLIPS_UNTIL(&clips, clips.x11.has_answer);
	expect_picture(
		poop_clips_paste_x11(&clips, POOP_CLIP_SELECTED, "image/png"),
		picture + 1, LARGE - 1);
	free(picture);
	log_out();
}

POOP_TEST(x11_paste, edge, the_other_app_can_take_its_time) {
	log_in_hastily();
	char *picture = paint(LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	clips.wayland.pause_ms = 2 * HASTY_MS;
	expect_picture(poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, "image/png"),
		picture, LARGE);
	assert_int_equal(clips.wayland.pause_ms, 0);
	free(picture);
	log_out();
}

// It names no property for the answer, and wants to know since when it is
// there.
POOP_TEST(x11_paste, edge, very_old_apps_can_do_it) {
	log_in();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "older");
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "older");
	poop_clips_sync(&clips);
	xcb_timestamp_t before = clips.x11.time;
	assert_int_not_equal(before, 0);
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	struct poop_x11_app *app = &clips.x11.app;
	xcb_atom_t text = poop_x11_app_atom(app, "UTF8_STRING");
	clips.x11.has_answer = false;
	xcb_convert_selection(app->x11, clips.x11.window,
		poop_x11_app_atom(app, "CLIPBOARD"), text, XCB_ATOM_NONE,
		XCB_CURRENT_TIME);
	expect_text(poop_clips_take_x11(&clips, clips.x11.window), "copied");
	assert_int_equal(clips.x11.answer, text);
	assert_true(poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, "TIMESTAMP"));
	struct poop_clip clip =
		poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, "TIMESTAMP");
	xcb_timestamp_t time = 0;
	assert_int_equal(clip.length, sizeof(time));
	memcpy(&time, clip.data, sizeof(time));
	poop_clips_sync(&clips);
	assert_int_in_range(time, before, clips.x11.time);
	log_out();
}

POOP_TEST(x11_paste, failure, there_is_nothing_else) {
	log_in();
	struct poop_clip clip =
		poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, "UTF8_STRING");
	assert_null(clip.format);
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	static const char *const others[] = {
		"image/png", "STRING", "SAVE_TARGETS", "text/html"};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
		clip = poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, others[i]);
		assert_null(clip.format);
	}
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	log_out();
}

POOP_TEST(x11_paste, failure, too_many_formats_do_no_harm) {
	log_in();
	clips.wayland.useless_formats = MANY;
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	assert_true(
		poop_clips_lists_x11(&clips, POOP_CLIP_COPIED, "test/useless-0"));
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	log_out();
}

// The helper watches both windows of an app that pastes, and who has the keys.
POOP_TEST(x11_paste, failure, does_not_help_to_steal_the_keys) {
	log_in();
	struct poop_x11_app_window thief;
	struct poop_x11_app_window victim;
	poop_x11_app_create(&clips.x11.app, &thief, 0xcc2222, 100, 50);
	poop_x11_app_show(&thief);
	poop_x11_app_create(&clips.observer, &victim, 0x22cc22, 100, 50);
	poop_x11_app_show(&victim);
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	poop_clips_ask_x11(&clips, POOP_CLIP_COPIED, "UTF8_STRING", thief.id);
	expect_text(poop_clips_take_x11(&clips, thief.id), "copied");
	assert_int_equal(poop_x11_app_focused(&clips.observer), victim.id);
	xcb_set_input_focus(
		clips.x11.app.x11, XCB_INPUT_FOCUS_NONE, thief.id, XCB_CURRENT_TIME);
	assert_int_equal(poop_x11_app_focused(&clips.x11.app), thief.id);
	poop_clips_sync(&clips);
	assert_int_equal(poop_x11_app_focused(&clips.observer), victim.id);
	log_out();
}

POOP_TEST(x11_paste, failure, an_app_can_leave_halfway) {
	log_in();
	helper.patience_ms = 2000; // less than that of the helper
	char *picture = paint(LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	const int *reader = &clips.wayland.slots[POOP_CLIP_COPIED].reader;
	xcb_window_t windows[] = {add_part(), xcb_generate_id(clips.x11.app.x11)};
	xcb_create_window(clips.x11.app.x11, XCB_COPY_FROM_PARENT, windows[1],
		clips.x11.app.screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
		XCB_COPY_FROM_PARENT, 0, NULL);
	for (size_t i = 0; i < sizeof(windows) / sizeof(windows[0]); i++) {
		poop_clips_ask_x11(&clips, POOP_CLIP_COPIED, "image/png", windows[i]);
		POOP_CLIPS_UNTIL(&clips, clips.x11.has_answer);
		assert_int_not_equal(*reader, -1);
		xcb_destroy_window(clips.x11.app.x11, windows[i]);
		POOP_CLIPS_UNTIL(&clips, *reader == -1);
	}
	expect_picture(poop_clips_paste_x11(&clips, POOP_CLIP_COPIED, "image/png"),
		picture, LARGE);
	free(picture);
	log_out();
}

POOP_TEST(x11_paste, failure, nobody_waits_for_an_app_that_hangs) {
	log_in_hastily();
	char *picture = paint(LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	poop_clips_ask_x11(&clips, POOP_CLIP_COPIED, "image/png", clips.x11.window);
	const int *reader = &clips.wayland.slots[POOP_CLIP_COPIED].reader;
	POOP_CLIPS_UNTIL(&clips, clips.x11.has_answer);
	assert_int_not_equal(*reader, -1);
	POOP_CLIPS_UNTIL(&clips, *reader == -1);
	free(picture);
	log_out();
}

static void expect_both(const char *text) {
	expect_wayland(POOP_CLIP_COPIED, UTF8, text);
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", text);
}

POOP_TEST(x11_clipboard, normal, the_last_one_counts) {
	log_in();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "first");
	expect_both("first");
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "second");
	expect_both("second");
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "third");
	expect_both("third");
	copy_wayland(POOP_CLIP_COPIED, UTF8, "fourth");
	expect_both("fourth");
	copy_wayland(POOP_CLIP_COPIED, UTF8, "fifth");
	expect_both("fifth");
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "sixth");
	expect_both("sixth");
	log_out();
}

static void expect_nothing(void) {
	assert_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	assert_int_equal(
		poop_clips_owner(&clips, POOP_CLIP_COPIED), XCB_WINDOW_NONE);
}

// Password managers do that after a while.
POOP_TEST(x11_clipboard, edge, can_be_cleared_from_both_sides) {
	log_in();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "secret");
	copy_wayland(POOP_CLIP_COPIED, NULL, NULL);
	expect_nothing();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "secret");
	copy_wayland(POOP_CLIP_COPIED, NULL, NULL);
	expect_nothing();
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "secret");
	copy_x11(POOP_CLIP_COPIED, NULL, NULL);
	expect_nothing();
	log_out();
}

POOP_TEST(x11_clipboard, edge, outlives_the_x_server) {
	log_in();
	copy_x11(POOP_CLIP_SELECTED, "UTF8_STRING", "of X11");
	copy_wayland(POOP_CLIP_COPIED, UTF8, "of Wayland");
	assert_int_equal(poop_helper_starts(&helper), 1);
	pid_t before = poop_helper_xwayland(&helper);
	poop_clips_stop_x11(&clips);
	POOP_CLIPS_UNTIL(&clips, kill(before, 0) != 0);
	assert_null(clips.wayland.slots[POOP_CLIP_SELECTED].offer);
	assert_non_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	poop_clips_start_x11(&clips);
	assert_int_equal(poop_helper_starts(&helper), 2);
	expect_both("of Wayland");
	log_out();
}

// The helper hears of both only when it is over.
POOP_TEST(x11_clipboard, edge, two_can_copy_at_the_same_time) {
	log_in();
	poop_clips_freeze(&clips, true);
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "of X11");
	assert_int_equal(
		poop_clips_owner(&clips, POOP_CLIP_COPIED), clips.x11.window);
	copy_wayland(POOP_CLIP_COPIED, UTF8, "of Wayland");
	poop_clips_freeze(&clips, false);
	expect_both("of Wayland");
	log_out();
}

// The app gets asked what it has, and meanwhile somebody else copies something.
POOP_TEST(x11_clipboard, failure, a_late_answer_does_not_count) {
	log_in();
	clips.x11.hesitates = true;
	copy_x11(POOP_CLIP_COPIED, "UTF8_STRING", "older");
	assert_null(clips.wayland.slots[POOP_CLIP_COPIED].offer);
	copy_wayland(POOP_CLIP_COPIED, UTF8, "newer");
	poop_clips_stop_hesitating(&clips);
	expect_both("newer");
	log_out();
}

// Both happen while the helper is busy. When it hears of the first one, it asks
// poopwm, and gets to know the second one as well. Then nothing is left to
// read.
POOP_TEST(x11_clipboard, failure, does_not_wait_for_what_it_has_read) {
	log_in();
	copy_wayland(POOP_CLIP_COPIED, UTF8, "copied");
	expect_x11(POOP_CLIP_COPIED, "UTF8_STRING", "copied");
	poop_clips_freeze(&clips, true);
	assert_int_equal(kill(poop_helper_xwayland(&helper), SIGKILL), 0);
	POOP_HELPER_UNTIL(&helper,
		xcb_poll_for_event(clips.observer.x11) == NULL &&
			xcb_connection_has_error(clips.observer.x11) != 0);
	poop_clips_stop_x11(&clips);
	assert_int_equal(poll(NULL, 0, 50), 0); // until its parent knows
	copy_wayland(POOP_CLIP_COPIED, UTF8, "newer");
	poop_clips_freeze(&clips, false);
	POOP_HELPER_UNTIL(&helper, poop_helper_has_ended(&helper));
	poop_helper_expect_failure(&helper, "Xwayland");
	poop_clips_stop(&clips);
	poop_stage_close(&stage);
}

// Such as at logout. The build for the address sanitizer finds what it leaves
// behind.
POOP_TEST(x11_clipboard, failure, can_end_in_the_middle) {
	log_in();
	char *picture = paint(LARGE);
	poop_clips_copy_x11(&clips, POOP_CLIP_COPIED, "image/png", picture, LARGE);
	poop_clips_copy_wayland(
		&clips, POOP_CLIP_SELECTED, "image/png", picture, LARGE);
	int fd = poop_clips_ask_wayland(&clips, POOP_CLIP_COPIED, "image/png");
	poop_clips_ask_x11(
		&clips, POOP_CLIP_SELECTED, "image/png", clips.x11.window);
	POOP_CLIPS_UNTIL(&clips,
		clips.x11.has_answer && clips.x11.slots[POOP_CLIP_COPIED].sent > 0);
	assert_int_not_equal(clips.x11.answer, XCB_ATOM_NONE);
	poop_helper_stop(&helper);
	poop_clips_stop(&clips);
	poop_stage_close(&stage);
	close(fd);
	free(picture);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_copy, normal, wayland_apps_can_paste_text),
		POOP_CASE(x11_copy, normal, the_middle_button_has_its_own),
		POOP_CASE(x11_copy, edge, pictures_of_any_size_arrive_whole),
		POOP_CASE(x11_copy, edge, two_can_be_read_at_once),
		POOP_CASE(x11_copy, edge, the_reader_can_leave_early),
		POOP_CASE(x11_copy, edge, the_reader_can_take_its_time),
		POOP_CASE(x11_copy, failure, it_goes_with_its_app),
		POOP_CASE(x11_copy, failure, what_nobody_else_knows_cannot_be_pasted),
		POOP_CASE(x11_copy, failure, too_many_formats_do_no_harm),
		POOP_CASE(x11_copy, failure, an_app_can_refuse_to_hand_it_over),
		POOP_CASE(
			x11_copy, failure, breaking_the_rules_does_not_mix_up_the_data),
		POOP_CASE(x11_copy, failure, nobody_waits_for_an_app_that_hangs),
		POOP_CASE(x11_paste, normal, x11_apps_can_paste_text),
		POOP_CASE(x11_paste, normal, the_middle_button_has_its_own),
		POOP_CASE(x11_paste, edge, pictures_of_any_size_arrive_whole),
		POOP_CASE(x11_paste, edge, the_first_app_finds_what_was_there_before),
		POOP_CASE(x11_paste, edge, a_part_of_a_window_can_have_it),
		POOP_CASE(x11_paste, edge, an_app_can_change_its_mind),
		POOP_CASE(x11_paste, edge, the_other_app_can_take_its_time),
		POOP_CASE(x11_paste, edge, very_old_apps_can_do_it),
		POOP_CASE(x11_paste, failure, there_is_nothing_else),
		POOP_CASE(x11_paste, failure, too_many_formats_do_no_harm),
		POOP_CASE(x11_paste, failure, does_not_help_to_steal_the_keys),
		POOP_CASE(x11_paste, failure, an_app_can_leave_halfway),
		POOP_CASE(x11_paste, failure, nobody_waits_for_an_app_that_hangs),
		POOP_CASE(x11_clipboard, normal, the_last_one_counts),
		POOP_CASE(x11_clipboard, edge, can_be_cleared_from_both_sides),
		POOP_CASE(x11_clipboard, edge, outlives_the_x_server),
		POOP_CASE(x11_clipboard, edge, two_can_copy_at_the_same_time),
		POOP_CASE(x11_clipboard, failure, a_late_answer_does_not_count),
		POOP_CASE(x11_clipboard, failure, does_not_wait_for_what_it_has_read),
		POOP_CASE(x11_clipboard, failure, can_end_in_the_middle),
	};
	return POOP_RUN(cases);
}
