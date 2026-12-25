#include "poopwm/core/log_tail.h"

#include "poop_test.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static char text[POOP_LOG_TAIL_SIZE + 1];

static void add(struct poop_log_tail *tail, const char *message) {
	poop_log_tail_add(tail, message, strlen(message));
}

static void add_lines(struct poop_log_tail *tail, int first, int last) {
	for (int i = first; i <= last; i++) {
		char line[32];
		(void)snprintf(line, sizeof(line), "message %d\n", i);
		add(tail, line);
	}
}

POOP_TEST(log_tail, normal, keeps_the_last_lines) {
	static struct poop_log_tail tail;
	add_lines(&tail, 1, 3);
	poop_log_tail_copy(&tail, text);
	assert_string_equal(text, "message 1\nmessage 2\nmessage 3\n");
	add_lines(&tail, 4, 250);
	poop_log_tail_copy(&tail, text);
	assert_memory_equal(text, "message 51\nmessage 52\n", 22);
	assert_string_equal(text + strlen(text) - 12, "message 250\n");
}

// The last thing before a crash is often half a line.
POOP_TEST(log_tail, edge, keeps_an_unfinished_line) {
	static struct poop_log_tail tail;
	add(&tail, "one\ntw");
	add(&tail, "o\nthr");
	poop_log_tail_copy(&tail, text);
	assert_string_equal(text, "one\ntwo\nthr");
	add_lines(&tail, 1, 199);
	poop_log_tail_copy(&tail, text);
	assert_memory_equal(text, "two\nthrmessage 1\n", 17);
}

POOP_TEST(log_tail, edge, leaves_out_half_a_line) {
	static struct poop_log_tail tail;
	static char line[1000];
	memset(line, 'x', sizeof(line));
	line[sizeof(line) - 1] = '\n';
	for (int i = 0; i < 40; i++) {
		line[0] = '>';
		poop_log_tail_add(&tail, line, sizeof(line));
	}
	poop_log_tail_copy(&tail, text);
	assert_int_equal(strlen(text), 32 * sizeof(line));
	assert_int_equal(text[0], '>');
}

POOP_TEST(log_tail, failure, a_line_without_end_does_not_hurt) {
	static struct poop_log_tail tail;
	static char endless[3 * POOP_LOG_TAIL_SIZE];
	memset(endless, 'x', sizeof(endless));
	add(&tail, "first\n");
	poop_log_tail_add(&tail, endless, sizeof(endless));
	add(&tail, "the end");
	poop_log_tail_copy(&tail, text);
	assert_int_equal(strlen(text), POOP_LOG_TAIL_SIZE);
	assert_string_equal(text + strlen(text) - 8, "xthe end");
}

POOP_TEST(log_tail, failure, can_not_control_a_terminal) {
	static struct poop_log_tail tail;
	poop_log_tail_copy(&tail, text);
	assert_string_equal(text, "");
	static const char message[] = "\x1b[2J\ta\0b\r\x7f \xc3\xa9\n";
	poop_log_tail_add(&tail, message, sizeof(message) - 1);
	poop_log_tail_copy(&tail, text);
	assert_string_equal(text, "?[2J\ta?b?? \xc3\xa9\n");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(log_tail, normal, keeps_the_last_lines),
		POOP_CASE(log_tail, edge, keeps_an_unfinished_line),
		POOP_CASE(log_tail, edge, leaves_out_half_a_line),
		POOP_CASE(log_tail, failure, a_line_without_end_does_not_hurt),
		POOP_CASE(log_tail, failure, can_not_control_a_terminal),
	};
	return POOP_RUN(cases);
}
