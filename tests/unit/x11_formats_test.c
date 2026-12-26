#include "poopwm/core/x11_formats.h"

#include "poop_test.h"

#include <stddef.h>

static const char UTF8[] = "text/plain;charset=utf-8";

enum { SIZE = 8 };

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))

static void expect_pick(const char *name, const char *const *types,
	size_t count, const char *expected) {
	size_t pick = SIZE;
	if (!poop_x11_format_pick(name, types, count, &pick) || pick >= count) {
		fail_msg("nothing fits %s", name);
		return;
	}
	assert_string_equal(types[pick], expected);
}

POOP_TEST(x11_format_pick, normal, finds_text_and_pictures) {
	const char *const types[] = {"text/html", "text/plain", UTF8, "image/png"};
	expect_pick("UTF8_STRING", types, COUNT(types), UTF8);
	expect_pick("image/png", types, COUNT(types), "image/png");
	expect_pick("text/plain", types, COUNT(types), "text/plain");
}

POOP_TEST(x11_format_pick, edge, text_has_many_names) {
	const char *const loud[] = {"text/plain", "text/plain;charset=UTF-8"};
	expect_pick("UTF8_STRING", loud, COUNT(loud), "text/plain;charset=UTF-8");
	expect_pick(UTF8, loud, COUNT(loud), "text/plain;charset=UTF-8");
	const char *const old[] = {"text/plain", "STRING", "UTF8_STRING"};
	expect_pick("UTF8_STRING", old, COUNT(old), "UTF8_STRING");
	expect_pick(UTF8, old, COUNT(old), "UTF8_STRING");
	const char *const plain[] = {"text/html", "text/plain"};
	expect_pick("UTF8_STRING", plain, COUNT(plain), "text/plain");
}

POOP_TEST(x11_format_pick, failure, nothing_else_fits) {
	const char *const types[] = {"text/html", "text/plain"};
	size_t pick = 0;
	assert_true(poop_x11_format_pick("text/html", types, 2, &pick));
	assert_false(poop_x11_format_pick("image/png", types, 2, &pick));
	assert_false(poop_x11_format_pick("STRING", types, 2, &pick));
	assert_false(poop_x11_format_pick("UTF8_STRING", types, 1, &pick));
	assert_false(poop_x11_format_pick("UTF8_STRING", types, 0, &pick));
}

POOP_TEST(x11_format_names, normal, text_gets_the_name_of_x11) {
	const char *const types[] = {"text/html", UTF8};
	const char *names[SIZE];
	assert_int_equal(poop_x11_format_names(types, 2, names, SIZE), 3);
	assert_string_equal(names[0], "UTF8_STRING");
	assert_string_equal(names[1], "text/html");
	assert_string_equal(names[2], UTF8);
}

POOP_TEST(x11_format_names, edge, each_name_is_there_once) {
	const char *const types[] = {
		"UTF8_STRING", "text/plain", "image/png", "image/png"};
	const char *names[SIZE];
	assert_int_equal(poop_x11_format_names(types, 4, names, SIZE), 3);
	assert_string_equal(names[0], "UTF8_STRING");
	assert_string_equal(names[1], "text/plain");
	assert_string_equal(names[2], "image/png");
}

POOP_TEST(x11_format_names, failure, stops_when_there_is_no_room) {
	const char *const types[] = {"text/plain", "text/html", "image/png"};
	const char *names[SIZE] = {NULL};
	assert_int_equal(poop_x11_format_names(types, 3, names, 2), 2);
	assert_string_equal(names[1], "text/plain");
	assert_null(names[2]);
	assert_int_equal(poop_x11_format_names(types, 3, names, 0), 0);
	assert_int_equal(poop_x11_format_names(types, 0, names, SIZE), 0);
}

static void expect_format(
	const struct poop_x11_format *format, const char *type, size_t name) {
	assert_string_equal(format->type, type);
	assert_int_equal(format->name, name);
}

POOP_TEST(x11_format_types, normal, text_is_for_all_apps) {
	const char *const names[] = {"TARGETS", "UTF8_STRING", "text/html"};
	struct poop_x11_format formats[SIZE];
	assert_int_equal(poop_x11_format_types(names, 3, formats, SIZE), 3);
	expect_format(&formats[0], "text/html", 2);
	expect_format(&formats[1], UTF8, 1);
	expect_format(&formats[2], "text/plain", 1);
}

// X11 apps ask each other for UTF8_STRING. What GTK 3 sends as text/plain has
// \u00fc instead of ü in it, and both MIME types have the line ends of Windows.
POOP_TEST(x11_format_types, edge, each_type_is_there_once) {
	const char *const names[] = {
		"image/png", "text/plain", "UTF8_STRING", UTF8, "image/png"};
	struct poop_x11_format formats[SIZE];
	assert_int_equal(poop_x11_format_types(names, 5, formats, SIZE), 3);
	expect_format(&formats[0], "image/png", 0);
	expect_format(&formats[1], UTF8, 2);
	expect_format(&formats[2], "text/plain", 2);
}

POOP_TEST(x11_format_types, edge, a_known_encoding_is_better) {
	const char *const names[] = {
		"text/plain", "text/plain;charset=UTF-8", "text/plain;charset=latin1"};
	struct poop_x11_format formats[SIZE];
	assert_int_equal(poop_x11_format_types(names, 3, formats, SIZE), 3);
	expect_format(&formats[0], "text/plain;charset=latin1", 2);
	expect_format(&formats[1], UTF8, 1);
	expect_format(&formats[2], "text/plain", 1);
	assert_int_equal(poop_x11_format_types(names, 1, formats, SIZE), 1);
	expect_format(&formats[0], "text/plain", 0);
}

// The encodings of the last three are anybody's guess.
POOP_TEST(x11_format_types, failure, others_are_no_format) {
	const char *const names[] = {"image/png", "TARGETS", "TIMESTAMP",
		"SAVE_TARGETS", "STRING", "TEXT", "COMPOUND_TEXT", ""};
	struct poop_x11_format formats[SIZE];
	assert_int_equal(poop_x11_format_types(names, 8, formats, SIZE), 1);
	expect_format(&formats[0], "image/png", 0);
	assert_int_equal(poop_x11_format_types(names, 0, formats, SIZE), 0);
}

POOP_TEST(x11_format_types, failure, stops_when_there_is_no_room) {
	const char *const names[] = {"image/png", "UTF8_STRING"};
	struct poop_x11_format formats[SIZE] = {{NULL, 0}};
	assert_int_equal(poop_x11_format_types(names, 2, formats, 2), 2);
	expect_format(&formats[1], UTF8, 1);
	assert_null(formats[2].type);
	assert_int_equal(poop_x11_format_types(names, 2, formats, 0), 0);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_format_pick, normal, finds_text_and_pictures),
		POOP_CASE(x11_format_pick, edge, text_has_many_names),
		POOP_CASE(x11_format_pick, failure, nothing_else_fits),
		POOP_CASE(x11_format_names, normal, text_gets_the_name_of_x11),
		POOP_CASE(x11_format_names, edge, each_name_is_there_once),
		POOP_CASE(x11_format_names, failure, stops_when_there_is_no_room),
		POOP_CASE(x11_format_types, normal, text_is_for_all_apps),
		POOP_CASE(x11_format_types, edge, each_type_is_there_once),
		POOP_CASE(x11_format_types, edge, a_known_encoding_is_better),
		POOP_CASE(x11_format_types, failure, others_are_no_format),
		POOP_CASE(x11_format_types, failure, stops_when_there_is_no_room),
	};
	return POOP_RUN(cases);
}
