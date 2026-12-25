#include "poopwm/core/ready_message.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static void feed(struct poop_ready_message *message, const char *text) {
	poop_ready_message_feed(message, text, strlen(text));
}

POOP_TEST(ready_message, normal, asks_for_priority) {
	struct poop_ready_message message = {0};
	feed(&message, "WAYLAND_DISPLAY=wayland-0\nPRIORITY=normal\n\n");
	assert_true(message.complete);
	assert_true(message.wants_priority);
}

POOP_TEST(ready_message, normal, needs_nothing_if_realtime) {
	struct poop_ready_message message = {0};
	feed(&message, "WAYLAND_DISPLAY=wayland-0\n");
	assert_false(message.complete);
	feed(&message, "\n");
	assert_true(message.complete);
	assert_false(message.wants_priority);
}

POOP_TEST(ready_message, normal, tells_its_version) {
	struct poop_ready_message message = {0};
	feed(&message, "WAYLAND_DISPLAY=wayland-0\nVERSION=0.1.0-dev+1a2b3c4\n\n");
	assert_true(message.complete);
	assert_string_equal(message.version, "0.1.0-dev+1a2b3c4");
}

POOP_TEST(ready_message, edge, takes_what_fits_of_a_version) {
	struct poop_ready_message message = {0};
	feed(&message, "VERSION=");
	for (int i = 0; i < 100; i++)
		feed(&message, "1");
	feed(&message, "\n");
	assert_int_equal(strlen(message.version), sizeof(message.version) - 1);
	feed(&message, "VERSION=\n\n");
	assert_string_equal(message.version, "");
	assert_true(message.complete);
}

POOP_TEST(ready_message, edge, comes_in_single_bytes) {
	const char *text = "WAYLAND_DISPLAY=wayland-0\nPRIORITY=normal\n\n";
	size_t length = strlen(text);
	struct poop_ready_message message = {0};
	for (size_t i = 0; i < length; i++) {
		assert_false(message.complete);
		poop_ready_message_feed(&message, text + i, 1);
	}
	assert_true(message.complete);
	assert_true(message.wants_priority);
}

POOP_TEST(ready_message, edge, ends_with_the_empty_line) {
	struct poop_ready_message message = {0};
	feed(&message, "X=1\n");
	assert_false(message.complete);
	feed(&message, "\nPRIORITY=normal\n");
	assert_true(message.complete);
	assert_false(message.wants_priority);
}

// It ends up in a file that people open in a terminal.
POOP_TEST(ready_message, failure, ignores_a_strange_version) {
	struct poop_ready_message message = {0};
	feed(&message, "VERSION=1.0\x1b[2J\n");
	assert_string_equal(message.version, "");
	feed(&message, "VERSION=1.0\nVERSION=2.0 beta\n\n");
	assert_string_equal(message.version, "1.0");
}

POOP_TEST(ready_message, failure, ignores_what_it_does_not_know) {
	char longest[4096];
	memset(longest, 'x', sizeof(longest));
	memcpy(longest, "PRIORITY=normal", 15);
	longest[sizeof(longest) - 1] = '\0';
	struct poop_ready_message message = {0};
	feed(&message, longest);
	feed(&message, "\nPRIORITY=\nPRIORITY=normally\n PRIORITY=normal\nNO\n");
	assert_false(message.complete);
	feed(&message, "\n");
	assert_true(message.complete);
	assert_false(message.wants_priority);
}

POOP_TEST(ready_message, failure, is_incomplete_without_an_empty_line) {
	struct poop_ready_message message = {0};
	feed(&message, "WAYLAND_DISPLAY=wayland-0\nPRIORITY=normal");
	assert_false(message.complete);
	assert_false(message.wants_priority);
	feed(&message, "\n");
	assert_false(message.complete);
	assert_true(message.wants_priority);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(ready_message, normal, asks_for_priority),
		POOP_CASE(ready_message, normal, needs_nothing_if_realtime),
		POOP_CASE(ready_message, normal, tells_its_version),
		POOP_CASE(ready_message, edge, comes_in_single_bytes),
		POOP_CASE(ready_message, edge, ends_with_the_empty_line),
		POOP_CASE(ready_message, edge, takes_what_fits_of_a_version),
		POOP_CASE(ready_message, failure, ignores_what_it_does_not_know),
		POOP_CASE(ready_message, failure, ignores_a_strange_version),
		POOP_CASE(ready_message, failure, is_incomplete_without_an_empty_line),
	};
	return POOP_RUN(cases);
}
